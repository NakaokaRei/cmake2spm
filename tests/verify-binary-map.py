#!/usr/bin/env python3
"""Build test XCFrameworks from public synthetic sources, never checked-in binaries."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import plistlib
import shutil
import subprocess
import tempfile
from urllib.request import urlopen
from zipfile import ZipFile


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
        run("xcrun", "--sdk", "macosx", "clang", "-mmacosx-version-min=13.0",
            "-c", str(source), "-o", str(obj))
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


def fetch_pinned_ios_cmake(source):
    commit = "b36d5bce6f9a2d11d9f144bd5882ba31cfdca420"
    url = f"https://raw.githubusercontent.com/leetal/ios-cmake/{commit}/ios.toolchain.cmake"
    with urlopen(url, timeout=30) as response:
        data = response.read(128 * 1024 + 1)
    if len(data) > 128 * 1024:
        raise RuntimeError("Pinned ios-cmake toolchain exceeds size limit")
    blob = hashlib.sha1(f"blob {len(data)}\0".encode("ascii") + data).hexdigest()
    if blob != "526ae983d97329f32c61df726295d1749d9020f2":
        raise RuntimeError("Unexpected ios-cmake toolchain contents")
    (source / "ios.toolchain.cmake").write_bytes(data)


def run_swift_consumer(stage, consumer):
    (stage / "CMakeLists.txt").unlink()
    sources = consumer / "Sources" / "Smoke"
    sources.mkdir(parents=True)
    (consumer / "Package.swift").write_text(f"""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", platforms: [.macOS("13.0")],
    dependencies: [.package(path: "../{stage.name}")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "SampleSDK", package: "{stage.name}")])])
