#!/usr/bin/env python3
"""Build an independent C++ SwiftPM client of a converted iOS XCFramework graph."""

import argparse
import hashlib
import io
import json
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
CONFIGURED_EXAMPLE = Path(__file__).resolve().parents[1] / "examples/84-ios-configured-header-graph"
FLAT_EXAMPLE = Path(__file__).resolve().parents[1] / "examples/85-ios-private-interface-forwarding"
MIXED_EXAMPLE = Path(__file__).resolve().parents[1] / "examples/86-ios-public-private-source-graph"
SIDE_BUNDLE = Path("Vendor/Side.xcframework")
MIXED_RESOURCES = MIXED_EXAMPLE / "variants/resources"
MIXED_CONFIGURED = MIXED_EXAMPLE / "variants/configured-header"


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


def copy_configured_example(project):
    shutil.copytree(CONFIGURED_EXAMPLE / "SDK", project,
                    ignore=shutil.ignore_patterns("Package.swift", "SwiftPMHeaders", "SwiftPMResources",
                                                  "generated", "Vendor", "LICENSE.pugixml"))


def verify_configured_graph(work, project, binary, sdk, archive, headers, utility=False):
    dest = work / (f"utility-configured-{sdk}" if utility else f"configured-{sdk}")
    dest.mkdir()
    generated = dest / "generated"
    env = {**os.environ, "CMAKE_GENERATOR": "Ninja"}
    command = [binary, project, "Wrapper", "--headers", "include", "--auto-xcframework",
               "--export-dependency-headers", "--resource-dir", "assets",
               "--configured-resource", "configured/settings.txt",
               "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_CXX_FLAGS_RELEASE=",
               "-DCMAKE_SYSTEM_NAME=iOS", f"-DCMAKE_OSX_SYSROOT={sdk}", "-DCMAKE_OSX_ARCHITECTURES=arm64",
               "-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0", f"-DPUGI_ARCHIVE={archive}", f"-DPUGI_HEADERS={headers}"]
    ordinary_command = command[:]
    if utility:
        command.extend(("-DPUGI_CONFIGURED_UTILITY=ON", "--prebuilt-header",
                        "model-definitions=generated/model_version.h"))
    manifest = subprocess.check_output([*command, "--print-manifest"], text=True, env=env).strip()
    run(*command, "--stage-dir", generated, env=env)
    assert manifest == (generated / "Package.swift").read_text().strip()
    if not utility:
        assert subprocess.check_output([*command, "--generated-header", "generated/model_version.h",
                                        "--print-manifest"], text=True, env=env).strip() == manifest
    for item in ('.iOS("16.0")', 'dependencies: ["Lower"]', 'dependencies: ["PugiBinary"]',
                 '.binaryTarget(name: "PugiBinary", path: "Vendor/PugiBinary.xcframework")',
                 '.library(name: "WrapperResources", targets: ["WrapperResources"])',
                 '.headerSearchPath("generated")'):
        assert item in manifest, manifest
    assert str(work) not in manifest
    assert (generated / "generated/model_version.h").read_text() == "#define MODEL_VERSION 42\n"
    assert not (project / "generated").exists()
    for file in sorted((project / BUNDLE).rglob("*")):
        if file.is_file():
            assert file.read_bytes() == (generated / file.relative_to(project)).read_bytes()
    assert (generated / "LICENSE.pugixml").read_bytes() == (project / "LICENSE.pugixml").read_bytes()
    model = json.loads(subprocess.check_output(["swift", "package", "--package-path", generated, "dump-package"],
                                               text=True, env=env))
    targets = {target["name"]: target for target in model["targets"]}
    for name, target in targets.items():
        paths = {setting["kind"]["headerSearchPath"]["_0"] for setting in target["settings"]
                 if "headerSearchPath" in setting["kind"]}
        assert ("generated" in paths) == (name == "Lower"), name

    # Compare the actual converter output with the committed native snapshots.
    snapshot = CONFIGURED_EXAMPLE / "SDK"

    def generated_files(root):
        paths = {Path("Package.swift")}
        for directory in ("SwiftPMHeaders", "SwiftPMResources", "generated"):
            paths.update(file.relative_to(root) for file in (root / directory).rglob("*") if file.is_file())
        return paths

    actual = generated_files(generated)
    expected = generated_files(snapshot)
    assert actual == expected, (actual - expected, expected - actual)
    for relative in sorted(actual):
        assert (generated / relative).read_bytes() == (snapshot / relative).read_bytes(), relative

    cmake = project / "CMakeLists.txt"
    original = cmake.read_text()
    rejected = dest / "rejected"
    def reject(*extra):
        result = subprocess.run([*command, *extra, "--stage-dir", rejected], text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env)
        assert result.returncode and not rejected.exists(), result.stdout
    reject("--generated-header", "generated/unknown.h")
    if utility:
        for options in (
            [*ordinary_command, "-DPUGI_CONFIGURED_UTILITY=ON"],
            [*ordinary_command, "-DPUGI_CONFIGURED_UTILITY=ON", "--prebuilt-header", "other=generated/model_version.h"],
            [*command, "--generated-header", "generated/model_version.h"],
        ):
            result = subprocess.run([*options, "--stage-dir", rejected], text=True,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env)
            assert result.returncode and not rejected.exists(), result.stdout
    for changed in (
        original.replace('PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated"', '"${CMAKE_CURRENT_BINARY_DIR}/generated"'),
        original + '\ntarget_include_directories(Wrapper PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")\n',
        original + '\nfile(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/extra.h" "unproven")\n',
        original + '\nadd_custom_target(definitions COMMAND false)\nadd_dependencies(Lower definitions)\n',
    ):
        cmake.write_text(changed)
        reject()
    cmake.write_text(original)
    if utility:
        print(f"PASS: mapped iOS private configure utility stages identical snapshots and rejects unproven mappings for {sdk}", flush=True)
    else:
        print(f"PASS: automatic iOS configured header graph stages private inputs and resources and rejects unproven headers for {sdk}",
              flush=True)

    (generated / "CMakeLists.txt").unlink()
    consumer = dest / "consumer"
    shutil.copytree(CONFIGURED_EXAMPLE / "Consumer", consumer)
    for _ in build_sdk_executable(dest, consumer, sdk):
        pass
    resource_consumer = dest / "resources-consumer"
    shutil.copytree(CONFIGURED_EXAMPLE / "ResourceConsumer", resource_consumer)
    resource_env = dest / "resource-env"
    resource_env.mkdir()
    for output in build_sdk_executable(resource_env, resource_consumer, sdk):
        bundle, = output.glob("*_WrapperResources.bundle")
        resource, = bundle.rglob("Data/assets/models/model.xml")
        data, = bundle.rglob("Data/configured/settings.txt")
        assert resource.read_bytes() == (project / "assets/models/model.xml").read_bytes()
        assert data.read_text() == "42\n"
    if utility:
        print(f"PASS: independent C++ and Swift resource consumers link utility-header pugixml graph for {sdk} in Debug and Release", flush=True)
    else:
        print(f"PASS: independent C++ and Swift resource consumers link inferred-header pugixml graph for {sdk} in Debug and Release",
              flush=True)


