"""Check evaluated IMPORTED archive and FILE_SET conversion without a mapping file."""
from pathlib import Path
from zipfile import ZipFile
import hashlib
import os
import platform
import plistlib
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT / "build" / "cmake2spm"


def run(*args, **kwargs):
    return subprocess.run(args, check=True, text=True, **kwargs)


def write_archive(destination, obj):
    # Linux only checks archive members, not linkage. GNU ar can store Mach-O
    # objects unmodified when asked not to generate an ELF symbol index.
    mode = "rcs" if platform.system() == "Darwin" else "rcS"
    run("ar", mode, str(destination), str(obj))


def verify(work):
    source = work / "source"
    headers = source / "archive-headers"
    public = source / "include"
    headers.mkdir(parents=True)
    public.mkdir()
    (headers / "Public.h").write_text("int archive_answer(void);\n")
    (headers / "Private.h").write_text("#error private archive header must not be exported\n")
    modulemap = headers / "module.modulemap"
    original_map = 'module ArchiveSDK { header "Public.h" export * }\n'
    modulemap.write_text(original_map)
    (public / "Wrapper.h").write_text("int wrapper_value(void);\n")
    (source / "wrapper.c").write_text(
        '#include <Public.h>\nint wrapper_value(void) { return archive_answer(); }\n')
    for config, value in (("Debug", 41), ("Release", 42)):
        out = source / "prebuilt" / config
        out.mkdir(parents=True)
        c_file = work / "archive.c"
        c_file.write_text(f"int archive_answer(void) {{ return {value}; }}\n")
        obj = work / "archive.o"
        run("clang", "-target", "arm64-apple-macos11", "-c", str(c_file), "-o", str(obj))
        write_archive(out / "libArchive.a", obj)
    (source / "CMakeLists.txt").write_text(r'''
cmake_minimum_required(VERSION 4.5)
project(InferredArchive LANGUAGES C)
add_library(Dependency::Archive STATIC IMPORTED)
set_property(TARGET Dependency::Archive PROPERTY SYSTEM FALSE)
set_target_properties(Dependency::Archive PROPERTIES
    IMPORTED_CONFIGURATIONS "DEBUG;RELEASE"
    IMPORTED_LOCATION_DEBUG "${CMAKE_CURRENT_SOURCE_DIR}/prebuilt/Debug/libArchive.a"
    IMPORTED_LOCATION_RELEASE "${CMAKE_CURRENT_SOURCE_DIR}/prebuilt/Release/libArchive.a"
    MAP_IMPORTED_CONFIG_RELWITHDEBINFO Release)
target_sources(Dependency::Archive INTERFACE FILE_SET HEADERS
    BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/archive-headers"
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/archive-headers/Public.h")
add_library(Wrapper STATIC wrapper.c)
target_include_directories(Wrapper PUBLIC include)
if (EXPOSE_ARCHIVE)
    target_link_libraries(Wrapper PUBLIC Dependency::Archive)
else()
    target_link_libraries(Wrapper PRIVATE Dependency::Archive)
endif()
''')
    args = [BIN, source, "Wrapper", "--headers", "include", "--auto-xcframework",
            "-DCMAKE_OSX_ARCHITECTURES=arm64", "-DCMAKE_BUILD_TYPE=RelWithDebInfo",
            "-DCMAKE_C_FLAGS_RELWITHDEBINFO="]
    stage = work / "stage"

    def rejected(message, *options):
        result = subprocess.run([*args, "--stage-dir", stage, *options],
                                capture_output=True, text=True)
        assert result.returncode and message in result.stderr, result.stdout + result.stderr
        assert not stage.exists() and not (source / "SwiftPMBinaryArtifacts").exists()

    rejected("public header dependency needs explicit mapping", "-DEXPOSE_ARCHIVE=ON")
    modulemap.write_text('module ArchiveSDK { header "Public.h" header "Private.h" export * }\n')
    rejected("modulemap lists different headers from the CMake file set")
    modulemap.write_text(original_map)
    existing = source / "SwiftPMBinaryArtifacts"
    existing.mkdir()
    sentinel = existing / "keep"
    sentinel.write_text("original")
    result = subprocess.run([*args, "--stage-dir", stage], capture_output=True, text=True)
    assert result.returncode and "will not overwrite SwiftPMBinaryArtifacts" in result.stderr, result.stderr
    assert sentinel.read_text() == "original" and not stage.exists()
    shutil.rmtree(existing)
    debug_archive = source / "prebuilt/Debug/libArchive.a"
    original_debug = debug_archive.read_bytes()
    obj = work / "wrong-sdk.o"
    run("clang", "-target", "arm64-apple-ios16", "-c", str(work / "archive.c"), "-o", str(obj))
    debug_archive.unlink()
    write_archive(debug_archive, obj)
    rejected("Mach-O platform does not match the CMake macOS destination.", "-DCMAKE_BUILD_TYPE=Debug",
             "-DCMAKE_C_FLAGS_DEBUG=")
    debug_archive.write_bytes(original_debug)
    if platform.system() != "Darwin":
        rejected("XCFramework creation requires macOS with Xcode.")
        print("PASS: inferred CMake archive validation before Xcode on Linux", flush=True)
        return

    run(*args, "--stage-dir", stage)
    preview = run(*args, "--print-manifest", capture_output=True)
    manifest = (stage / "Package.swift").read_text()
    assert preview.stdout == manifest
    binding = "SwiftPMBinaryArtifacts/ArchiveSDK.xcframework"
    assert f'.binaryTarget(name: "ArchiveSDK", path: "{binding}")' in manifest
    assert '"archive-headers"' not in manifest
    assert not (source / "SwiftPMBinaryArtifacts").exists()
    bundle = stage / binding
    slices = plistlib.loads((bundle / "Info.plist").read_bytes())["AvailableLibraries"]
    assert len(slices) == 1 and slices[0]["SupportedPlatform"] == "macos", slices
    info = slices[0]
    variant = bundle / info["LibraryIdentifier"]
    assert (variant / info["LibraryPath"]).read_bytes() == (source / "prebuilt/Release/libArchive.a").read_bytes()
    assert sorted(f.name for f in (variant / info["HeadersPath"]).iterdir()) == ["Public.h", "module.modulemap"]
    shutil.rmtree(stage / "prebuilt")
    shutil.rmtree(stage / "archive-headers")
    (stage / "CMakeLists.txt").unlink()

    consumer = work / "consumer"
    src = consumer / "Sources" / "Smoke"
    src.mkdir(parents=True)
    (consumer / "Package.swift").write_text('''// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../stage")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "Wrapper", package: "stage")])])
''')
    (src / "main.swift").write_text("import Wrapper\nprecondition(wrapper_value() == 42)\n")
    blocked = work / "blocked"
    blocked.mkdir()
    shim = blocked / "cmake"
    shim.write_text("#!/bin/sh\necho 'unexpected call to CMake' >&2\nexit 97\n")
    shim.chmod(0o755)
    env = {**os.environ, "PATH": str(blocked) + os.pathsep + os.environ["PATH"]}
    for config in ("debug", "release"):
        run("swift", "run", "--package-path", str(consumer), "-c", config, "Smoke", env=env)
    print("PASS: inferred XCFramework builds without a mapping file in Debug and Release", flush=True)