""")
    (sources / "main.swift").write_text("import SampleSDK\nprecondition(answer() == 42)\n")
    for config in ("debug", "release"):
        run("swift", "run", "--package-path", str(consumer), "-c", config, "Smoke", timeout=120)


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
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build" / "cmake2spm"))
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

    # CMake can name an imported archive outside the mapped XCFramework while
    # SwiftPM must still use the matching slice and its declared headers.
    first_original = parent / slices["First"] / "libFirst.a"
    external = parent / "Prebuilt" / "libFirst.a"
    external.parent.mkdir()
    shutil.copyfile(first_original, external)
    external_recipe = recipe.replace(f"/{slices['First']}/libFirst.a", "/Prebuilt/libFirst.a", 1)
    assert external_recipe != recipe
    source.write_text(external_recipe)
    external_stage = work / "external"
    native_toolchain = platform.system() == "Darwin" and platform.machine() == "arm64"
    if native_toolchain:
        arch = platform.machine()
        (parent / "native-macos.cmake").write_text(
            'set(CMAKE_SYSTEM_NAME Darwin)\n'
            f'set(CMAKE_SYSTEM_PROCESSOR "{arch}")\n'
            f'set(CMAKE_OSX_ARCHITECTURES "{arch}" CACHE STRING "")\n'
            'set(CMAKE_OSX_SYSROOT macosx CACHE STRING "")\n'
            'set(CMAKE_OSX_DEPLOYMENT_TARGET "${CMAKE_OSX_DEPLOYMENT_TARGET}" CACHE STRING "")\n')
        toolchain = "-DCMAKE_TOOLCHAIN_FILE=native-macos.cmake"
        no_minimum = [toolchain, "-DCMAKE_OSX_DEPLOYMENT_TARGET="]
        wrong = work / "wrong-toolchain"
        rejected = subprocess.run([*command, *no_minimum, f"-DCMAKE_C_FLAGS=-target {arch}-apple-macos14.0",
                                   "--stage-dir", str(wrong)], capture_output=True, text=True)
        assert rejected.returncode and not wrong.exists(), rejected.stdout
        assert "target or deployment override in the macOS toolchain compile flags" in rejected.stderr, rejected.stderr
        run(*command, *no_minimum, "--stage-dir", str(external_stage))
    else:
        run(*command, "--stage-dir", str(external_stage))
    assert (external_stage / "Package.swift").read_text() == (staged / "Package.swift").read_text()
    if native_toolchain:
        minimum_options = [toolchain, "-DCMAKE_OSX_DEPLOYMENT_TARGET=13.0"]
        rejected_cases = [
            (["-DCMAKE_OSX_DEPLOYMENT_TARGET=12.0"], "Mach-O deployment target exceeds"),
            (["-DCMAKE_OSX_DEPLOYMENT_TARGET=13.0", "--macos-minimum", "14.0"],
             "--macos-minimum conflicts with CMAKE_OSX_DEPLOYMENT_TARGET"),
        ]
        for idx, (options, diagnostic) in enumerate(rejected_cases):
            dest = work / f"bad-deployment-{idx}"
            rejected = subprocess.run([*command, toolchain, *options, "--stage-dir", str(dest)],
                                      capture_output=True, text=True)
            assert rejected.returncode and not dest.exists(), rejected.stdout
            assert diagnostic in rejected.stderr, rejected.stderr
        shutil.rmtree(external_stage)
        run(*command, *minimum_options, "--macos-minimum", "13.0.0", "--stage-dir", str(external_stage))
        manifest = (external_stage / "Package.swift").read_text()
        assert '.macOS("13.0")' in manifest, manifest
    shutil.rmtree(external_stage / "Prebuilt")
    source.write_text(recipe)

    if platform.system() == "Darwin":
        shutil.rmtree(staged)
        external_stage.rename(staged)
        run_swift_consumer(staged, work / "consumer")
        if native_toolchain:
            print("PASS: native macOS CMake toolchain with a mapped XCFramework in Debug and Release", flush=True)
            print("PASS: verified CMake macOS deployment target and archive minimum in Debug and Release", flush=True)
            fetch_pinned_ios_cmake(parent)
            upstream_stage = work / "ios-cmake-stage"
            run(*command, "-DCMAKE_TOOLCHAIN_FILE=ios.toolchain.cmake", "-DPLATFORM=MAC_ARM64",
                "-DDEPLOYMENT_TARGET=13.0", "-DENABLE_VISIBILITY=ON",
                "--omit-flag", "-fvisibility=default", "--stage-dir", str(upstream_stage),
                env={**os.environ, "CMAKE_GENERATOR": "Ninja"})
            manifest = (upstream_stage / "Package.swift").read_text()
            assert '.macOS("13.0")' in manifest, manifest
            assert manifest.count(".binaryTarget(") == 2, manifest
            run_swift_consumer(upstream_stage, work / "ios-cmake-consumer")
            print("PASS: pinned ios-cmake MAC_ARM64 with Ninja and SwiftPM Debug and Release", flush=True)

    verification_zip = work / "First.zip"
    first_bundle = parent / "Vendor" / "First.xcframework"
    def write_verification_zip(*, change_header=False):
        with ZipFile(verification_zip, "w") as zip_file:
            for file in sorted(first_bundle.rglob("*")):
                if file.is_file():
                    data = file.read_bytes()
                    if change_header and file.name == "First.h":
                        data = data.replace(b"first_value", b"other_value")
                    zip_file.writestr(file.relative_to(first_bundle.parent).as_posix(), data)
        return hashlib.sha256(verification_zip.read_bytes()).hexdigest()

    url = "https://example.invalid/releases/First.zip"
    checksum = write_verification_zip()
    remote = {**entries, "First::Binary": {"binaryTarget": {
        "path": "Vendor/First.xcframework", "url": url, "checksum": checksum,
        "verificationZip": verification_zip.name,
    }}}
    mapping.write_text(json.dumps(remote))
    remote_stage = work / "remote"
    run(*command, "--stage-dir", str(remote_stage))
    remote_package = json.loads(run("swift", "package", "--package-path", str(remote_stage),
                                    "dump-package", capture_output=True).stdout)
    first = next(target for target in remote_package["targets"] if target["name"] == "First")
    assert first["type"] == "binary" and first["url"] == url and first["checksum"] == checksum
    text = (remote_stage / "Package.swift").read_text()
    assert str(work) not in text and "Vendor/First.xcframework" not in text

    def reject(receipt):
        rejected = work / "rejected"
        result = subprocess.run([*command, "--stage-dir", str(rejected)], capture_output=True, text=True)
        assert result.returncode and not rejected.exists() and receipt in result.stderr, result.stderr

    remote["First::Binary"]["binaryTarget"]["checksum"] = "0" * 64
    mapping.write_text(json.dumps(remote))
    reject("SHA256 checksum mismatch")
    remote["First::Binary"]["binaryTarget"]["checksum"] = write_verification_zip(change_header=True)
    mapping.write_text(json.dumps(remote))
    reject("ZIP file differs from local XCFramework")
    mapping.write_text(json.dumps({**entries, "Unused::Binary": {"binaryTarget": {"path": "Vendor/Extra.xcframework"}}}))
    reject("unused binaryTarget mapping")
    mapping.write_text(json.dumps({**entries, "First::Binary": {"binaryTarget": {"path": "../First.xcframework"}}}))
    reject("path must stay inside the package")
    mapping.write_text(json.dumps(entries))
    headers = parent / slices["First"] / "Headers"
    module_map = headers / "module.modulemap"
    module_map_contents = module_map.read_bytes()
    try:
        module_map.unlink()
        expected = "Binary mapping requires a regular Headers/module.modulemap in the selected XCFramework slice: First::Binary"
        reject(expected)
        module_map.mkdir()
        reject(expected)
    finally:
        if module_map.is_dir():
            module_map.rmdir()
        module_map.write_bytes(module_map_contents)
    (parent / "WrongHeaders").mkdir()
    source.write_text(recipe.replace(f"/{slices['First']}/Headers", "/WrongHeaders", 1))
    reject("Binary mapping requires the archive slice's Headers directory: First::Binary")
    print("PASS: XCFramework mapping distinguishes missing module maps from mismatched include directories", flush=True)
    source.write_text(recipe + "\nadd_library(sample_child STATIC other.c)\n"
                      "target_link_libraries(sample-sdk PRIVATE sample_child)\n")
    (parent / "other.c").write_text("int other(void) { return 0; }\n")
    reject("Invalid or duplicate SwiftPM target name: sample_child")
    first_archive = parent / slices["First"] / "libFirst.a"
    unlisted = first_archive.with_name("libUnlisted.a")
    shutil.copyfile(parent / slices["Second"] / "libSecond.a", unlisted)
    source.write_text(recipe.replace("/libFirst.a", "/libUnlisted.a"))
    reject("CMake archive does not match the selected XCFramework slice")
    source.write_text(external_recipe)
    external.write_bytes(first_original.read_bytes() + b"\n")
    reject("CMake archive does not match the selected XCFramework slice")
    external.unlink()
    external.symlink_to(Path("..") / slices["First"] / "libFirst.a")
    reject("Staged mode only copies regular files and directories")
    external.unlink()
    (work / "outside.a").write_bytes(first_original.read_bytes())
    source.write_text(external_recipe.replace('"${CMAKE_CURRENT_SOURCE_DIR}/Prebuilt/libFirst.a"',
                                             f'"{work / "outside.a"}"'))
    reject("CMake archive must be a canonical static archive")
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
    print("PASS: transitive XCFramework mappings from named imports inside and outside the bundle", flush=True)


def verify_mixed_forwarding(work):
    example = Path(__file__).resolve().parents[1] / "examples/82-private-interface-mapped-binaries"
    source = work / "source"
    shutil.copytree(example / "SDK", source)
    (source / "Package.swift").unlink()
    shutil.rmtree(source / "SwiftPMHeaders")
    run("python3", str(example / "prepare.py"), str(source))
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build/cmake2spm"))
    command = [converter, str(source), "SampleSDK", "--headers", "include",
               "--forward-private-interfaces", "--package-map", str(source / "package-map.json"),
               "--macos-minimum", "13.0", "-DCMAKE_OSX_ARCHITECTURES=arm64"]
    stage = work / "staged"
    env = os.environ.copy()
    if platform.system() != "Darwin":
        # Prove the Linux inspection path does not depend on a proprietary
        # plutil or a particular Swift distribution providing it.
        blocker = work / "no-plutil"
        blocker.mkdir()
        (blocker / "plutil").write_text("#!/bin/sh\nexit 99\n")
        (blocker / "plutil").chmod(0o755)
        env["PATH"] = str(blocker) + os.pathsep + env["PATH"]
        plist = source / "Vendor" / "Second.xcframework" / "Info.plist"
        plist.write_bytes(plistlib.dumps(plistlib.loads(plist.read_bytes()), fmt=plistlib.FMT_BINARY))
    preview = run(*command, "--print-manifest", stdout=subprocess.PIPE, env=env).stdout
    run(*command, "--stage-dir", str(stage), env=env)
    assert preview == (stage / "Package.swift").read_text()
    for relative in ("Package.swift", "SwiftPMHeaders/Offset/module.modulemap"):
        assert (stage / relative).read_bytes() == (example / "SDK" / relative).read_bytes(), relative
    package = json.loads(run("swift", "package", "--package-path", str(stage), "dump-package",
                             capture_output=True).stdout)
    graph = {t["name"]: (t["type"], [d["byName"][0] for d in t["dependencies"]]) for t in package["targets"]}
    assert graph == {"SampleSDK": ("regular", ["First", "Offset", "Second"]),
                     "Offset": ("regular", []), "First": ("binary", []), "Second": ("binary", [])}, graph
    if platform.system() == "Darwin":
        run_swift_consumer(stage, work / "consumer")
    cmake = source / "CMakeLists.txt"
    recipe = cmake.read_text()
    nested_command = [*command, "-DSAMPLE_NESTED_WRAPPERS=ON"]
    nested = work / "nested"
    nested_preview = run(*nested_command, "--print-manifest", stdout=subprocess.PIPE, env=env).stdout
    run(*nested_command, "--stage-dir", str(nested), env=env)
    assert nested_preview == (nested / "Package.swift").read_text() == preview
    if platform.system() == "Darwin":
        run_swift_consumer(nested, work / "nested-consumer")
    for label, edited in (
        ("nested-duplicate", recipe.replace("Inner Second::Binary", "Inner Second::Binary Offset")),
        ("nested-usage", recipe + "\ntarget_include_directories(Inner INTERFACE include)\n"),
        ("nested-raw", recipe.replace("First::Binary Offset)", "First::Binary m Offset)")),
        ("nested-public", recipe.replace("PRIVATE Implementation", "PUBLIC Implementation")),
    ):
        cmake.write_text(edited)
        output = work / label
        rejected = subprocess.run([*nested_command, "--stage-dir", str(output)], capture_output=True, text=True, env=env)
        assert rejected.returncode and not output.exists() and "Unsupported PRIVATE INTERFACE static forwarding" in rejected.stderr, (label, rejected.stderr)
    print("PASS: nested PRIVATE INTERFACE named static XCFrameworks and source leaf match flat snapshot; unsafe trees rejected", flush=True)
    cmake.write_text(recipe)
    for label, edited in (
        ("public", recipe.replace("PRIVATE Implementation", "PUBLIC Implementation")),
        ("duplicate", recipe.replace("First::Binary Offset Second::Binary", "First::Binary Offset Second::Binary First::Binary")),
        ("direct", recipe.replace("PRIVATE Implementation", "PRIVATE Implementation First::Binary")),
        ("direct-first", recipe.replace("PRIVATE Implementation", "PRIVATE First::Binary Implementation")),
        ("unmapped", recipe.replace("First::Binary Offset Second::Binary", "First::Binary Offset m")),
        ("extra-include", recipe + "\ntarget_include_directories(Implementation INTERFACE include)\n"),
    ):
        cmake.write_text(edited)
        output = work / label
        rejected = subprocess.run([*command, "--stage-dir", str(output)], capture_output=True, text=True)
        diagnostic = "Duplicate mapped binary link" if label.startswith("direct") else "Unsupported PRIVATE INTERFACE static forwarding"
        assert rejected.returncode and not output.exists() and diagnostic in rejected.stderr, (label, rejected.stderr)
    cmake.write_text(recipe)
    if platform.system() != "Darwin":
        plist = source / "Vendor" / "Second.xcframework" / "Info.plist"
        original_plist = plist.read_bytes()
        for label, invalid in (
            ("duplicate-plist", b'<?xml version="1.0"?><plist version="1.0"><dict><key>A</key><string>x</string><key>A</key><string>y</string></dict></plist>'),
            ("unsupported-plist-value", plistlib.dumps({"Blob": b"x"})),
        ):
            plist.write_bytes(invalid)
            output = work / label
            rejected = subprocess.run([*command, "--stage-dir", str(output)], capture_output=True, text=True, env=env)
            assert rejected.returncode and not output.exists() and "python3 failed" in rejected.stderr, rejected.stderr
        plist.write_bytes(original_plist)
    for name in ("First", "Second"):
        original, = (source / "Vendor" / f"{name}.xcframework").rglob("*.a")
        staged_archive = stage / original.relative_to(source)
        assert staged_archive.read_bytes() == original.read_bytes()
    print("PASS: mixed PRIVATE INTERFACE named static XCFrameworks and source leaf match snapshots; unsafe wrappers rejected", flush=True)

    # Prove automatic reuse of the same actual archive inputs, with no JSON.
    (source / "package-map.json").unlink()
    automatic = [converter, str(source), "SampleSDK", "--headers", "include",
                 "--forward-private-interfaces", "--auto-xcframework",
                 "--macos-minimum", "13.0", "-DCMAKE_OSX_ARCHITECTURES=arm64"]
    auto_stage = work / "automatic"
    auto_preview = run(*automatic, "--print-manifest", stdout=subprocess.PIPE, env=env).stdout
    run(*automatic, "--stage-dir", str(auto_stage), env=env)
    assert auto_preview == (auto_stage / "Package.swift").read_text() == preview
    assert not (auto_stage / "package-map.json").exists()
    assert not (auto_stage / "SwiftPMBinaryArtifacts").exists()
    assert (auto_stage / "SwiftPMHeaders/Offset/module.modulemap").read_bytes() == (stage / "SwiftPMHeaders/Offset/module.modulemap").read_bytes()
    for name in ("First", "Second"):
        original, = (source / "Vendor" / f"{name}.xcframework").rglob("*.a")
        assert (auto_stage / original.relative_to(source)).read_bytes() == original.read_bytes()
    if platform.system() == "Darwin":
        run_swift_consumer(auto_stage, work / "automatic-consumer")

    nested_auto = [*automatic, "-DSAMPLE_NESTED_WRAPPERS=ON"]
    nested_auto_stage = work / "automatic-nested"
    nested_auto_preview = run(*nested_auto, "--print-manifest", stdout=subprocess.PIPE, env=env).stdout
    run(*nested_auto, "--stage-dir", str(nested_auto_stage), env=env)
    assert nested_auto_preview == (nested_auto_stage / "Package.swift").read_text() == preview
    assert not (nested_auto_stage / "package-map.json").exists()
    assert not (nested_auto_stage / "SwiftPMBinaryArtifacts").exists()
    assert (nested_auto_stage / "SwiftPMHeaders/Offset/module.modulemap").read_bytes() == (stage / "SwiftPMHeaders/Offset/module.modulemap").read_bytes()
    for name in ("First", "Second"):
        original, = (source / "Vendor" / f"{name}.xcframework").rglob("*.a")
        assert (nested_auto_stage / original.relative_to(source)).read_bytes() == original.read_bytes()
    if platform.system() == "Darwin":
        run_swift_consumer(nested_auto_stage, work / "automatic-nested-consumer")

    def reject_auto(label, diagnostic, args=automatic):
        output = work / label
        r = subprocess.run([*args, "--stage-dir", str(output)], capture_output=True, text=True, env=env)
        assert r.returncode and not output.exists() and diagnostic in r.stderr, (label, r.stderr)

    for label, edited, diagnostic in (
        ("nested-auto-duplicate", recipe.replace("Inner Second::Binary", "Inner Second::Binary First::Binary"),
         "Automatic macOS INTERFACE forwarding requires"),
        ("nested-auto-usage", recipe + "\ntarget_include_directories(Inner INTERFACE include)\n",
         "Unsupported PRIVATE INTERFACE static forwarding"),
        ("nested-auto-public", recipe.replace("PRIVATE Implementation", "PUBLIC Implementation"),
         "Unsupported PRIVATE INTERFACE static forwarding"),
    ):
        cmake.write_text(edited)
        reject_auto(label, diagnostic, nested_auto)
    cmake.write_text(recipe)
    cmake.write_text(recipe.replace("PRIVATE Implementation", "PUBLIC Implementation"))
    reject_auto("auto-public", "Unsupported PRIVATE INTERFACE static forwarding")
    cmake.write_text(recipe.replace("First::Binary Offset Second::Binary", "First::Binary Offset Second::Binary First::Binary"))
    reject_auto("auto-duplicate", "Automatic macOS INTERFACE forwarding requires")
    cmake.write_text(recipe)
    reject_auto("auto-minimum", "Mach-O deployment target exceeds",
                [arg if arg != "13.0" else "12.0" for arg in automatic])
    archive, = (source / "Vendor" / "Second.xcframework").rglob("*.a")
    saved_bytes = archive.read_bytes()
    bare = source / "libSecond.a"
    shutil.copyfile(archive, bare)
    cmake.write_text(recipe.replace(
        "endforeach()", '  if(name STREQUAL "Second")\n'
        '    set_target_properties(Second::Binary PROPERTIES IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/libSecond.a")\n'
        '  endif()\nendforeach()'))
    reject_auto("auto-bare", "Automatic macOS INTERFACE forwarding requires")
    cmake.write_text(recipe)
    stub = work / "wrong-platform.c"
    stub.write_text("int second_value(void) { return 20; }\n")
    obj = work / "wrong-platform.o"
    wrong = work / "wrong-platform.a"
    clang = ["xcrun", "--sdk", "iphoneos", "clang"] if platform.system() == "Darwin" else ["clang"]
    ar = ["xcrun", "ar"] if platform.system() == "Darwin" else ["llvm-ar"]
    run(*clang, "-target", "arm64-apple-ios16.0", "-c", str(stub), "-o", str(obj))
    run(*ar, "rcs", str(wrong), str(obj))
    archive.write_bytes(wrong.read_bytes())
    reject_auto("auto-wrong-platform", "Mach-O platform")
    archive.write_bytes(saved_bytes)
    inner_archive, = (source / "Vendor" / "First.xcframework").rglob("*.a")
    inner_saved = inner_archive.read_bytes()
    inner_archive.write_bytes(wrong.read_bytes())
    reject_auto("nested-auto-wrong-platform", "Mach-O platform", nested_auto)
    inner_archive.write_bytes(inner_saved)
    # PRIVATE-only automatic wrapper reuse can bundle separate resources too.
    (source / "preset.txt").write_text("42\n")
    resource_stage = work / "private-resources"
    run(*nested_auto, "--resource", "preset.txt", "--stage-dir", str(resource_stage), env=env)
    assert (resource_stage / "SwiftPMResources/Data/preset.txt").read_text() == "42\n"
    manifest = (resource_stage / "Package.swift").read_text()
    assert 'name: "SampleSDKResources"' in manifest
    marker = source / "Vendor/Second.xcframework/metadata.txt"
    marker.write_text("not a resource\n")
    reject_auto("private-resource-overlap", "Runtime resource overlaps an XCFramework mapping",
                [*nested_auto, "--resource", str(marker.relative_to(source))])
    marker.unlink()
    (source / "preset.txt").unlink()
    print("PASS: automatic nested macOS INTERFACE XCFramework reuse matches explicit mapping; unsafe trees rejected", flush=True)
    print("PASS: automatic mixed macOS INTERFACE XCFramework reuse matches explicit mapping; wrong archive and wrapper rejected", flush=True)


def verify_private_cxx_mapped_headers(work, *, forward=False):
    source = work / "source"
    public = source / "include"
    public.mkdir(parents=True)
    slice_path = bundle(work, source, "Vendor", 42)
    headers = source / slice_path / "Headers"
    module_map = headers / "module.modulemap"
    original_map = module_map.read_text()
    if not forward:
        module_map.unlink()
    (headers / "Vendor.hpp").write_text(
        'extern "C" {\n#include "Vendor.h"\n}\n'
        'namespace vendor { inline int value() { return vendor_value(); } }\n')
    (public / "SampleSDK.h").write_text(
        '#ifdef __cplusplus\nextern "C" {\n#endif\n'
        'int answer(void);\n#ifdef __cplusplus\n}\n#endif\n')
    (source / "sdk.cpp").write_text(
        '#include "SampleSDK.h"\n#include <Vendor.hpp>\nint answer(void) { return vendor::value(); }\n')
    cmake = source / "CMakeLists.txt"
    recipe = f"""cmake_minimum_required(VERSION 4.5)