def copy_flat_example(project):
    shutil.copytree(FLAT_EXAMPLE / "SDK", project,
                    ignore=shutil.ignore_patterns("Package.swift", "SwiftPMHeaders", "Vendor", "LICENSE.pugixml"))


def verify_flat_forwarding(work, project, binary, sdk, archive, headers, other_archive, nested=False):
    dest = work / f"{'nested' if nested else 'flat'}-forwarding-{sdk}"
    dest.mkdir()
    generated = dest / "generated"
    env = {**os.environ, "CMAKE_GENERATOR": "Ninja"}
    command = [binary, project, "Wrapper", "--headers", "include", "--auto-xcframework",
               "--forward-private-interfaces", "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_CXX_FLAGS_RELEASE=",
               "-DCMAKE_SYSTEM_NAME=iOS", f"-DCMAKE_OSX_SYSROOT={sdk}", "-DCMAKE_OSX_ARCHITECTURES=arm64",
               "-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0", f"-DPUGI_ARCHIVE={archive}", f"-DPUGI_HEADERS={headers}"]
    if nested:
        command.append("-DPUGI_NESTED_FORWARDING=ON")
    preview = subprocess.check_output([*command, "--print-manifest"], text=True, env=env)
    run(*command, "--stage-dir", generated, env=env)
    assert preview == (generated / "Package.swift").read_text()
    assert not any(name in preview for name in ("PrivateDependencies", "MixedDependencies", "BinaryDependencies"))
    assert '.iOS("16.0")' in preview
    assert '.binaryTarget(name: "PugiBinary", path: "Vendor/PugiBinary.xcframework")' in preview
    model = json.loads(run("swift", "package", "--package-path", generated, "dump-package", env=env))
    graph = {target["name"]: {item["byName"][0] for item in target["dependencies"]}
             for target in model["targets"]}
    assert graph == {"Offset": set(), "PugiBinary": set(), "Wrapper": {"PugiBinary", "Offset"}}, graph
    for file in sorted((project / BUNDLE).rglob("*")):
        if file.is_file():
            assert file.read_bytes() == (generated / file.relative_to(project)).read_bytes()
    assert (generated / "LICENSE.pugixml").read_bytes() == (project / "LICENSE.pugixml").read_bytes()
    snapshot = FLAT_EXAMPLE / "SDK"
    files = [generated / "Package.swift", *sorted(file for file in (generated / "SwiftPMHeaders").rglob("*") if file.is_file())]
    expected = {Path("Package.swift"), *(file.relative_to(snapshot) for file in (snapshot / "SwiftPMHeaders").rglob("*") if file.is_file())}
    assert {file.relative_to(generated) for file in files} == expected
    for file in files:
        relative = file.relative_to(generated)
        assert file.read_bytes() == (snapshot / relative).read_bytes(), relative

    cmake = project / "CMakeLists.txt"
    original = cmake.read_text()
    rejected = dest / "rejected"
    def reject(options):
        result = subprocess.run([*options, "--stage-dir", rejected], text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env)
        assert result.returncode and not rejected.exists(), result.stdout
    changes = [
        original.replace("Wrapper PRIVATE PrivateDependencies", "Wrapper PUBLIC PrivateDependencies"),
        original + "\ntarget_link_libraries(Offset PRIVATE Pugi::Binary)\n",
    ]
    if nested:
        changes.extend((
            original.replace("BinaryDependencies Offset)", "BinaryDependencies Offset BinaryDependencies)"),
            original.replace("BinaryDependencies Offset)", "BinaryDependencies Offset Pugi::Binary)"),
            original.replace("BinaryDependencies INTERFACE Pugi::Binary)", "BinaryDependencies INTERFACE PrivateDependencies)"),
            original + "\ntarget_compile_definitions(MixedDependencies INTERFACE EXTRA=1)\n",
        ))
    else:
        changes.append(original.replace("Pugi::Binary Offset)", "Pugi::Binary Offset Pugi::Binary)"))
    for change in changes:
        cmake.write_text(change)
        reject(command)
    cmake.write_text(original)
    reject([f"-DPUGI_ARCHIVE={other_archive}" if str(arg).startswith("-DPUGI_ARCHIVE=") else arg for arg in command])
    (generated / "CMakeLists.txt").unlink()
    consumer = dest / "consumer"
    shutil.copytree(FLAT_EXAMPLE / "Consumer", consumer)
    for _ in build_sdk_executable(dest, consumer, sdk):
        pass
    kind = "nested" if nested else "flat"
    print(f"PASS: automatic {kind} iOS PRIVATE INTERFACE source and binary forwarding links pinned pugixml for {sdk} in Debug and Release", flush=True)