def link_ios_consumer(work, sdk, triple, consumer_env, package_path="../generated",
                      module="Wrapper", assertion="wrapper_value() == 42"):
    consumer = work / "consumer"
    src = consumer / "Sources" / "Smoke"
    src.mkdir(parents=True)
    (consumer / "Package.swift").write_text('''// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", platforms: [.iOS("16.0")],
    dependencies: [.package(path: "PACKAGE_PATH")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "Wrapper", package: "generated")])])
'''.replace("PACKAGE_PATH", package_path).replace("Wrapper", module))
    (src / "main.swift").write_text(f"import {module}\nprecondition({assertion})\n")
    sdk_root = run("xcrun", "--sdk", sdk, "--show-sdk-path", capture_output=True).stdout.strip()
    for mode in ("debug", "release"):
        sw = ["swift", "build", "--package-path", consumer, "-c", mode, "--sdk", sdk_root,
              "--triple", triple]
        run(*sw, env=consumer_env)
        output = Path(run(*sw, "--show-bin-path", env=consumer_env, capture_output=True).stdout.strip()) / "Smoke"
        assert output.is_file() and output.read_bytes()[:4] == b"\xcf\xfa\xed\xfe", output


def verify_ios(work):
    work.mkdir()
    fixture = work / "fixture"
    (fixture / "include").mkdir(parents=True)
    (fixture / "archive-headers").mkdir()
    (fixture / "include" / "Wrapper.h").write_text("int wrapper_value(void);\n")
    (fixture / "archive-headers" / "Public.h").write_text("int archive_answer(void);\n")
    (fixture / "archive-headers" / "module.modulemap").write_text(
        'module ArchiveSDK { header "Public.h" export * }\n')
    (fixture / "wrapper.c").write_text(
        "#include <Public.h>\nint wrapper_value(void) { return archive_answer(); }\n")
    (fixture / "CMakeLists.txt").write_text(r"""
cmake_minimum_required(VERSION 4.5)
project(InferredIos LANGUAGES C)
add_library(Dependency::Archive STATIC IMPORTED)
set_target_properties(Dependency::Archive PROPERTIES
    IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/libArchive.a" SYSTEM FALSE)
target_sources(Dependency::Archive INTERFACE FILE_SET HEADERS
    BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/archive-headers"
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/archive-headers/Public.h")
add_library(Wrapper STATIC wrapper.c)
target_include_directories(Wrapper PUBLIC include)
target_link_libraries(Wrapper PRIVATE Dependency::Archive)
""")
    archive_sources = work / "archive.c"
    archive_sources.write_text("int archive_answer(void) { return 42; }\n")
    archives = {}
    destinations = (("iphoneos", "arm64-apple-ios16.0", "ios-arm64"),
                    ("iphonesimulator", "arm64-apple-ios16.0-simulator", "ios-arm64-simulator"))
    for sdk, triple, _ in destinations:
        slot = work / sdk
        slot.mkdir()
        obj = slot / "archive.o"
        run("xcrun", "--sdk", sdk, "clang", "-target", triple, "-c", archive_sources, "-o", obj)
        archives[sdk] = slot / "libArchive.a"
        write_archive(archives[sdk], obj)
    shim = work / "blocked" / "cmake"
    shim.parent.mkdir()
    shim.write_text("#!/bin/sh\necho 'unexpected CMake at consumption time' >&2\nexit 97\n")
    shim.chmod(0o755)
    consumer_env = {**os.environ, "PATH": str(shim.parent) + os.pathsep + os.environ["PATH"]}
    configure_env = {**os.environ, "CMAKE_GENERATOR": "Ninja"}
    for sdk, triple, identifier in destinations:
        slot = work / sdk
        stage = slot / "generated"
        other = next(name for name in archives if name != sdk)
        lib = fixture / "libArchive.a"
        cmd = [BIN, fixture, "Wrapper", "--headers", "include", "--auto-xcframework",
               "-DCMAKE_SYSTEM_NAME=iOS", f"-DCMAKE_OSX_SYSROOT={sdk}",
               "-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0", "-DCMAKE_OSX_ARCHITECTURES=arm64",
               "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_FLAGS_RELEASE="]

        def reject(fragment, *overrides):
            rejected = subprocess.run([*cmd, *overrides, "--stage-dir", stage],
                                      env=configure_env, capture_output=True, text=True)
            assert rejected.returncode and fragment in rejected.stderr, rejected.stdout + rejected.stderr
            assert not stage.exists() and not (fixture / "SwiftPMBinaryArtifacts").exists()

        shutil.copyfile(archives[other], lib)
        reject("Mach-O platform does not match")
        shutil.copyfile(archives[sdk], lib)
        reject("Mach-O deployment target exceeds", "-DCMAKE_OSX_DEPLOYMENT_TARGET=15.9")
        run(*cmd, "--stage-dir", stage, env=configure_env)
        manifest = (stage / "Package.swift").read_text()
        relative = "SwiftPMBinaryArtifacts/ArchiveSDK.xcframework"
        assert 'platforms: [.iOS("16.0")]' in manifest
        assert f'.binaryTarget(name: "ArchiveSDK", path: "{relative}")' in manifest
        bundle = stage / relative
        info, = plistlib.loads((bundle / "Info.plist").read_bytes())["AvailableLibraries"]
        assert info["LibraryIdentifier"] == identifier, info
        assert (bundle / identifier / info["LibraryPath"]).read_bytes() == lib.read_bytes()
        (stage / "CMakeLists.txt").unlink()
        (stage / "libArchive.a").unlink()
        shutil.rmtree(stage / "archive-headers")

        link_ios_consumer(slot, sdk, triple, consumer_env)
        print(f"PASS: inferred {sdk} XCFramework without a map; SwiftPM consumer linked in Debug and Release",
              flush=True)

    # Both thin archives reside in one source tree. CMake chooses the real
    # archive separately for each SDK; the converter must not guess the slice.
    (fixture / "libArchive.a").unlink()
    for sdk, archive in archives.items():
        path = fixture / "prebuilt" / sdk
        path.mkdir(parents=True)
        shutil.copyfile(archive, path / "libArchive.a")
    spec = fixture / "CMakeLists.txt"
    cmake = spec.read_text().replace(
        'set_target_properties(Dependency::Archive PROPERTIES',
        '''string(TOLOWER "${CMAKE_OSX_SYSROOT}" active_sdk)
if(active_sdk MATCHES "iphonesimulator")
    set(archive_sdk iphonesimulator)
else()
    set(archive_sdk iphoneos)
endif()
set_target_properties(Dependency::Archive PROPERTIES''').replace(
        '${CMAKE_CURRENT_SOURCE_DIR}/libArchive.a',
        '${CMAKE_CURRENT_SOURCE_DIR}/prebuilt/${archive_sdk}/libArchive.a')
    cmake += """
if(TEST_SDK_MISMATCH AND archive_sdk STREQUAL "iphoneos")
    target_compile_definitions(Wrapper PRIVATE SDK_DIFFERENCE=1)
endif()
"""
    spec.write_text(cmake)
    dual = work / "dual"
    dual.mkdir()
    stage = dual / "generated"
    args = [BIN, fixture, "Wrapper", "--headers", "include", "--auto-xcframework",
            "--ios-device-and-simulator", "--stage-dir", stage,
            "-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0", "-DCMAKE_BUILD_TYPE=Release",
            "-DCMAKE_C_FLAGS_RELEASE="]

    def reject_dual(fragment, *overrides):
        result = subprocess.run([*args, *overrides], capture_output=True, text=True, env=configure_env)
        assert result.returncode and fragment in result.stderr, result.stdout + result.stderr
        assert not list(dual.glob("cmake2spm-*")), list(dual.iterdir())

    reject_dual("sets CMAKE_OSX_SYSROOT automatically", "-DCMAKE_OSX_SYSROOT=iphoneos")
    reject_dual("differ outside the XCFramework: Package.swift", "-DTEST_SDK_MISMATCH=ON")
    assert not stage.exists()
    staged_sim = fixture / "prebuilt" / "iphonesimulator" / "libArchive.a"
    shutil.copyfile(archives["iphoneos"], staged_sim)
    reject_dual("Mach-O platform does not match")
    assert not stage.exists()
    shutil.copyfile(archives["iphonesimulator"], staged_sim)
    stage.mkdir()
    keep = stage / "keep"
    keep.write_text("existing")
    reject_dual("must be a new directory outside")
    assert keep.read_text() == "existing"
    shutil.rmtree(stage)
    run(*args, env=configure_env)
    bundle = stage / relative
    info = plistlib.loads((bundle / "Info.plist").read_bytes())["AvailableLibraries"]
    found = {entry["LibraryIdentifier"]: entry for entry in info}
    assert set(found) == {"ios-arm64", "ios-arm64-simulator"}, found
    assert not list(dual.glob("cmake2spm-*")) and not (fixture / "SwiftPMBinaryArtifacts").exists()
    shutil.rmtree(stage / "prebuilt")
    shutil.rmtree(stage / "archive-headers")
    (stage / "CMakeLists.txt").unlink()
    for sdk, triple, identifier in destinations:
        archive = bundle / identifier / found[identifier]["LibraryPath"]
        assert archive.read_bytes() == archives[sdk].read_bytes()
        # Use a distinct consumer directory for each destination.
        packet = dual / sdk
        packet.mkdir()
        link_ios_consumer(packet, sdk, triple, consumer_env, "../../generated")
    print("PASS: one inferred XCFramework with separate iOS device and Simulator slices linked in Debug and Release",
          flush=True)