project(PrivateBinaryHeaders LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS OFF)
add_library(Vendor::Binary STATIC IMPORTED)
set_target_properties(Vendor::Binary PROPERTIES
  IMPORTED_LOCATION "${{CMAKE_CURRENT_SOURCE_DIR}}/{slice_path}/libVendor.a"
  INTERFACE_INCLUDE_DIRECTORIES "${{CMAKE_CURRENT_SOURCE_DIR}}/{slice_path}/Headers")
add_library(sdk STATIC sdk.cpp)
target_include_directories(sdk PUBLIC include)
target_link_libraries(sdk PRIVATE Vendor::Binary)
"""
    if forward:
        recipe = recipe.replace("target_link_libraries(sdk PRIVATE Vendor::Binary)",
            "add_library(VendorWrapper INTERFACE)\n"
            "target_link_libraries(VendorWrapper INTERFACE Vendor::Binary)\n"
            "target_link_libraries(sdk PRIVATE VendorWrapper)")
    cmake.write_text(recipe)
    mapping = work / "mapping.json"
    mapping.write_text(json.dumps({
        "Vendor::Binary": {"binaryTarget": {"path": "Vendor/Vendor.xcframework"}}
    }))
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build" / "cmake2spm"))
    command = [converter, str(source), "sdk", "--module-name", "SampleSDK",
               "--headers", "include", "--package-map", str(mapping)]
    if platform.system() != "Darwin":
        command += ["-DCMAKE_OSX_ARCHITECTURES=arm64"]
    if forward:
        command += ["--forward-private-interfaces"]
    staged = work / "staged"
    run(*command, "--stage-dir", str(staged))
    assert (staged / slice_path / "Headers" / "module.modulemap").exists() == forward
    package = json.loads(run("swift", "package", "--package-path", str(staged), "dump-package",
                             capture_output=True).stdout)
    graph = {t["name"]: (t["type"], [d["byName"][0] for d in t["dependencies"]]) for t in package["targets"]}
    assert graph == {"SampleSDK": ("regular", ["Vendor"]), "Vendor": ("binary", [])}, graph
    assert str(work) not in (staged / "Package.swift").read_text()
    if platform.system() == "Darwin":
        run_swift_consumer(staged, work / "consumer")

    def reject(label, expected, args=None):
        output = work / label
        r = subprocess.run([*(command if args is None else args), "--stage-dir", str(output)],
                           capture_output=True, text=True)
        assert r.returncode and not output.exists() and expected in r.stderr, r.stderr

    if forward:
        cmake.write_text(recipe.replace("PRIVATE VendorWrapper", "PUBLIC VendorWrapper"))
        reject("public-wrapper", "Unsupported PRIVATE INTERFACE static forwarding")
        cmake.write_text(recipe.replace("INTERFACE Vendor::Binary", "INTERFACE Vendor::Binary m"))
        reject("extra-link", "Unsupported PRIVATE INTERFACE static forwarding")
        cmake.write_text(recipe.replace("PRIVATE VendorWrapper", "PRIVATE VendorWrapper Vendor::Binary"))
        reject("duplicate-direct", "Duplicate mapped binary link")
        cmake.write_text(recipe)
        reject("no-option", "not an in-tree build target", command[:-1])
        module_map.unlink()
        reject("missing-wrapper-module-map", "Headers/module.modulemap")
        module_map.write_text(original_map)
        print("PASS: one PRIVATE INTERFACE wrapper forwards a named imported static XCFramework", flush=True)
    else:
        cmake.write_text(recipe.replace("PRIVATE Vendor::Binary", "PUBLIC Vendor::Binary"))
        reject("public-no-map", "Headers/module.modulemap")
        cmake.write_text(recipe)
        module_map.mkdir()
        reject("directory-as-module-map", "Headers/module.modulemap")
        print("PASS: private C++ uses a local XCFramework without a module map; public use and invalid maps are rejected", flush=True)


def verify_raw_archive(work, pack=False):
    parent = work / "source"
    (parent / "include").mkdir(parents=True)
    (parent / "Prebuilt").mkdir()
    (parent / "metadata").mkdir()
    (parent / "metadata" / "build_info.h").write_text("#define BUILD_BONUS 0\n")
    slice_path = bundle(work, parent, "RawNumber", 42)
    archive_dir = Path("Prebuilt/Release") if pack else Path("Prebuilt")
    (parent / archive_dir).mkdir(exist_ok=True)
    archive_relative = archive_dir / "libRawNumber.a"
    archive = parent / archive_relative
    shutil.copyfile(parent / slice_path / "libRawNumber.a", archive)
    input_headers = slice_path / "Headers"
    if pack:
        shutil.copytree(parent / input_headers, parent / "archive-headers")
        shutil.rmtree(parent / "Vendor")
        input_headers = Path("archive-headers")
    lookup = "Prebuilt/${ARCHIVE_VARIANT}" if pack else "Prebuilt"
    (parent / "CMakeLists.txt").write_text(f"""cmake_minimum_required(VERSION 4.5)
