#!/usr/bin/env python3
"""Build test XCFrameworks from public synthetic sources, never checked-in binaries."""
import json
import os
from pathlib import Path
import platform
import plistlib
import shutil
import subprocess
import tempfile


def run(*args, **kwargs):
    return subprocess.run(args, check=True, text=True, **kwargs)


def bundle(work, parent, name, value):
    scratch = work / name
    headers = scratch / "Headers"
    headers.mkdir(parents=True)
    (headers / f"{name}.h").write_text(f"int {name.lower()}_value(void);\n")
    (headers / "module.modulemap").write_text(f'module {name} {{ header "{name}.h" export * }}\n')
    source = scratch / "value.c"
    source.write_text(f"int {name.lower()}_value(void) {{ return {value}; }}\n")
    obj = scratch / "value.o"
    archive = scratch / f"lib{name}.a"
    destination = parent / "Vendor" / f"{name}.xcframework"
    if platform.system() == "Darwin":
        run("xcrun", "clang", "-c", str(source), "-o", str(obj))
        run("xcrun", "ar", "rcs", str(archive), str(obj))
        run("xcodebuild", "-create-xcframework", "-library", str(archive), "-headers", str(headers),
            "-output", str(destination))
    else:
        # On Linux, prove conversion and Swift manifest loading with a real Mach-O archive.
        # Linking and running the generated package is verified only on macOS.
        run("clang", "-target", "arm64-apple-macos11", "-c", str(source), "-o", str(obj))
        run("llvm-ar", "rcs", str(archive), str(obj))
        slice_dir = destination / "macos-arm64"
        slice_dir.mkdir(parents=True)
        shutil.copyfile(archive, slice_dir / archive.name)
        shutil.copytree(headers, slice_dir / "Headers")
        (destination / "Info.plist").write_bytes(plistlib.dumps({
            "CFBundlePackageType": "XFWK", "XCFrameworkFormatVersion": "1.0",
            "AvailableLibraries": [{"LibraryIdentifier": "macos-arm64", "LibraryPath": archive.name,
                                    "HeadersPath": "Headers", "SupportedArchitectures": ["arm64"],
                                    "SupportedPlatform": "macos"}],
        }))
    slices = plistlib.loads((destination / "Info.plist").read_bytes())["AvailableLibraries"]
    assert len(slices) == 1
    return destination.relative_to(parent) / slices[0]["LibraryIdentifier"]