def verify_multiple_macos(work):
    """The same declared-header source fixture packages two actual Mach-O archives."""
    work.mkdir()
    fixture = ROOT / "examples/27-multiple-inferred-archives"
    source = work / "source"
    shutil.copytree(fixture / "SDK", source)
    run("python3", fixture / "prepare.py", source)
    stage = work / "staged"
    args = [BIN, source, "ArchiveSDK", "--headers", "include", "--auto-xcframework",
            "-DCMAKE_OSX_ARCHITECTURES=arm64"]
    run(*args, "--stage-dir", stage)
    contents = (stage / "Package.swift").read_text()
    assert 'dependencies: ["Second", "First"]' in contents
    assert run(*args, "--print-manifest", capture_output=True).stdout == contents
    for name in ("First", "Second"):
        relative = f"SwiftPMBinaryArtifacts/{name}.xcframework"
        assert f'.binaryTarget(name: "{name}", path: "{relative}")' in contents
        bundle = stage / relative
        slices = plistlib.loads((bundle / "Info.plist").read_bytes())["AvailableLibraries"]
        assert len(slices) == 1 and slices[0]["SupportedPlatform"] == "macos"
        info = slices[0]
        variant = bundle / info["LibraryIdentifier"]
        assert (variant / info["LibraryPath"]).read_bytes() == (source / f"Vendor/{name}/lib{name}.a").read_bytes()
        assert sorted(f.name for f in (variant / info["HeadersPath"]).iterdir()) == [name + ".h", "module.modulemap"]
    shutil.rmtree(stage / "Vendor")
    (stage / "CMakeLists.txt").unlink()
    consumer = work / "Consumer"
    shutil.copytree(fixture / "Consumer", consumer)
    blocked = work / "blocked"
    blocked.mkdir()
    shim = blocked / "cmake"
    shim.write_text("#!/bin/sh\nexit 97\n")
    shim.chmod(0o755)
    env = {**os.environ, "PATH": str(blocked) + os.pathsep + os.environ["PATH"]}
    for mode in ("debug", "release"):
        for executable in ("SwiftConsumer", "CConsumer"):
            run("swift", "run", "--package-path", consumer, "-c", mode, executable, env=env)
    print("VERIFIED-MULTI-ARCHIVE-MACOS-BEGIN")
    print(contents, end="")
    print("VERIFIED-MULTI-ARCHIVE-MACOS-END", flush=True)
    print("PASS: multiple inferred macOS XCFrameworks build without mapping JSON or original archives in Debug and Release")

    # Infer a missing module map from the same proven C FILE_SET without
    # modifying the existing other map or the source checkout.
    (source / "Vendor/Second/headers/module.modulemap").unlink()
    generated = work / "generated-map"
    generated.mkdir()
    new_stage = generated / "staged"
    run(*args, "--stage-dir", new_stage)
    assert (new_stage / "Package.swift").read_text() == contents
    assert not (source / "Vendor/Second/headers/module.modulemap").exists()
    second = new_stage / "SwiftPMBinaryArtifacts/Second.xcframework"
    info, = plistlib.loads((second / "Info.plist").read_bytes())["AvailableLibraries"]
    new_map = second / info["LibraryIdentifier"] / info["HeadersPath"] / "module.modulemap"
    assert new_map.read_text() == 'module Second {\n  header "Second.h"\n  export *\n}\n'
    shutil.rmtree(new_stage / "Vendor")
    (new_stage / "CMakeLists.txt").unlink()
    new_consumer = generated / "Consumer"
    shutil.copytree(fixture / "Consumer", new_consumer)
    for mode in ("debug", "release"):
        for executable in ("SwiftConsumer", "CConsumer"):
            run("swift", "run", "--package-path", new_consumer, "-c", mode, executable, env=env)
    print("PASS: inferred macOS module map from declared C headers builds without rewriting the input")