project(RawFixture LANGUAGES C)
set(ARCHIVE_VARIANT "Release" CACHE STRING "Bundled static archive variant")
find_library(raw_number NAMES RawNumber PATHS "${{CMAKE_CURRENT_SOURCE_DIR}}/{lookup}" NO_DEFAULT_PATH REQUIRED)
add_custom_target(generate-child-metadata
    COMMAND "${{CMAKE_COMMAND}}" -E touch "${{CMAKE_CURRENT_SOURCE_DIR}}/utility-ran")
add_library(raw-child STATIC child.c)
add_dependencies(raw-child generate-child-metadata)
target_include_directories(raw-child PRIVATE metadata)
target_link_libraries(raw-child PRIVATE "${{raw_number}}")
target_include_directories(raw-child PRIVATE "${{CMAKE_CURRENT_SOURCE_DIR}}/{input_headers.as_posix()}")
add_library(raw-fixture STATIC fixture.c)
target_link_libraries(raw-fixture PRIVATE raw-child)
target_include_directories(raw-fixture PUBLIC include)
""")
    (parent / "child.c").write_text(
        '#include <RawNumber.h>\n#include <build_info.h>\nint child(void) { return rawnumber_value() + BUILD_BONUS; }\n')
    (parent / "fixture.c").write_text("int child(void);\nint raw_answer(void) { return child(); }\n")
    (parent / "include" / "sdk_api.h").write_text("int raw_answer(void);\n")
    mapping = work / "raw.json"
    mapping.write_text(json.dumps({f"file:{archive_relative.as_posix()}": {
        "binaryTarget": {"path": "Vendor/RawNumber.xcframework",
                         **({"archiveHeaders": "archive-headers"} if pack else {})},
    }}))
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build" / "cmake2spm"))
    command = [converter, str(parent), "raw-fixture", "--module-name", "RawFixture",
               "--headers", "include", "--package-map", str(mapping),
               "--prebuilt-header", "generate-child-metadata=metadata/build_info.h"]
    if platform.system() != "Darwin":
        command += ["-DCMAKE_OSX_ARCHITECTURES=arm64"]
    staged = work / "staged"
    if pack:
        original = archive.read_bytes()
        wrong_obj = work / "wrong.o"
        wrong_src = work / "wrong.c"
        wrong_src.write_text("int rawnumber_value(void) { return 42; }\n")
        run("clang", "-target", "arm64-apple-ios16", "-c", wrong_src, "-o", wrong_obj)
        archive.unlink()
        run("ar" if platform.system() == "Darwin" else "llvm-ar", "rcs", archive, wrong_obj)
        result = subprocess.run([*command, "--stage-dir", str(staged)], capture_output=True, text=True)
        assert result.returncode and not staged.exists()
        assert "Mach-O platform does not match the CMake macOS destination." in result.stderr, result.stderr
        archive.write_bytes(original)
        decoy = parent / "Prebuilt/Debug/libRawNumber.a"
        decoy.parent.mkdir()
        decoy_obj = work / "decoy.o"
        wrong_src.write_text("int rawnumber_value(void) { return 17; }\n")
        run("clang", "-target", "arm64-apple-macos11", "-c", wrong_src, "-o", decoy_obj)
        run("ar" if platform.system() == "Darwin" else "llvm-ar", "rcs", decoy, decoy_obj)
        assert decoy.read_bytes() != original
        result = subprocess.run([*command, "-DARCHIVE_VARIANT=Debug", "--stage-dir", str(staged)],
                                capture_output=True, text=True)
        assert result.returncode and not staged.exists()
        assert "Unsupported link relationship" in result.stderr and "Prebuilt/Debug/libRawNumber.a" in result.stderr, result.stderr
        print("PASS: same-named archive from another CMake configuration cannot match the mapping", flush=True)
        bundle_path = parent / "Vendor/RawNumber.xcframework"
        bundle_path.mkdir(parents=True)
        marker = bundle_path / "keep.txt"
        marker.write_text("keep")
        result = subprocess.run([*command, "--stage-dir", str(staged)], capture_output=True, text=True)
        assert result.returncode and not staged.exists()
        assert "will not overwrite an existing XCFramework" in result.stderr, result.stderr
        assert marker.read_text() == "keep"
        shutil.rmtree(parent / "Vendor")
        cmake_file = parent / "CMakeLists.txt"
        recipe = cmake_file.read_text()
        private_line = 'target_include_directories(raw-child PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/archive-headers")'
        assert private_line in recipe
        for replacement, diagnostic in [
            (private_line.replace("PRIVATE", "PUBLIC"), "private CMake include directories only"),
            ("", "must match a direct private CMake include directory"),
        ]:
            cmake_file.write_text(recipe.replace(private_line, replacement))
            result = subprocess.run([*command, "--stage-dir", str(staged)], capture_output=True, text=True)
            assert result.returncode and not staged.exists()
            assert diagnostic in result.stderr, result.stderr
        cmake_file.write_text(recipe)
        print("PASS: rejected public or unproven archive headers before attempting Xcode packaging", flush=True)
    if pack and platform.system() != "Darwin":
        result = subprocess.run([*command, "--stage-dir", str(staged)], capture_output=True, text=True)
        assert result.returncode and not staged.exists()
        assert "requires macOS with Xcode" in result.stderr, result.stderr
        print("PASS: integrated archive mapping requires Xcode and cleans up staged output on Linux", flush=True)
        return
    run(*command, "--stage-dir", str(staged))
    manifest = (staged / "Package.swift").read_text()
    assert 'dependencies: ["raw_child"]' in manifest and 'dependencies: ["RawNumber"]' in manifest
    assert '.binaryTarget(name: "RawNumber", path: "Vendor/RawNumber.xcframework")' in manifest
    assert "Prebuilt" not in manifest
    assert not (staged / "utility-ran").exists() and not (parent / "utility-ran").exists()
    shutil.rmtree(staged / "Prebuilt")
    if pack:
        preview = run(*command, "--print-manifest", capture_output=True)
        assert preview.stdout == manifest, "Preview stdout must contain only the staged manifest."
        assert not (parent / "Vendor").exists(), "Preview must not write to the source tree."
        packed = staged / "Vendor/RawNumber.xcframework"
        info = plistlib.loads((packed / "Info.plist").read_bytes())["AvailableLibraries"]
        assert len(info) == 1 and info[0]["SupportedPlatform"] == "macos", info
        actual = packed / info[0]["LibraryIdentifier"] / info[0]["LibraryPath"]
        assert actual.read_bytes() == archive.read_bytes()
        shutil.rmtree(staged / input_headers)
        assert not (parent / "Vendor").exists() and "archive-headers" not in manifest
    (staged / "CMakeLists.txt").unlink()
    if platform.system() == "Darwin":
        consumer = work / "consumer"
        sources = consumer / "Sources" / "Smoke"
        sources.mkdir(parents=True)
        (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "RawFixture", package: "staged")])])
""")
        (sources / "main.swift").write_text("import RawFixture\nprecondition(raw_answer() == 42)\n")
        blocker = work / "blocker"
        blocker.mkdir()
        (blocker / "cmake").write_text("#!/bin/sh\nexit 99\n")
        (blocker / "cmake").chmod(0o755)
        env = dict(os.environ, PATH=str(blocker) + os.pathsep + os.environ["PATH"])
        for config in ("debug", "release"):
            run("swift", "run", "--package-path", str(consumer), "-c", config, "Smoke", timeout=120, env=env)
    if pack:
        print("PASS: direct .a packed during conversion and used by an independent SwiftPM consumer", flush=True)
        return
    changed = bytearray(archive.read_bytes())
    changed[-1] ^= 1
    archive.write_bytes(changed)
    rejected = work / "rejected"
    result = subprocess.run([*command, "--stage-dir", str(rejected)], capture_output=True, text=True)
    assert result.returncode and not rejected.exists()
    assert "The raw archive differs from the selected XCFramework slice." in result.stderr, result.stderr
    print("PASS: mapped a bare find_library archive with a prebuilt header, and rejected different bytes", flush=True)