def copy_mixed_example(project):
    shutil.copytree(MIXED_EXAMPLE / "SDK", project,
                    ignore=shutil.ignore_patterns("Package.swift", "SwiftPMHeaders", "Vendor", "LICENSE.pugixml"))


def prepare_side_binary(work, project):
    work.mkdir()
    headers = work / "Headers"
    headers.mkdir()
    (headers / "Side.h").write_text(
        '#pragma once\n#ifdef __cplusplus\nextern "C" {\n#endif\n'
        'int side_value(void);\n#ifdef __cplusplus\n}\n#endif\n')
    (headers / "module.modulemap").write_text('module Side { header "Side.h" export * }\n')
    source = work / "side.c"
    source.write_text("int side_value(void) { return 40; }\n")
    inputs = []
    for sdk in ("iphoneos", "iphonesimulator"):
        destination = work / sdk
        destination.mkdir()
        obj, lib = destination / "side.o", destination / "libSide.a"
        run("xcrun", "--sdk", sdk, "clang", "-target", triple(sdk), "-c", source, "-o", obj)
        run("xcrun", "--sdk", sdk, "ar", "rcs", lib, obj)
        inputs.extend(("-library", lib, "-headers", headers))
    run("xcodebuild", "-create-xcframework", *inputs, "-output", project / SIDE_BUNDLE)
    specs = plistlib.loads((project / SIDE_BUNDLE / "Info.plist").read_bytes())["AvailableLibraries"]
    slices = {}
    for spec in specs:
        assert spec["SupportedPlatform"] == "ios"
        assert spec["SupportedArchitectures"] == ["arm64"]
        sdk = "iphonesimulator" if spec.get("SupportedPlatformVariant") == "simulator" else "iphoneos"
        root = SIDE_BUNDLE / spec["LibraryIdentifier"]
        slices[sdk] = root / spec["LibraryPath"], root / spec["HeadersPath"]
    assert len(specs) == 2 and set(slices) == {"iphoneos", "iphonesimulator"}
    return slices