def verify_multiple_ios(work):
    """Each CMake-selected archive independently gets a device+Simulator pair."""
    work.mkdir()
    fixture = ROOT / "examples/27-multiple-inferred-archives"
    source = work / "source"
    shutil.copytree(fixture / "SDK", source)
    destinations = (("iphoneos", "arm64-apple-ios16.0", "ios-arm64"),
                    ("iphonesimulator", "arm64-apple-ios16.0-simulator", "ios-arm64-simulator"))
    run("python3", fixture / "prepare.py", source, "--ios")
    archives = {(name, sdk): source / "Vendor" / name / sdk / f"lib{name}.a"
                for name in ("First", "Second") for sdk, _, _ in destinations}
    cmake_file = source / "CMakeLists.txt"
    cmake = cmake_file.read_text()
    # A second negative fixture deliberately changes one public header
    # across destinations, with both versions present in the same source tree.
    # The first bundle may already be successfully combined when the second
    # pair fails; no partially combined package may become visible.
    second = source / "Vendor/Second"
    for sdk, _, _ in destinations:
        root = second / f"{sdk}-headers"
        shutil.copytree(second / "headers", root)
        with (root / "Second.h").open("a") as header:
            header.write(f"// synthetic {sdk} header difference\n")
    cmake = cmake.replace('    target_sources(Dependency::${name} INTERFACE FILE_SET HEADERS', r"""
    set(header_root "${CMAKE_CURRENT_SOURCE_DIR}/Vendor/${name}/headers")
    if(TEST_HEADER_MISMATCH AND name STREQUAL "Second")
        set(header_root "${CMAKE_CURRENT_SOURCE_DIR}/Vendor/Second/${archive_sdk}-headers")
    endif()
    target_sources(Dependency::${name} INTERFACE FILE_SET HEADERS""").replace(
        'BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/Vendor/${name}/headers"',
        'BASE_DIRS "${header_root}"').replace(
        'FILES "${CMAKE_CURRENT_SOURCE_DIR}/Vendor/${name}/headers/${name}.h"',
        'FILES "${header_root}/${name}.h"')
    cmake_file.write_text(cmake)
    output = work / "generated"
    configure_env = {**os.environ, "CMAKE_GENERATOR": "Ninja"}
    args = [BIN, source, "ArchiveSDK", "--headers", "include", "--auto-xcframework",
            "--ios-device-and-simulator", "--stage-dir", output,
            "-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0", "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_FLAGS_RELEASE="]
    wrong = archives["Second", "iphonesimulator"]
    correct = wrong.read_bytes()
    shutil.copyfile(archives["Second", "iphoneos"], wrong)
    rejected = subprocess.run(args, capture_output=True, text=True, env=configure_env)
    assert rejected.returncode and "Mach-O platform does not match" in rejected.stderr, rejected.stderr
    assert not output.exists() and not list(work.glob("cmake2spm-*"))
    wrong.write_bytes(correct)
    rejected = subprocess.run([*args, "-DTEST_HEADER_MISMATCH=ON"], capture_output=True, text=True, env=configure_env)
    assert rejected.returncode and "XCFramework headers differ" in rejected.stderr, rejected.stderr
    assert not output.exists() and not list(work.glob("cmake2spm-*"))
    run(*args, env=configure_env)
    contents = (output / "Package.swift").read_text()
    assert 'platforms: [.iOS("16.0")]' in contents and 'dependencies: ["Second", "First"]' in contents
    for name in ("First", "Second"):
        relative = f"SwiftPMBinaryArtifacts/{name}.xcframework"
        assert f'.binaryTarget(name: "{name}", path: "{relative}")' in contents
        bundle = output / relative
        info = {item["LibraryIdentifier"]:item
                for item in plistlib.loads((bundle / "Info.plist").read_bytes())["AvailableLibraries"]}
        assert set(info) == {"ios-arm64", "ios-arm64-simulator"}, info
        for sdk, triple, identifier in destinations:
            variant = bundle / identifier
            assert (variant / info[identifier]["LibraryPath"]).read_bytes() == archives[name, sdk].read_bytes()
            assert sorted(f.name for f in (variant / info[identifier]["HeadersPath"]).iterdir()) == [name + ".h", "module.modulemap"]
    assert not list(work.glob("cmake2spm-*")) and not (source / "SwiftPMBinaryArtifacts").exists()
    shutil.rmtree(output / "Vendor")
    (output / "CMakeLists.txt").unlink()
    blocked = work / "blocked"
    blocked.mkdir()
    shim = blocked / "cmake"
    shim.write_text("#!/bin/sh\nexit 97\n")
    shim.chmod(0o755)
    env = {**os.environ, "PATH": str(blocked) + os.pathsep + os.environ["PATH"]}
    for sdk, triple, identifier in destinations:
        packet = work / sdk
        packet.mkdir()
        link_ios_consumer(packet, sdk, triple, env, "../../generated", "ArchiveSDK", "archive_answer() == 42")
    print("VERIFIED-MULTI-ARCHIVE-IOS-BEGIN")
    print(contents, end="")
    print("VERIFIED-MULTI-ARCHIVE-IOS-END", flush=True)
    print("PASS: two inferred iOS XCFrameworks each contain verified device and Simulator slices and link independently")