def verify_pinned_remote(work):
    """Ensure SwiftPM really downloads and links the same exact archive on macOS."""
    fixture = Path(__file__).resolve().parent / "fixtures" / "xcframework"
    verification_zip = fixture / "remote-number.zip"
    checksum = "1fd5dc5eb3cf077769f53435e12b4ee3faa2cabd6861c52ce2b238c98c7e3f4e"
    assert hashlib.sha256(verification_zip.read_bytes()).hexdigest() == checksum
    url = "https://raw.githubusercontent.com/NakaokaRei/cmake2spm/3c9e933bfbcdd073c5d89a62af138b7580360e3d/tests/fixtures/xcframework/remote-number.zip"
    parent = work / "source"
    (parent / "include").mkdir(parents=True)
    with ZipFile(verification_zip) as fixture_zip:
        fixture_zip.extractall(parent / "Vendor")
    (parent / "CMakeLists.txt").write_text("""cmake_minimum_required(VERSION 4.5)
project(RemoteFixture LANGUAGES C)
if(NOT CMAKE_OSX_ARCHITECTURES)
  set(CMAKE_OSX_ARCHITECTURES "${CMAKE_HOST_SYSTEM_PROCESSOR}")
endif()
set(slice_dir "${CMAKE_CURRENT_SOURCE_DIR}/Vendor/RemoteNumber.xcframework/macos-${CMAKE_OSX_ARCHITECTURES}")
add_library(Remote::Number STATIC IMPORTED)
set_target_properties(Remote::Number PROPERTIES IMPORTED_LOCATION "${slice_dir}/libRemoteNumber.a"
    INTERFACE_INCLUDE_DIRECTORIES "${slice_dir}/Headers")
add_library(RemoteFixture STATIC fixture.c)
target_link_libraries(RemoteFixture PRIVATE Remote::Number)
target_include_directories(RemoteFixture PUBLIC include)
""")
    (parent / "fixture.c").write_text(
        '#include <RemoteNumber.h>\nint remote_answer(void) { return remotenumber_value(); }\n')
    (parent / "include" / "RemoteFixture.h").write_text("int remote_answer(void);\n")
    mapping = work / "remote.json"
    mapping.write_text(json.dumps({"Remote::Number": {"binaryTarget": {
        "path": "Vendor/RemoteNumber.xcframework", "url": url, "checksum": checksum,
        "verificationZip": str(verification_zip),
    }}}))
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build" / "cmake2spm"))
    staged = work / "staged"
    run(converter, str(parent), "RemoteFixture", "--headers", "include", "--package-map",
        str(mapping), "--stage-dir", str(staged), f"-DCMAKE_OSX_ARCHITECTURES={platform.machine()}")
    shutil.rmtree(staged / "Vendor")
    (staged / "CMakeLists.txt").unlink()
    consumer = work / "consumer"
    sources = consumer / "Sources" / "Smoke"
    sources.mkdir(parents=True)
    (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "RemoteFixture", package: "staged")])])
