#!/usr/bin/env python3
"""Build an independent C++ SwiftPM client of a converted iOS XCFramework graph."""

import argparse
import hashlib
import io
import os
from pathlib import Path
import plistlib
import shutil
import subprocess
import tarfile
import tempfile
import urllib.request

URL = "https://codeload.github.com/zeux/pugixml/tar.gz/refs/tags/v1.15"
SHA256 = "b39647064d9e28297a34278bfb897092bf33b7c487906ddfc094c9e8868bddcb"
BUNDLE = Path("Vendor/PugiBinary.xcframework")


def run(*args, env=None):
    result = subprocess.run(args, text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, check=False, env=env)
    if result.returncode:
        print(result.stdout, flush=True)
        result.check_returncode()
    return result.stdout.strip()


def triple(sdk):
    return "arm64-apple-ios16.0" + ("-simulator" if sdk == "iphonesimulator" else "")


def prepare_binary(work, project):
    headers = work / "headers"
    headers.mkdir()
    source = work / "pugixml.cpp"
    with urllib.request.urlopen(URL, timeout=60) as response:
        payload = response.read(8 * 1024 * 1024 + 1)
    if hashlib.sha256(payload).hexdigest() != SHA256:
        raise RuntimeError("Unexpected pugixml archive SHA-256")
    with tarfile.open(fileobj=io.BytesIO(payload), mode="r:gz") as archive:
        contents = {
            "src/pugixml.cpp": source,
            "src/pugixml.hpp": headers / "pugixml.hpp",
            "src/pugiconfig.hpp": headers / "pugiconfig.hpp",
            "LICENSE.md": project / "LICENSE.pugixml",
        }
        for filename, destination in contents.items():
            member = archive.getmember("pugixml-1.15/" + filename)
            if not member.isfile():
                raise RuntimeError(f"Expected a regular pugixml input: {filename}")
            with archive.extractfile(member) as stream:
                destination.write_bytes(stream.read())
    (headers / "module.modulemap").write_text(
        'module PugiBinary { requires cplusplus header "pugixml.hpp" export * }\n')
    inputs = []
    for sdk in ("iphoneos", "iphonesimulator"):
        destination = work / sdk
        destination.mkdir()
        obj, lib = destination / "pugixml.o", destination / "libpugixml.a"
        run("xcrun", "--sdk", sdk, "clang++", "-target", triple(sdk), "-std=c++17",
            "-I", headers, "-c", source, "-o", obj)
        run("xcrun", "--sdk", sdk, "ar", "rcs", lib, obj)
        inputs.extend(("-library", lib, "-headers", headers))
    (project / BUNDLE.parent).mkdir()
    run("xcodebuild", "-create-xcframework", *inputs, "-output", project / BUNDLE)
    specs = plistlib.loads((project / BUNDLE / "Info.plist").read_bytes())["AvailableLibraries"]
    slices = {}
    for spec in specs:
        assert spec["SupportedPlatform"] == "ios"
        assert spec["SupportedArchitectures"] == ["arm64"]
        sdk = "iphonesimulator" if spec.get("SupportedPlatformVariant") == "simulator" else "iphoneos"
        root = BUNDLE / spec["LibraryIdentifier"]
        slices[sdk] = root / spec["LibraryPath"], root / spec["HeadersPath"]
    assert len(specs) == 2 and set(slices) == {"iphoneos", "iphonesimulator"}
    return slices


def write_graph(project):
    (project / "include").mkdir()
    (project / "lower/include").mkdir(parents=True)
    (project / "include/pugi_wrapper.hpp").write_text(
        "#pragma once\n#include <pugi_lower.hpp>\nbool parse_wrapper();\n")
    (project / "lower/include/pugi_lower.hpp").write_text(
        "#pragma once\n#include <pugixml.hpp>\nbool root_named(const pugi::xml_document &doc);\n")
    (project / "wrapper.cpp").write_text(
        '#include "pugi_wrapper.hpp"\n'
        'bool parse_wrapper() { pugi::xml_document doc; return doc.load_string("<root/>") && root_named(doc); }\n')
    (project / "lower/lower.cpp").write_text(
        '#include "pugi_lower.hpp"\n'
        'bool root_named(const pugi::xml_document &doc) { return !!doc.child("root"); }\n')
    (project / "CMakeLists.txt").write_text(r"""
cmake_minimum_required(VERSION 4.5)
project(PugiWrapper LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS OFF)
add_library(Pugi::Binary STATIC IMPORTED)
set_target_properties(Pugi::Binary PROPERTIES
    IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/${PUGI_ARCHIVE}" SYSTEM FALSE)
target_include_directories(Pugi::Binary INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/${PUGI_HEADERS}")
add_library(Lower STATIC lower/lower.cpp)
target_include_directories(Lower PUBLIC lower/include)
target_link_libraries(Lower PUBLIC Pugi::Binary)
add_library(Wrapper STATIC wrapper.cpp)
target_include_directories(Wrapper PUBLIC include)
target_link_libraries(Wrapper PUBLIC Lower)
""")