def verify_find_library_directory_macos(work, unknown=False, configured=False):
    work.mkdir()
    fixture = ROOT / "examples/28-find-library-native-archive"
    source = work / "source"
    shutil.copytree(fixture / "SDK", source)
    run("python3", fixture / "prepare.py", source)
    stage = work / "staged"
    args = [BIN, source, "FindArchiveSDK", "--headers", "include", "--auto-xcframework",
            "-DCMAKE_OSX_ARCHITECTURES=arm64"]
    if unknown:
        args.append("-DEXAMPLE_UNKNOWN_IMPORT=ON")
    if configured:
        args += ["-DEXAMPLE_CONFIGURED_IMPORT=ON", "-DCMAKE_BUILD_TYPE=Release",
                     "-DCMAKE_C_FLAGS_RELEASE=", "-DCMAKE_C_FLAGS_DEBUG="]
    run(*args, "--stage-dir", stage)
    manifest = (stage / "Package.swift").read_text()
    assert '.binaryTarget(name: "number", path: "SwiftPMBinaryArtifacts/number.xcframework")' in manifest
    assert run(*args, "--print-manifest", capture_output=True).stdout == manifest
    bundle = stage / "SwiftPMBinaryArtifacts/number.xcframework"
    info, = plistlib.loads((bundle / "Info.plist").read_bytes())["AvailableLibraries"]
    variant = bundle / info["LibraryIdentifier"]
    assert (variant / info["LibraryPath"]).read_bytes() == (source / "Vendor/lib/libnumber.a").read_bytes()
    headers = variant / info["HeadersPath"]
    assert (headers / "module.modulemap").read_text() == 'module number {\n  header "number/types.h"\n  header "number.h"\n  export *\n}\n'
    assert {p.relative_to(headers).as_posix() for p in headers.rglob("*") if p.is_file()} == {
        "number.h", "number/types.h", "module.modulemap"}
    assert not (source / "Vendor/include/module.modulemap").exists()
    shutil.rmtree(stage / "Vendor")
    (stage / "CMakeLists.txt").unlink()
    blocked = work / "blocked"
    blocked.mkdir()
    shim = blocked / "cmake"
    shim.write_text("#!/bin/sh\nexit 97\n")
    shim.chmod(0o755)
    env = {**os.environ, "PATH": str(blocked) + os.pathsep + os.environ["PATH"]}
    consumer = work / "Consumer"
    shutil.copytree(fixture / "Consumer", consumer)
    for mode in ("debug", "release"):
        for executable in ("SwiftConsumer", "CConsumer"):
            run("swift", "run", "--package-path", consumer, "-c", mode, executable, env=env)
    if configured:
        alternate = [arg for arg in args if arg != "-DCMAKE_BUILD_TYPE=Release"]
        assert run(*alternate, "-DCMAKE_BUILD_TYPE=Debug", "--print-manifest", capture_output=True).stdout == manifest
    marker = ("VERIFIED-FIND-LIBRARY-CONFIGURED-MACOS" if configured else
              "VERIFIED-FIND-LIBRARY-UNKNOWN-MACOS" if unknown else "VERIFIED-FIND-LIBRARY-MACOS")
    print(marker + "-BEGIN")
    print(manifest, end="")
    print(marker + "-END", flush=True)
    if configured:
        print("PASS: find_library configured UNKNOWN imported archive builds on macOS in Debug and Release")
    elif unknown:
        print("PASS: find_library UNKNOWN imported archive with inferred C headers builds on macOS")
    else:
        print("PASS: find_library mapped imported archive with inferred C headers builds on macOS")