""")
    (sources / "main.swift").write_text("import RemoteFixture\nprecondition(remote_answer() == 42)\n")
    for configuration in ("debug", "release"):
        run("swift", "run", "--package-path", str(consumer), "-c", configuration, "Smoke", timeout=180)
    print("PASS: downloaded and linked the checksum-pinned remote XCFramework", flush=True)


def verify_fetched_source_and_binary(root):
    src = root / "source"
    inc = src / "include"
    inc.mkdir(parents=True)
    slice_path = bundle(root, src, "Number", 42)
    vendor = src / "Prebuilt"
    vendor.mkdir()
    shutil.copyfile(src / slice_path / "libNumber.a", vendor / "libNumber.a")
    (inc / "sdk_api.h").write_text("int answer(void);\n")
    (src / "core.c").write_text(
        '#include <Number.h>\n#include <cJSON.h>\n'
        'int core_answer(void) { return number_value() + (cJSON_Version()[0] == \'1\' ? 0 : 1); }\n')
    (src / "sdk.c").write_text("int core_answer(void);\nint answer(void) { return core_answer(); }\n")
    (src/"CMakeLists.txt").write_text(f"""cmake_minimum_required(VERSION 4.5)
project(SDK LANGUAGES C)
include(FetchContent)
FetchContent_Declare(pinned
  GIT_REPOSITORY https://github.com/DaveGamble/cJSON.git
  GIT_TAG c859b25da02955fef659d658b8f324b5cde87be3
  GIT_SUBMODULES "")