def verify_mixed_graph(work, project, binary, sdk, pugi, side, other_side):
    dest = work / f"mixed-public-private-{sdk}"
    dest.mkdir()
    generated = dest / "generated"
    env = {**os.environ, "CMAKE_GENERATOR": "Ninja"}
    command = [binary, project, "Wrapper", "--headers", "include", "--auto-xcframework",
               "--export-dependency-headers", "--forward-private-interfaces",
               "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_CXX_FLAGS_RELEASE=",
               "-DCMAKE_SYSTEM_NAME=iOS", f"-DCMAKE_OSX_SYSROOT={sdk}", "-DCMAKE_OSX_ARCHITECTURES=arm64",
               "-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0", f"-DPUGI_ARCHIVE={pugi[0]}", f"-DPUGI_HEADERS={pugi[1]}",
               f"-DSIDE_ARCHIVE={side[0]}", f"-DSIDE_HEADERS={side[1]}"]
    preview = subprocess.check_output([*command, "--print-manifest"], text=True, env=env)
    run(*command, "--stage-dir", generated, env=env)
    assert preview == (generated / "Package.swift").read_text()
    assert '.iOS("16.0")' in preview
    assert not any(name in preview for name in ("PrivateLeaf", "PrivateDependencies", str(work)))
    model = json.loads(run("swift", "package", "--package-path", generated, "dump-package", env=env))
    graph = {target["name"]: {item["byName"][0] for item in target["dependencies"]}
             for target in model["targets"]}
    assert graph == {"Lower": {"PugiBinary"}, "Offset": set(), "PugiBinary": set(),
                     "Side": set(), "Wrapper": {"Lower", "Side", "Offset"}}, graph
    for bundle in (BUNDLE, SIDE_BUNDLE):
        for file in sorted((project / bundle).rglob("*")):
            if file.is_file():
                assert file.read_bytes() == (generated / file.relative_to(project)).read_bytes()
    assert (generated / "LICENSE.pugixml").read_bytes() == (project / "LICENSE.pugixml").read_bytes()
    snapshot = MIXED_EXAMPLE / "SDK"
    expected = {Path("Package.swift"), *(file.relative_to(snapshot) for file in (snapshot / "SwiftPMHeaders").rglob("*") if file.is_file())}
    payload = {file.relative_to(generated): file.read_bytes() for file in
               [generated / "Package.swift", *sorted(file for file in (generated / "SwiftPMHeaders").rglob("*") if file.is_file())]}
    assert set(payload) == expected, (set(payload), expected)
    for relative, content in payload.items():
        assert content == (snapshot / relative).read_bytes(), relative
    cmake = project / "CMakeLists.txt"
    original = cmake.read_text()
    rejected = dest / "rejected"

    def reject(options):
        result = subprocess.run([*options, "--stage-dir", rejected], text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env)
        assert result.returncode and not rejected.exists(), result.stdout

    try:
        for change in (
            original.replace("PUBLIC Lower PRIVATE PrivateDependencies", "PUBLIC Lower PrivateDependencies"),
            original.replace("Side::Binary Offset)", "Side::Binary Offset Side::Binary)"),
            original.replace("Side::Binary Offset)", "Pugi::Binary Offset)"),
            original.replace("PrivateLeaf INTERFACE Side::Binary Offset)", "PrivateLeaf INTERFACE PrivateDependencies Offset)"),
            original + "\ntarget_compile_definitions(PrivateLeaf INTERFACE EXTRA=1)\n",
        ):
            cmake.write_text(change)
            reject(command)
    finally:
        cmake.write_text(original)
    reject([f"-DSIDE_ARCHIVE={other_side[0]}" if str(arg).startswith("-DSIDE_ARCHIVE=") else arg for arg in command])
    (generated / "CMakeLists.txt").unlink()
    consumer = dest / "consumer"
    shutil.copytree(MIXED_EXAMPLE / "Consumer", consumer)
    for _ in build_sdk_executable(dest, consumer, sdk):
        pass
    print(f"PASS: automatic mixed PUBLIC source and nested PRIVATE iOS INTERFACE binary graph links for {sdk} in Debug and Release", flush=True)
    return payload