def verify_sdk(work, project, binary, sdk, archive, headers):
    dest = work / f"verify-{sdk}"
    dest.mkdir()
    generated = dest / "generated"
    env = {**os.environ, "CMAKE_GENERATOR": "Ninja"}
    run(binary, project, "Wrapper", "--headers", "include", "--auto-xcframework",
        "--export-dependency-headers", "--stage-dir", generated,
        "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_CXX_FLAGS_RELEASE=",
        "-DCMAKE_SYSTEM_NAME=iOS", f"-DCMAKE_OSX_SYSROOT={sdk}", "-DCMAKE_OSX_ARCHITECTURES=arm64",
        "-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0", f"-DPUGI_ARCHIVE={archive}",
        f"-DPUGI_HEADERS={headers}", env=env)
    manifest = (generated / "Package.swift").read_text()
    for item in ('.iOS("16.0")', '.binaryTarget(name: "PugiBinary", path: "Vendor/PugiBinary.xcframework")',
                 'dependencies: ["Lower"]', 'dependencies: ["PugiBinary"]', 'cxxLanguageStandard: .cxx17'):
        assert item in manifest, manifest
    assert str(work) not in manifest
    assert (generated / archive).read_bytes() == (project / archive).read_bytes()
    assert (generated / "LICENSE.pugixml").read_bytes() == (project / "LICENSE.pugixml").read_bytes()
    assert (generated / "SwiftPMHeaders/Lower/pugi_lower.hpp").is_file()
    (generated / "CMakeLists.txt").unlink()
    consumer = dest / "consumer"
    src = consumer / "Sources/Smoke"
    src.mkdir(parents=True)
    (consumer / "Package.swift").write_text("""// swift-tools-version: 6.2
import PackageDescription
let package = Package(name: "PugiSmoke", platforms: [.iOS("16.0")],
    dependencies: [.package(path: "../generated")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "Wrapper", package: "generated")])],
    cxxLanguageStandard: .cxx17)
""")
    (src / "main.cpp").write_text(
        '#include <pugi_wrapper.hpp>\n'
        'int main() { pugi::xml_document doc; return doc.load_string("<root/>") && '
        'root_named(doc) && parse_wrapper() ? 0 : 1; }\n')
    for _ in build_sdk_executable(dest, consumer, sdk):
        pass
    print(f"PASS: pugixml 1.15 public C++ XCFramework headers linked for {sdk} in Debug and Release", flush=True)


def build_sdk_executable(dest, consumer, sdk):
    shim = dest / "no-cmake" / "cmake"
    shim.parent.mkdir()
    shim.write_text("#!/bin/sh\nexit 97\n")
    shim.chmod(0o755)
    env = {**os.environ, "PATH": str(shim.parent) + os.pathsep + os.environ["PATH"]}
    sdk_path = run("xcrun", "--sdk", sdk, "--show-sdk-path")
    for config in ("debug", "release"):
        command = ["swift", "build", "--package-path", consumer, "-c", config,
                   "--sdk", sdk_path, "--triple", triple(sdk)]
        run(*command, env=env)
        output = Path(run(*command, "--show-bin-path", env=env)) / "Smoke"
        with output.open("rb") as stream:
            assert stream.read(4) == b"\xcf\xfa\xed\xfe", output
        yield output.parent


def write_sdk_project(project):
    for folder in ("include", "lower/include", "lower/definitions", "assets/models", "unrelated"):
        (project / folder).mkdir(parents=True)
    (project / "include/sdk.h").write_text(
        '#pragma once\n#ifdef __cplusplus\nextern "C" {\n#endif\n'
        'int sdk_version(void);\n#ifdef __cplusplus\n}\n#endif\n')
    (project / "lower/include/pugi_lower.hpp").write_text("#pragma once\nint parse_model();\n")
    (project / "lower/definitions/model_version.h").write_text("#define MODEL_VERSION 42\n")
    (project / "unrelated/model_version.h").write_text("#define MODEL_VERSION 42\n")
    (project / "assets/models/model.xml").write_text("<model/>\n")
    (project / "wrapper.cpp").write_text(
        '#include "sdk.h"\n#include <pugi_lower.hpp>\nint sdk_version() { return parse_model(); }\n')
    (project / "lower/lower.cpp").write_text(
        '#include "pugi_lower.hpp"\n#include <model_version.h>\n'
        '#include <pugixml.hpp>\n#include <string_view>\n'
        'static_assert(std::string_view("model").starts_with("mod"));\n'
        'int parse_model() { pugi::xml_document doc; return doc.load_string("<model/>") ? MODEL_VERSION : 0; }\n')
    (project / "CMakeLists.txt").write_text(r"""
cmake_minimum_required(VERSION 4.5)
project(PugiSDK LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_EXTENSIONS OFF)
add_library(Pugi::Binary STATIC IMPORTED)
set_target_properties(Pugi::Binary PROPERTIES
    IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/${PUGI_ARCHIVE}" SYSTEM FALSE)
target_include_directories(Pugi::Binary INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/${PUGI_HEADERS}")
add_custom_target(model-definitions COMMAND false)
add_library(Lower STATIC lower/lower.cpp)
target_include_directories(Lower PUBLIC lower/include PRIVATE lower/definitions)
target_link_libraries(Lower PRIVATE Pugi::Binary)
add_dependencies(Lower model-definitions)
add_library(Wrapper STATIC wrapper.cpp)
target_include_directories(Wrapper PUBLIC include)
target_link_libraries(Wrapper PRIVATE Lower)
""")