FetchContent_MakeAvailable(pinned)
find_library(number NAMES Number PATHS "${{CMAKE_CURRENT_SOURCE_DIR}}/Prebuilt" NO_DEFAULT_PATH REQUIRED)
add_library(sdk-core STATIC core.c)
target_include_directories(sdk-core PRIVATE "${{CMAKE_CURRENT_SOURCE_DIR}}/{slice_path}/Headers" "${{pinned_SOURCE_DIR}}")
target_link_libraries(sdk-core PRIVATE cjson "${{number}}")
add_library(SDK STATIC sdk.c)
target_include_directories(SDK PUBLIC include)
target_link_libraries(SDK PRIVATE sdk-core)
""")
    mapping = root / "map.json"
    mapping.write_text(json.dumps({
        "file:Prebuilt/libNumber.a": {"binaryTarget": {"path": "Vendor/Number.xcframework"}},
    }))
    dest = root / "staged"
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build" / "cmake2spm"))
    cmd = [converter, str(src), "SDK", "--headers", "include",
           "--package-map", str(mapping), "--auto-fetchcontent",
           "--stage-dir", str(dest), "-DBUILD_SHARED_LIBS=OFF", "-DENABLE_CJSON_TEST=OFF",
           "-DENABLE_CUSTOM_COMPILER_FLAGS=OFF", "-DCMAKE_POLICY_VERSION_MINIMUM=3.5",
           "-DCMAKE_BUILD_TYPE=SwiftPM", "--omit-flag=-fvisibility=hidden"]
    if platform.system() != "Darwin":
        cmd += ["-DCMAKE_OSX_ARCHITECTURES=arm64"]

    invalid_map = root / "package-only.json"
    invalid_map.write_text(json.dumps({"Example::Library": {
        "url": "https://github.com/example/library.git", "version": "1.0.0", "product": "Library",
    }}))
    denied = subprocess.run([str(invalid_map) if arg == str(mapping) else arg for arg in cmd],
                            capture_output=True, text=True, timeout=30)
    assert denied.returncode and not dest.exists()
    assert "FetchContent staging only supports binaryTarget package mappings." in denied.stderr, denied.stderr

    subprocess.run(cmd, check=True, timeout=150)
    manifest = (dest / "Package.swift").read_text()
    package = json.loads(subprocess.check_output(
        ["swift", "package", "--package-path", str(dest), "dump-package"], text=True, timeout=60))
    assert {target["name"] for target in package["targets"]} == {"Number", "SDK", "sdk_core", "cjson"}
    target = next(target for target in package["targets"] if target["name"] == "SDK")
    assert {next(iter(dep.values()))[0] for dep in target["dependencies"]} == {"sdk_core"}
    core = next(target for target in package["targets"] if target["name"] == "sdk_core")
    assert {next(iter(dep.values()))[0] for dep in core["dependencies"]} == {"Number", "cjson"}
    assert '.headerSearchPath("SwiftPMFetchContent/pinned")' in manifest
    assert "Prebuilt" not in manifest
    acquired = dest / "SwiftPMFetchContent" / "pinned"
    assert not (acquired / ".git").exists()
    # Keep this distinct from Vendor/ on case-insensitive macOS volumes.
    shutil.copytree(acquired, src / "manual-deps" / "pinned")
    manual = root / "manual"
    manual_cmd = [str(manual) if arg == str(dest) else arg for arg in cmd]
    mode = manual_cmd.index("--auto-fetchcontent")
    manual_cmd[mode:mode + 1] = ["--fetchcontent-source", "pinned=manual-deps/pinned"]
    subprocess.run(manual_cmd, check=True, timeout=60)
    manual_manifest = (manual / "Package.swift").read_text()
    assert manual_manifest.replace("manual-deps/pinned", "SwiftPMFetchContent/pinned") == manifest
    shutil.rmtree(dest / "Prebuilt")
    (dest / "CMakeLists.txt").unlink()
    (dest / "SwiftPMFetchContent/pinned/CMakeLists.txt").unlink()
    if platform.system() == "Darwin":
        consumer = root / "consumer"
        sources = consumer / "Sources" / "Smoke"
        sources.mkdir(parents=True)
        (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "SDK", package: "staged")])])
""")
        (sources / "main.swift").write_text("import SDK\nprecondition(answer() == 42)\n")
        cmake_block = root / "no-cmake"
        cmake_block.mkdir()
        (cmake_block / "cmake").write_text("#!/bin/sh\nexit 99\n")
        (cmake_block / "cmake").chmod(0o755)
        env = os.environ.copy()
        env["PATH"] = str(cmake_block) + os.pathsep + env["PATH"]
        for config in ("debug", "release"):
            run("swift", "run", "--package-path", str(consumer), "-c", config, "Smoke", env=env, timeout=120)
    print("PASS: in-tree SDK module retains binary and fetched Git links", flush=True)