def verify_independent_apple_plan_linux(work):
    """Exercise graph/platform validation using bundled genuine Mach-O archive fixtures."""
    work.mkdir()
    fixture = ROOT / "examples/29-independent-binary-products"
    source = work / "source"
    shutil.copytree(fixture / "SDK", source)
    payload = ROOT / "tests/fixtures/xcframework/remote-number.zip"
    assert hashlib.sha256(payload.read_bytes()).hexdigest() == "1fd5dc5eb3cf077769f53435e12b4ee3faa2cabd6861c52ce2b238c98c7e3f4e"
    with ZipFile(payload) as archive:
        arm = archive.read("RemoteNumber.xcframework/macos-arm64/libRemoteNumber.a")
        x86 = archive.read("RemoteNumber.xcframework/macos-x86_64/libRemoteNumber.a")
    for name in ("number", "bonus"):
        destination = source / f"Vendor/{name}/lib"
        destination.mkdir()
        (destination / f"lib{name}.a").write_bytes(arm)
    output = work / "staged"
    args = [BIN, source, "--auto-xcframework", "-DCMAKE_OSX_ARCHITECTURES=arm64",
            "--stage-dir", output]
    valid = subprocess.run(args, text=True, capture_output=True)
    assert valid.returncode and "XCFramework creation requires macOS with Xcode." in valid.stderr, valid.stderr
    assert not output.exists()
    (source / "Vendor/bonus/lib/libbonus.a").write_bytes(x86)
    invalid = subprocess.run(args, text=True, capture_output=True)
    assert invalid.returncode and "expected standard arm64 architecture" in invalid.stderr, invalid.stderr
    assert not output.exists()
    print("PASS: independent Apple products validate all inferred archives before Xcode on Linux", flush=True)
    for names in ([], ["Two", "Standalone", "One"]):
        invalid_host = subprocess.run([BIN, source, *names, "--auto-xcframework",
                                       "--ios-device-and-simulator", "--stage-dir", output],
                                      text=True, capture_output=True)
        assert invalid_host.returncode and "--ios-device-and-simulator requires Apple Silicon and Xcode." in invalid_host.stderr
        assert not output.exists()
    print("PASS: independent dual iOS product selection reaches the Apple host guard on Linux", flush=True)