def verify_sdk_composition(work, project, binary, sdk, archive, headers):
    dest = work / f"composed-{sdk}"
    dest.mkdir()
    generated = dest / "generated"
    env = {**os.environ, "CMAKE_GENERATOR": "Ninja"}
    args = [binary, project, "Wrapper", "--auto-xcframework", "--resource-dir", "assets",
            "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_CXX_FLAGS_RELEASE=",
            "-DCMAKE_SYSTEM_NAME=iOS", f"-DCMAKE_OSX_SYSROOT={sdk}", "-DCMAKE_OSX_ARCHITECTURES=arm64",
            "-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0", f"-DPUGI_ARCHIVE={archive}", f"-DPUGI_HEADERS={headers}"]
    run(*args, "--prebuilt-header", "model-definitions=lower/definitions/model_version.h",
        "--stage-dir", generated, env=env)
    manifest = (generated / "Package.swift").read_text()
    for item in ('cxxLanguageStandard: .cxx20', 'dependencies: ["Lower"]', 'dependencies: ["PugiBinary"]',
                 '.binaryTarget(name: "PugiBinary", path: "Vendor/PugiBinary.xcframework")',
                 '.library(name: "WrapperResources", targets: ["WrapperResources"])'):
        assert item in manifest, manifest
    assert str(work) not in manifest and "model-definitions" not in manifest
    assert (generated / archive).read_bytes() == (project / archive).read_bytes()
    assert (generated / "lower/definitions/model_version.h").read_bytes() == (
        project / "lower/definitions/model_version.h").read_bytes()
    (generated / "CMakeLists.txt").unlink()
    consumer = dest / "consumer"
    src = consumer / "Sources/Smoke"
    src.mkdir(parents=True)
    (consumer / "Package.swift").write_text("""// swift-tools-version: 6.2
import PackageDescription
let package = Package(name: "PugiSDKSmoke", platforms: [.iOS("16.0")],
    dependencies: [.package(path: "../generated")],
    targets: [.executableTarget(name: "Smoke", dependencies: [
        .product(name: "Wrapper", package: "generated"),
        .product(name: "WrapperResources", package: "generated")
    ])])
""")
    (src / "main.swift").write_text(
        "import Wrapper\nimport WrapperResources\n"
        "precondition(sdk_version() == 42)\nprecondition(Resources.directory != nil)\n")
    for output in build_sdk_executable(dest, consumer, sdk):
        bundle, = output.glob("*_WrapperResources.bundle")
        resource, = bundle.rglob("Data/assets/models/model.xml")
        assert resource.read_bytes() == (project / "assets/models/model.xml").read_bytes()
    rejected = dest / "bad-generated"
    result = subprocess.run(
        [*args, "--prebuilt-header", "model-definitions=unrelated/model_version.h", "--stage-dir", rejected],
        env=env, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
    assert result.returncode != 0 and "Prebuilt header must remain in an evaluated include directory" in result.stdout, result.stdout
    assert not (rejected / "Package.swift").exists()
    print(f"PASS: multi-target C++20 pugixml SDK with a utility header and runtime resources linked for {sdk} in Debug and Release",
          flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="cmake2spm-pugixml-") as folder:
        work = Path(folder).resolve()
        project = work / "project"
        project.mkdir()
        write_graph(project)
        slices = prepare_binary(work, project)
        for sdk, (archive, headers) in slices.items():
            verify_sdk(work, project, args.bin.resolve(strict=True), sdk, archive, headers)
        sdk_project = work / "sdk-project"
        sdk_project.mkdir()
        shutil.copytree(project / BUNDLE.parent, sdk_project / BUNDLE.parent)
        shutil.copyfile(project / "LICENSE.pugixml", sdk_project / "LICENSE.pugixml")
        write_sdk_project(sdk_project)
        for sdk, (archive, headers) in slices.items():
            verify_sdk_composition(work, sdk_project, args.bin.resolve(strict=True), sdk, archive, headers)


if __name__ == "__main__":
    main()