def verify_fetched_binary_payload(root, *, git_payload=False):
    """Keep CMake's archive acquisition separate from SwiftPM's binary target."""
    fixture = Path(__file__).resolve().parent / "fixtures" / "xcframework" / "remote-number.zip"
    checksum = "1fd5dc5eb3cf077769f53435e12b4ee3faa2cabd6861c52ce2b238c98c7e3f4e"
    url = "https://raw.githubusercontent.com/NakaokaRei/cmake2spm/3c9e933bfbcdd073c5d89a62af138b7580360e3d/tests/fixtures/xcframework/remote-number.zip"
    assert hashlib.sha256(fixture.read_bytes()).hexdigest() == checksum
    arch = platform.machine() if platform.system() == "Darwin" else "arm64"
    slice_path = f"macos-{arch}"
    archive = f"{slice_path}/libRemoteNumber.a"
    src = root / "source"
    (src / "include").mkdir(parents=True)
    with ZipFile(fixture) as payload:
        payload.extractall(src / "Vendor")
    bundle = "Vendor/RemoteNumber.xcframework"
    original = (src / bundle / archive).read_bytes()
    (src / "include" / "asset_api.h").write_text("int asset_answer(void);\n")
    (src / "asset.c").write_text(
        '#include <RemoteNumber.h>\nint asset_answer(void) { return remotenumber_value(); }\n')
    recipe = src / "CMakeLists.txt"
    pinned = "f8806a4f612cf0a36042815dc64fe10920faa0c5"
    declaration = (
        f'GIT_REPOSITORY https://github.com/NakaokaRei/cmake2spm.git GIT_TAG {pinned} GIT_SUBMODULES ""'
        if git_payload else f'URL "{url}" URL_HASH SHA256={checksum}'
    )
    cmake = f"""cmake_minimum_required(VERSION 4.5)
project(AssetFixture LANGUAGES C)
include(FetchContent)
FetchContent_Declare(asset {declaration})
FetchContent_MakeAvailable(asset)
FetchContent_MakeAvailable(asset)
find_library(asset_library NAMES RemoteNumber PATHS "${{asset_SOURCE_DIR}}/{slice_path}" NO_DEFAULT_PATH REQUIRED)
add_library(AssetFixture STATIC asset.c)
target_include_directories(AssetFixture PUBLIC include PRIVATE "${{CMAKE_CURRENT_SOURCE_DIR}}/{bundle}/{slice_path}/Headers")
target_link_libraries(AssetFixture PRIVATE "${{asset_library}}")
"""
    recipe.write_text(cmake)
    mapping = root / "map.json"
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build" / "cmake2spm"))
    args = [converter, str(src), "AssetFixture", "--headers", "include",
            f"-DCMAKE_OSX_ARCHITECTURES={arch}", "-DCMAKE_BUILD_TYPE=SwiftPM"]
    auto = ["--auto-fetchcontent"]
    mapped = ["--package-map", str(mapping)]
    automatic_path = "SwiftPMFetchContent/asset"
    manual_path = "manual-assets/asset"
    manual = ["--fetchcontent-source", f"asset={manual_path}"]

    def write_map(path):
        mapping.write_text(json.dumps({f"file:{path}/{archive}": {"binaryTarget": {"path": bundle}}}))

    def reject(name, expected, options):
        dest = root / name
        result = subprocess.run([*args, *options, "--stage-dir", str(dest)],
                                text=True, capture_output=True, timeout=120)
        assert result.returncode and not dest.exists(), result.stderr
        assert expected in result.stderr, result.stderr

    write_map(automatic_path)
    staged = root / "staged"
    run(*args, *auto, *mapped, "--stage-dir", str(staged), timeout=120)
    assert (staged / automatic_path / archive).read_bytes() == original
    assert not (staged / automatic_path / "CMakeLists.txt").exists()
    assert not (staged / automatic_path / ".git").exists()
    manifest = (staged / "Package.swift").read_text()
    assert 'dependencies: ["RemoteNumber"]' in manifest and "SwiftPMFetchContent" not in manifest
    package = json.loads(run("swift", "package", "--package-path", str(staged), "dump-package",
                             stdout=subprocess.PIPE, timeout=60).stdout)
    assert {target["name"]: target["type"] for target in package["targets"]} == {
        "AssetFixture": "regular", "RemoteNumber": "binary"}

    shutil.copytree(staged / automatic_path, src / manual_path)
    write_map(manual_path)
    manual_staged = root / "manual"
    run(*args, *manual, *mapped, "--stage-dir", str(manual_staged), timeout=120)
    assert (manual_staged / "Package.swift").read_text() == manifest

    # A manual source root may now use a nested CMake SOURCE_SUBDIR. A
    # payload without a mapping must still be rejected at its raw link input.
    reject("no-map", "Unsupported link relationship", manual)
    reject("no-auto-map", "explicitly mapped binary payload", auto)
    if git_payload:
        write_map(automatic_path)
        recipe.write_text(cmake.replace(pinned, "master"))
        reject("unfixed-ref", "requires one HTTPS Git URL and a full commit SHA", [*auto, *mapped])
        recipe.write_text(cmake)
        write_map(manual_path)
    recipe.write_text(cmake.replace('"${asset_library}"', "m").replace(
        f' PRIVATE "${{CMAKE_CURRENT_SOURCE_DIR}}/{bundle}/{slice_path}/Headers"', ""))
    reject("unused-map", "unused binaryTarget mapping", [*manual, *mapped])
    recipe.write_text(cmake)
    (src / manual_path / archive).write_bytes(original + b"\n")
    reject("different-archive", "raw archive differs", [*manual, *mapped])

    if platform.system() == "Darwin":
        # Neither CMake nor the acquired payload is needed by the SwiftPM consumer.
        shutil.rmtree(staged / automatic_path)
        (staged / "CMakeLists.txt").unlink()
        consumer = root / "consumer"
        app = consumer / "Sources" / "Smoke"
        app.mkdir(parents=True)
        (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "AssetFixture", package: "staged")])])
""")
        (app / "main.swift").write_text("import AssetFixture\nprecondition(asset_answer() == 42)\n")
        blocker = root / "no-cmake"
        blocker.mkdir()
        (blocker / "cmake").write_text("#!/bin/sh\nexit 99\n")
        (blocker / "cmake").chmod(0o755)
        env = os.environ.copy()
        env["PATH"] = str(blocker) + os.pathsep + env["PATH"]
        for config in ("debug", "release"):
            run("swift", "run", "--package-path", str(consumer), "-c", config, "Smoke", env=env, timeout=120)
    kind = "Git " if git_payload else ""
    print(f"PASS: pinned {kind}binary payload with verified archive mapping and failure controls", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mixed-only", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="cmake2spm-mixed-forwarding-") as scratch:
        verify_mixed_forwarding(Path(scratch).resolve())
    if args.mixed_only:
        raise SystemExit(0)
    with tempfile.TemporaryDirectory(prefix="cmake2spm-binary-") as scratch:
        verify(Path(scratch).resolve())
    with tempfile.TemporaryDirectory(prefix="cmake2spm-private-cxx-binary-") as scratch:
        verify_private_cxx_mapped_headers(Path(scratch).resolve())
    with tempfile.TemporaryDirectory(prefix="cmake2spm-forwarded-cxx-binary-") as scratch:
        verify_private_cxx_mapped_headers(Path(scratch).resolve(), forward=True)
    with tempfile.TemporaryDirectory(prefix="cmake2spm-raw-binary-") as scratch:
        verify_raw_archive(Path(scratch).resolve())
    with tempfile.TemporaryDirectory(prefix="cmake2spm-pack-mapping-") as scratch:
        verify_raw_archive(Path(scratch).resolve(), pack=True)
    if platform.system() == "Darwin":
        with tempfile.TemporaryDirectory(prefix="cmake2spm-remote-binary-") as scratch:
            verify_pinned_remote(Path(scratch).resolve())
    with tempfile.TemporaryDirectory(prefix="cmake2spm-fetch-binary-") as scratch:
        verify_fetched_source_and_binary(Path(scratch).resolve())
    with tempfile.TemporaryDirectory(prefix="cmake2spm-binary-payload-") as scratch:
        verify_fetched_binary_payload(Path(scratch).resolve())
    with tempfile.TemporaryDirectory(prefix="cmake2spm-git-binary-payload-") as scratch:
        verify_fetched_binary_payload(Path(scratch).resolve(), git_payload=True)