def verify_independent_binary_products_apple(work, sdk):
    """Two direct private archives shared by independent products, one Apple destination."""
    work.mkdir()
    fixture = ROOT / "examples/29-independent-binary-products"
    source = work / "source"
    shutil.copytree(fixture / "SDK", source)
    run("python3", fixture / "prepare.py", source, "--sdk", sdk)
    stage = work / "staged"
    args = [BIN, source, "--auto-xcframework", "-DCMAKE_OSX_ARCHITECTURES=arm64",
            "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_FLAGS_RELEASE="]
    ios = sdk != "macosx"
    if ios:
        args += ["-DCMAKE_SYSTEM_NAME=iOS", f"-DCMAKE_OSX_SYSROOT={sdk}",
                 "-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0"]
    else:
        args += ["-DCMAKE_OSX_DEPLOYMENT_TARGET=11.0"]
    env = {**os.environ, "CMAKE_GENERATOR": "Ninja"}
    if ios:
        # A device archive must never be relabeled as simulator or vice versa.
        wrong_source = work / "wrong"
        shutil.copytree(fixture / "SDK", wrong_source)
        wrong_sdk = "iphoneos" if sdk == "iphonesimulator" else "iphonesimulator"
        run("python3", fixture / "prepare.py", wrong_source, "--sdk", wrong_sdk)
        archive = source / "Vendor/bonus/lib/libbonus.a"
        correct = archive.read_bytes()
        shutil.copyfile(wrong_source / "Vendor/bonus/lib/libbonus.a", archive)
        rejected = subprocess.run([*args, "--stage-dir", stage], text=True, capture_output=True, env=env)
        assert rejected.returncode and "Mach-O platform does not match" in rejected.stderr, rejected.stderr
        assert not stage.exists()
        archive.write_bytes(correct)
    run(*args, "--stage-dir", stage, env=env)
    manifest = (stage / "Package.swift").read_text()
    if not ios:
        assert '.macOS("11.0")' in manifest, manifest
        mismatch = work / "mismatched-deployment"
        rejected = subprocess.run([*args, "--macos-minimum", "12.0", "--stage-dir", mismatch],
                                  text=True, capture_output=True, env=env)
        assert rejected.returncode and "--macos-minimum conflicts with CMAKE_OSX_DEPLOYMENT_TARGET" in rejected.stderr, rejected.stderr
        assert not mismatch.exists()
    assert manifest.count('.binaryTarget(name: "number"') == 1
    assert manifest.count('.binaryTarget(name: "bonus"') == 1
    assert 'dependencies: ["number"]' in manifest and 'dependencies: ["number", "bonus"]' in manifest
    assert run(*args, "--print-manifest", capture_output=True, env=env).stdout == manifest
    selected = work / "selected"
    run(BIN, source, "Two", "One", "Standalone", *args[2:], "--stage-dir", selected, env=env)
    assert (selected / "Package.swift").read_text() == manifest
    for name in ("number", "bonus"):
        bundle = stage / f"SwiftPMBinaryArtifacts/{name}.xcframework"
        info, = plistlib.loads((bundle / "Info.plist").read_bytes())["AvailableLibraries"]
        assert info["SupportedPlatform"] == ("ios" if ios else "macos")
        assert info["SupportedArchitectures"] == ["arm64"]
        assert info.get("SupportedPlatformVariant") == ("simulator" if sdk == "iphonesimulator" else None)
        variant = bundle / info["LibraryIdentifier"]
        assert (variant / info["LibraryPath"]).read_bytes() == (source / f"Vendor/{name}/lib/lib{name}.a").read_bytes()
        assert (variant / info["HeadersPath"] / "module.modulemap").read_text() == (
            f'module {name} {{\n  header "{name}.h"\n  export *\n}}\n')
    shutil.rmtree(stage / "Vendor")
    (stage / "CMakeLists.txt").unlink()
    blocked = work / "blocked"
    blocked.mkdir()
    shim = blocked / "cmake"
    shim.write_text("#!/bin/sh\nexit 97\n")
    shim.chmod(0o755)
    consumer_env = {**os.environ, "PATH": str(blocked) + os.pathsep + os.environ["PATH"]}
    consumer = work / "Consumer"
    shutil.copytree(fixture / "Consumer", consumer)
    for mode in ("debug", "release"):
        for executable in ("SwiftConsumer", "CConsumer"):
            if ios:
                sdk_root = run("xcrun", "--sdk", sdk, "--show-sdk-path", capture_output=True).stdout.strip()
                triple = "arm64-apple-ios16.0" + ("-simulator" if sdk == "iphonesimulator" else "")
                command = ["swift", "build", "--package-path", consumer, "-c", mode, "--sdk", sdk_root,
                           "--triple", triple, "--product", executable]
                run(*command, env=consumer_env)
                output = Path(run(*command, "--show-bin-path", env=consumer_env, capture_output=True).stdout.strip()) / executable
                assert output.is_file() and output.read_bytes()[:4] == b"\xcf\xfa\xed\xfe", output
            else:
                run("swift", "run", "--package-path", consumer, "-c", mode, executable, env=consumer_env)
    marker = "VERIFIED-INDEPENDENT-BINARY-PRODUCTS-" + sdk.upper()
    print(marker + "-BEGIN")
    print(manifest, end="")
    print(marker + "-END", flush=True)
    print(f"PASS: independent binary products share one archive on {sdk} in Debug and Release", flush=True)