def add_mixed_resource_inputs(project):
    shutil.copytree(MIXED_RESOURCES / "assets", project / "assets")
    shutil.copyfile(MIXED_RESOURCES / "settings.txt.in", project / "settings.txt.in")


def add_mixed_configured_inputs(project):
    shutil.copyfile(MIXED_CONFIGURED / "offset.cpp", project / "offset/offset.cpp")
    shutil.copyfile(MIXED_CONFIGURED / "offset_value.h.in", project / "offset/offset_value.h.in")


def verify_mixed_resources(work, project, binary, sdk, pugi, side, configured=False, utility=False):
    assert not utility or configured
    mode = "utility" if utility else "configured" if configured else "resources"
    dest = work / f"mixed-{mode}-{sdk}"
    dest.mkdir()
    generated = dest / "generated"
    env = {**os.environ, "CMAKE_GENERATOR": "Ninja"}
    command = [binary, project, "Wrapper", "--headers", "include", "--auto-xcframework",
               "--export-dependency-headers", "--forward-private-interfaces",
               "--resource-dir", "assets", "--configured-resource", "configured/settings.txt",
               "-DPUGI_RESOURCES=ON", "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_CXX_FLAGS_RELEASE=",
               "-DCMAKE_SYSTEM_NAME=iOS", f"-DCMAKE_OSX_SYSROOT={sdk}", "-DCMAKE_OSX_ARCHITECTURES=arm64",
               "-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0", f"-DPUGI_ARCHIVE={pugi[0]}", f"-DPUGI_HEADERS={pugi[1]}",
               f"-DSIDE_ARCHIVE={side[0]}", f"-DSIDE_HEADERS={side[1]}"]
    if configured:
        command.append("-DPUGI_CONFIGURED_OFFSET=ON")
    ordinary_command = command[:]
    if utility:
        command.extend(("-DPUGI_OFFSET_UTILITY=ON", "--prebuilt-header", "offset-definitions=generated/offset_value.h"))
    preview = subprocess.check_output([*command, "--print-manifest"], text=True, env=env)
    run(*command, "--stage-dir", generated, env=env)
    assert preview == (generated / "Package.swift").read_text()
    assert '.iOS("16.0")' in preview
    assert '.library(name: "WrapperResources", targets: ["WrapperResources"])' in preview
    assert not any(name in preview for name in ("PrivateLeaf", "PrivateDependencies", str(work)))
    model = json.loads(run("swift", "package", "--package-path", generated, "dump-package", env=env))
    graph = {target["name"]: {item["byName"][0] for item in target["dependencies"]}
             for target in model["targets"]}
    assert graph == {"Lower": {"PugiBinary"}, "Offset": set(), "PugiBinary": set(), "Side": set(),
                     "Wrapper": {"Lower", "Side", "Offset"}, "WrapperResources": set()}, graph
    for bundle in (BUNDLE, SIDE_BUNDLE):
        for file in sorted((project / bundle).rglob("*")):
            if file.is_file():
                assert file.read_bytes() == (generated / file.relative_to(project)).read_bytes()
    assert (generated / "LICENSE.pugixml").read_bytes() == (project / "LICENSE.pugixml").read_bytes()
    resource_root = generated / "SwiftPMResources/Data"
    assert (resource_root / "assets/models/model.xml").read_bytes() == (project / "assets/models/model.xml").read_bytes()
    assert (resource_root / "configured/settings.txt").read_text() == "42\n"
    assert not (project / "configured").exists()
    if configured:
        assert (generated / "generated/offset_value.h").read_text() == "#pragma once\n#define OFFSET_VALUE 2\n"
        assert not (project / "generated").exists()
        owners = {target["name"] for target in model["targets"]
                  if any(setting["kind"].get("headerSearchPath", {}).get("_0") == "generated"
                         for setting in target.get("settings", []))}
        assert owners == {"Offset"}, owners
        assert not any(b"offset_value.h" in file.read_bytes()
                       for file in (generated / "SwiftPMHeaders").rglob("*") if file.is_file())
        if not utility:
            explicit = subprocess.check_output([*command, "--generated-header", "generated/offset_value.h", "--print-manifest"], text=True, env=env)
            assert explicit == preview
    files = [generated / "Package.swift"]
    files += sorted(file for folder in ("SwiftPMHeaders", "SwiftPMResources")
                    for file in (generated / folder).rglob("*") if file.is_file())
    if configured:
        files.append(generated / "generated/offset_value.h")
        expected = {Path("Package.swift"), Path("generated/offset_value.h"),
                    *(file.relative_to(MIXED_CONFIGURED)
                      for folder in ("SwiftPMHeaders", "SwiftPMResources")
                      for file in (MIXED_CONFIGURED / folder).rglob("*") if file.is_file())}
        payload = {file.relative_to(generated): file.read_bytes() for file in files}
        assert set(payload) == expected, (set(payload), expected)
        for relative, content in payload.items():
            assert content == (MIXED_CONFIGURED / relative).read_bytes(), relative
    else:
        expected = {Path("Package.swift"), *(file.relative_to(MIXED_RESOURCES)
                    for folder in ("SwiftPMHeaders", "SwiftPMResources")
                    for file in (MIXED_RESOURCES / folder).rglob("*") if file.is_file())}
        payload = {file.relative_to(generated): file.read_bytes() for file in files}
        assert set(payload) == expected, (set(payload), expected)
        for relative, content in payload.items():
            assert content == (MIXED_RESOURCES / relative).read_bytes(), relative
    rejected = dest / "rejected"

    def reject(extra, diagnostic):
        result = subprocess.run([*command, *extra, "--stage-dir", rejected], text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env)
        assert result.returncode and diagnostic in result.stdout and not rejected.exists(), result.stdout

    for binary_headers in (pugi[1], side[1]):
        marker = project / binary_headers / "runtime.txt"
        marker.write_text("not a resource\n")
        try:
            reject(["--resource", str(marker.relative_to(project))], "Runtime resource overlaps an XCFramework mapping")
        finally:
            marker.unlink()
    reject(["--resource", "wrapper.cpp", "--resource-extension", ".cpp"], "Runtime resource overlaps a compiled source")
    reject(["--configured-resource", "not-produced.txt"], "Configured resource was not produced")
    if configured:
        if utility:
            for options in (
                [*ordinary_command, "-DPUGI_OFFSET_UTILITY=ON"],
                [*ordinary_command, "-DPUGI_OFFSET_UTILITY=ON", "--prebuilt-header", "other=generated/offset_value.h"],
                [*command, "--generated-header", "generated/offset_value.h"],
            ):
                result = subprocess.run([*options, "--stage-dir", rejected], text=True,
                                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env)
                assert result.returncode and not rejected.exists(), result.stdout
        else:
            reject(["--generated-header", "generated/unproven.h"], "Explicit iOS generated headers must match")
        cmake = project / "CMakeLists.txt"
        original = cmake.read_text()
        try:
            changes = [
                original.replace('target_include_directories(Offset PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")',
                                 'target_include_directories(Offset PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/generated")'),
                original + '\ntarget_include_directories(Wrapper PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")'
                '\ntarget_sources(Wrapper PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated/offset_value.h")\n',
            ]
            if utility:
                changes += [original + '\nadd_custom_target(other COMMAND false)\nadd_dependencies(Offset other)\n',
                            original + '\nadd_dependencies(Wrapper offset-definitions)\n',
                            original + '\ntarget_link_libraries(Offset PRIVATE Lower)\n',
                            original + '\ntarget_compile_options(Offset INTERFACE -Wextra)\n']
            for change in changes:
                cmake.write_text(change)
                result = subprocess.run([*command, "--stage-dir", rejected], text=True,
                                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env)
                assert result.returncode and not rejected.exists(), result.stdout
        finally:
            cmake.write_text(original)
    (generated / "CMakeLists.txt").unlink()
    consumer = dest / "consumer"
    shutil.copytree(MIXED_EXAMPLE / "Consumer", consumer)
    for _ in build_sdk_executable(dest, consumer, sdk):
        pass
    resource_consumer = dest / "resources-consumer"
    shutil.copytree(MIXED_RESOURCES / "ResourceConsumer", resource_consumer)
    resource_env = dest / "resource-env"
    resource_env.mkdir()
    for output in build_sdk_executable(resource_env, resource_consumer, sdk):
        bundle, = output.glob("*_WrapperResources.bundle")
        data, = bundle.rglob("Data/configured/settings.txt")
        resource, = bundle.rglob("Data/assets/models/model.xml")
        assert data.read_text() == "42\n"
        assert resource.read_bytes() == (project / "assets/models/model.xml").read_bytes()
    if utility:
        print(f"PASS: iOS mixed PRIVATE forwarding stages a mapped configure utility leaf without running it for {sdk} in Debug and Release", flush=True)
    elif configured:
        print(f"PASS: iOS mixed PRIVATE forwarding stages proven configure-generated leaf header and resources for {sdk} in Debug and Release", flush=True)
    else:
        print(f"PASS: iOS mixed PUBLIC PRIVATE graph stages local and configured resources and links independent C++ and Swift consumers for {sdk} in Debug and Release", flush=True)
    return payload


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path)
    parser.add_argument("--prepare-configured-graph", type=Path, metavar="NEW_DIRECTORY")
    parser.add_argument("--prepare-flat-forwarding", type=Path, metavar="NEW_DIRECTORY")
    parser.add_argument("--prepare-mixed-graph", type=Path, metavar="NEW_DIRECTORY")
    parser.add_argument("--prepare-mixed-resource-graph", type=Path, metavar="NEW_DIRECTORY")
    parser.add_argument("--prepare-mixed-configured-graph", type=Path, metavar="NEW_DIRECTORY")
    args = parser.parse_args()
    if args.prepare_mixed_graph or args.prepare_mixed_resource_graph or args.prepare_mixed_configured_graph:
        selected = [path for path in (args.prepare_mixed_graph, args.prepare_mixed_resource_graph, args.prepare_mixed_configured_graph) if path]
        assert len(selected) == 1
        project = selected[0].resolve()
        copy_mixed_example(project)
        if args.prepare_mixed_resource_graph or args.prepare_mixed_configured_graph:
            add_mixed_resource_inputs(project)
        if args.prepare_mixed_configured_graph:
            add_mixed_configured_inputs(project)
        with tempfile.TemporaryDirectory(prefix="cmake2spm-prepare-mixed-") as folder:
            work = Path(folder).resolve()
            slices = prepare_binary(work, project)
            side = prepare_side_binary(work / "side", project)
        for sdk, (archive, headers) in slices.items():
            print(f"{sdk}: -DPUGI_ARCHIVE={archive} -DPUGI_HEADERS={headers} -DSIDE_ARCHIVE={side[sdk][0]} -DSIDE_HEADERS={side[sdk][1]}")
        return
    if args.prepare_configured_graph or args.prepare_flat_forwarding:
        assert not (args.prepare_configured_graph and args.prepare_flat_forwarding)
        project = (args.prepare_configured_graph or args.prepare_flat_forwarding).resolve()
        (copy_configured_example if args.prepare_configured_graph else copy_flat_example)(project)
        with tempfile.TemporaryDirectory(prefix="cmake2spm-prepare-pugi-") as folder:
            slices = prepare_binary(Path(folder).resolve(), project)
        for sdk, (archive, headers) in slices.items():
            print(f"{sdk}: -DPUGI_ARCHIVE={archive} -DPUGI_HEADERS={headers}")
        return
    if not args.bin:
        parser.error("--bin is required unless preparing the example")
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
        configured_project = work / "configured-project"
        copy_configured_example(configured_project)
        shutil.copytree(project / BUNDLE.parent, configured_project / BUNDLE.parent)
        shutil.copyfile(project / "LICENSE.pugixml", configured_project / "LICENSE.pugixml")
        for sdk, (archive, headers) in slices.items():
            verify_configured_graph(work, configured_project, args.bin.resolve(strict=True), sdk, archive, headers)
            verify_configured_graph(work, configured_project, args.bin.resolve(strict=True), sdk, archive, headers, utility=True)
        flat_project = work / "flat-project"
        copy_flat_example(flat_project)
        shutil.copytree(project / BUNDLE.parent, flat_project / BUNDLE.parent)
        shutil.copyfile(project / "LICENSE.pugixml", flat_project / "LICENSE.pugixml")
        for sdk, (archive, headers) in slices.items():
            other = "iphonesimulator" if sdk == "iphoneos" else "iphoneos"
            verify_flat_forwarding(work, flat_project, args.bin.resolve(strict=True), sdk, archive, headers, slices[other][0])
            verify_flat_forwarding(work, flat_project, args.bin.resolve(strict=True), sdk, archive, headers, slices[other][0], nested=True)
        mixed_project = work / "mixed-project"
        copy_mixed_example(mixed_project)
        shutil.copytree(project / BUNDLE.parent, mixed_project / BUNDLE.parent)
        shutil.copyfile(project / "LICENSE.pugixml", mixed_project / "LICENSE.pugixml")
        sides = prepare_side_binary(work / "side", mixed_project)
        snapshots = []
        for sdk, pugi in slices.items():
            other = "iphonesimulator" if sdk == "iphoneos" else "iphoneos"
            snapshots.append(verify_mixed_graph(work, mixed_project, args.bin.resolve(strict=True),
                                               sdk, pugi, sides[sdk], sides[other]))
        assert snapshots[0] == snapshots[1]
        add_mixed_resource_inputs(mixed_project)
        resource_snapshots = [verify_mixed_resources(work, mixed_project, args.bin.resolve(strict=True),
                                                     sdk, pugi, sides[sdk])
                              for sdk, pugi in slices.items()]
        assert resource_snapshots[0] == resource_snapshots[1]
        add_mixed_configured_inputs(mixed_project)
        configured_snapshots = [verify_mixed_resources(work, mixed_project, args.bin.resolve(strict=True),
                                                       sdk, pugi, sides[sdk], configured=True)
                                for sdk, pugi in slices.items()]
        assert configured_snapshots[0] == configured_snapshots[1]
        utility_snapshots = [verify_mixed_resources(work, mixed_project, args.bin.resolve(strict=True),
                                                    sdk, pugi, sides[sdk], configured=True, utility=True)
                             for sdk, pugi in slices.items()]
        assert utility_snapshots[0] == utility_snapshots[1] == configured_snapshots[0]


if __name__ == "__main__":
    main()