def verify(work):
    parent = work / "source"
    (parent / "include").mkdir(parents=True)
    slices = {name: bundle(work, parent, name, value) for name, value in [("First", 19), ("Second", 23)]}
    source = parent / "CMakeLists.txt"
    declarations = "\n".join(
        f"""add_library({name}::Binary STATIC IMPORTED)
set_target_properties({name}::Binary PROPERTIES
  IMPORTED_LOCATION "${{CMAKE_CURRENT_SOURCE_DIR}}/{slice_path}/lib{name}.a"
  INTERFACE_INCLUDE_DIRECTORIES "${{CMAKE_CURRENT_SOURCE_DIR}}/{slice_path}/Headers")"""
        for name, slice_path in slices.items()
    )
    recipe = f"""cmake_minimum_required(VERSION 4.5)
project(BinaryFixture LANGUAGES C)
{declarations}
add_library(sample-child STATIC child.c)
target_link_libraries(sample-child PRIVATE First::Binary Second::Binary)
add_library(sample-sdk STATIC sdk.c)
target_include_directories(sample-sdk PUBLIC include)
target_link_libraries(sample-sdk PRIVATE sample-child)
"""
    source.write_text(recipe)
    (parent / "include" / "sdk.h").write_text("int answer(void);\n")
    (parent / "sdk.c").write_text("int child(void);\nint answer(void) { return child(); }\n")
    (parent / "child.c").write_text(
        '#include <First.h>\n#include <Second.h>\n'
        "int child(void) { return first_value() + second_value(); }\n")
    mapping = work / "mapping.json"
    entries = {f"{name}::Binary": {"binaryTarget": {"path": f"Vendor/{name}.xcframework"}} for name in slices}
    mapping.write_text(json.dumps(entries))
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parent / "build" / "cmake2spm"))
    command = [converter, str(parent), "sample-sdk", "--module-name", "SampleSDK",
               "--headers", "include", "--package-map", str(mapping)]
    if platform.system() != "Darwin":
        command += ["-DCMAKE_OSX_ARCHITECTURES=arm64"]
    staged = work / "staged"
    run(*command, "--stage-dir", str(staged))
    package = json.loads(run("swift", "package", "--package-path", str(staged), "dump-package",
                             capture_output=True).stdout)
    graph = {target["name"]: (target["type"], [dep["byName"][0] for dep in target["dependencies"]])
             for target in package["targets"]}
    assert graph == {"SampleSDK": ("regular", ["sample_child"]),
                     "sample_child": ("regular", ["First", "Second"]),
                     "First": ("binary", []), "Second": ("binary", [])}, graph
    assert not package["dependencies"]
    assert str(work) not in (staged / "Package.swift").read_text()

    if platform.system() == "Darwin":
        (staged / "CMakeLists.txt").unlink()
        consumer = work / "consumer"
        sources = consumer / "Sources" / "Smoke"
        sources.mkdir(parents=True)
        (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "SampleSDK", package: "staged")])])
""")
        (sources / "main.swift").write_text("import SampleSDK\nprecondition(answer() == 42)\n")
        for config in ("debug", "release"):
            run("swift", "run", "--package-path", str(consumer), "-c", config, "Smoke", timeout=120)

    def reject(receipt):
        rejected = work / "rejected"
        result = subprocess.run([*command, "--stage-dir", str(rejected)], capture_output=True, text=True)
        assert result.returncode and not rejected.exists() and receipt in result.stderr, result.stderr

    mapping.write_text(json.dumps({**entries, "Unused::Binary": {"binaryTarget": {"path": "Vendor/Extra.xcframework"}}}))
    reject("unused binaryTarget mapping")
    mapping.write_text(json.dumps({**entries, "First::Binary": {"binaryTarget": {"path": "../First.xcframework"}}}))
    reject("path must stay inside the package")
    mapping.write_text(json.dumps(entries))
    source.write_text(recipe + "\nadd_library(sample_child STATIC other.c)\n"
                      "target_link_libraries(sample-sdk PRIVATE sample_child)\n")
    (parent / "other.c").write_text("int other(void) { return 0; }\n")
    reject("Invalid or duplicate SwiftPM target name: sample_child")
    first_archive = parent / slices["First"] / "libFirst.a"
    unlisted = first_archive.with_name("libUnlisted.a")
    shutil.copyfile(parent / slices["Second"] / "libSecond.a", unlisted)
    source.write_text(recipe.replace("/libFirst.a", "/libUnlisted.a"))
    reject("CMake archive does not match the selected XCFramework slice")
    source.write_text(recipe)
    plist = first_archive.parents[1] / "Info.plist"
    metadata = plistlib.loads(plist.read_bytes())
    first = metadata["AvailableLibraries"][0]
    metadata["AvailableLibraries"] = [{**first, "SupportedPlatformVariant": "simulator"}]
    plist.write_bytes(plistlib.dumps(metadata))
    reject("Missing macOS XCFramework slice")
    metadata["AvailableLibraries"] = [first, {**first, "LibraryIdentifier": "other"}]
    plist.write_bytes(plistlib.dumps(metadata))
    reject("Ambiguous macOS XCFramework slice")
    print("PASS: transitive local XCFramework mappings and rejected unsafe mappings", flush=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="cmake2spm-binary-") as scratch:
        verify(Path(scratch).resolve())