def verify_independent_binary_products_dual_ios(work):
    work.mkdir()
    fixture = ROOT / "examples/29-independent-binary-products"
    source = work / "source"
    shutil.copytree(fixture / "SDK", source)
    run("python3", fixture / "prepare.py", source, "--ios-pair")
    stage = work / "staged"
    args = [BIN, source, "--auto-xcframework", "--ios-device-and-simulator",
            "-DEXAMPLE_IOS_PAIR=ON", "-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0",
            "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_FLAGS_RELEASE="]
    env = {**os.environ, "CMAKE_GENERATOR": "Ninja"}
    # Both configured input trees have the same source bytes. Selected
    # header sets and the generated product graph must also agree.
    cmake = source / "CMakeLists.txt"
    body = cmake.read_text().replace(
        '    target_include_directories(Vendor::${name} INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/Vendor/${name}/include")',
        r"""
    set(header_dir "${CMAKE_CURRENT_SOURCE_DIR}/Vendor/${name}/include")
    if(TEST_HEADER_MISMATCH AND name STREQUAL "bonus" AND archive_subdir STREQUAL "/iphonesimulator")
        set(header_dir "${CMAKE_CURRENT_SOURCE_DIR}/Vendor/bonus/simulator-headers")
    endif()
    target_include_directories(Vendor::${name} INTERFACE "${header_dir}")
""")
    body = body.replace("target_link_libraries(Two PRIVATE Vendor::number Vendor::bonus)", r"""
if(TEST_GRAPH_MISMATCH AND archive_subdir STREQUAL "/iphonesimulator")
    target_link_libraries(Two PRIVATE Vendor::number)
else()
    target_link_libraries(Two PRIVATE Vendor::number Vendor::bonus)
endif()
""")
    cmake.write_text(body)
    alternative_headers = source / "Vendor/bonus/simulator-headers"
    shutil.copytree(source / "Vendor/bonus/include", alternative_headers)
    with (alternative_headers / "bonus.h").open("a") as header:
        header.write("// synthetic simulator header difference\n")
    bonus_sim = source / "Vendor/bonus/lib/iphonesimulator/libbonus.a"
    correct = bonus_sim.read_bytes()
    shutil.copyfile(source / "Vendor/bonus/lib/iphoneos/libbonus.a", bonus_sim)
    rejected = subprocess.run([*args, "--stage-dir", stage], text=True, capture_output=True, env=env)
    assert rejected.returncode and "Mach-O platform does not match" in rejected.stderr, rejected.stderr
    assert not stage.exists() and not list(work.glob("cmake2spm-*"))
    bonus_sim.write_bytes(correct)
    for option, diagnostic in (
        ("-DTEST_HEADER_MISMATCH=ON", "XCFramework headers differ"),
        ("-DTEST_GRAPH_MISMATCH=ON", "Staged iOS packages differ outside the XCFramework: Package.swift"),
    ):
        rejected = subprocess.run([*args, option, "--stage-dir", stage], text=True, capture_output=True, env=env)
        assert rejected.returncode and diagnostic in rejected.stderr, rejected.stderr
        assert not stage.exists() and not list(work.glob("cmake2spm-*"))
    run(*args, "--stage-dir", stage, env=env)
    manifest = (stage / "Package.swift").read_text()
    assert 'platforms: [.iOS("16.0")]' in manifest
    assert manifest.count('.binaryTarget(name: "number"') == 1
    assert manifest.count('.binaryTarget(name: "bonus"') == 1
    assert 'dependencies: ["number"]' in manifest and 'dependencies: ["number", "bonus"]' in manifest
    # The single-SDK converter must yield the same package graph as both slices.
    for sdk in ("iphoneos", "iphonesimulator"):
        single_args = [arg for arg in args if arg != "--ios-device-and-simulator"]
        single_args += ["-DCMAKE_SYSTEM_NAME=iOS", "-DCMAKE_OSX_ARCHITECTURES=arm64",
                        f"-DCMAKE_OSX_SYSROOT={sdk}", "--print-manifest"]
        assert run(*single_args, capture_output=True, env=env).stdout == manifest
    for name in ("number", "bonus"):
        framework = stage / f"SwiftPMBinaryArtifacts/{name}.xcframework"
        slices = {item["LibraryIdentifier"]: item
                  for item in plistlib.loads((framework / "Info.plist").read_bytes())["AvailableLibraries"]}
        assert set(slices) == {"ios-arm64", "ios-arm64-simulator"}
        for sdk, identifier in (("iphoneos", "ios-arm64"), ("iphonesimulator", "ios-arm64-simulator")):
            item = slices[identifier]
            variant = framework / identifier
            assert (variant / item["LibraryPath"]).read_bytes() == (source / f"Vendor/{name}/lib/{sdk}/lib{name}.a").read_bytes()
            assert (variant / item["HeadersPath"] / "module.modulemap").read_text() == (
                f'module {name} {{\n  header "{name}.h"\n  export *\n}}\n')
    # Both pairs were checked before publishing the package.
    assert not list(work.glob("cmake2spm-*")) and not (source / "SwiftPMBinaryArtifacts").exists()
    shutil.rmtree(stage / "Vendor")
    (stage / "CMakeLists.txt").unlink()
    blocked = work / "blocked"
    blocked.mkdir()
    shim = blocked / "cmake"
    shim.write_text("#!/bin/sh\nexit 97\n")
    shim.chmod(0o755)
    consumer_env = {**os.environ, "PATH": str(blocked) + os.pathsep + os.environ["PATH"]}
    consumer = work / "Consumer"
    shutil.copytree(fixture / "Consumer", consumer)
    for sdk in ("iphoneos", "iphonesimulator"):
        sdk_root = run("xcrun", "--sdk", sdk, "--show-sdk-path", capture_output=True).stdout.strip()
        triple = "arm64-apple-ios16.0" + ("-simulator" if sdk == "iphonesimulator" else "")
        for mode in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                command = ["swift", "build", "--package-path", consumer, "--scratch-path", work / ("build-" + sdk),
                           "-c", mode, "--sdk", sdk_root, "--triple", triple, "--product", executable]
                run(*command, env=consumer_env)
                output = Path(run(*command, "--show-bin-path", env=consumer_env, capture_output=True).stdout.strip()) / executable
                assert output.is_file() and output.read_bytes()[:4] == b"\xcf\xfa\xed\xfe", output
    print("VERIFIED-INDEPENDENT-BINARY-PRODUCTS-DUAL-IOS-BEGIN")
    print(manifest, end="")
    print("VERIFIED-INDEPENDENT-BINARY-PRODUCTS-DUAL-IOS-END", flush=True)
    print("PASS: independent binary products share verified device and Simulator XCFramework pairs", flush=True)


with tempfile.TemporaryDirectory(prefix="cmake2spm-inferred-archive-") as directory:
    workspace = Path(directory).resolve()
    verify(workspace)
    if platform.system() == "Linux":
        verify_independent_apple_plan_linux(workspace / "independent-apple-plan")
    if platform.system() == "Darwin" and platform.machine() == "arm64":
        verify_ios(workspace / "ios")
        verify_multiple_macos(workspace / "multiple-macos")
        verify_multiple_ios(workspace / "multiple-ios")
        verify_find_library_directory_macos(workspace / "find-library-macos")
        verify_find_library_directory_macos(workspace / "find-library-unknown-macos", unknown=True)
        verify_find_library_directory_macos(workspace / "find-library-configured-macos", unknown=True, configured=True)
        for sdk in ("macosx", "iphoneos", "iphonesimulator"):
            verify_independent_binary_products_apple(workspace / f"independent-products-{sdk}", sdk)
        verify_independent_binary_products_dual_ios(workspace / "independent-dual-ios")
