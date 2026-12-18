"""Check evaluated IMPORTED archive and FILE_SET conversion without a mapping file."""
from pathlib import Path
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


def link_ios_consumer(work, sdk, triple, consumer_env, package_path="../generated"):
    consumer = work / "consumer"
    src = consumer / "Sources" / "Smoke"
    src.mkdir(parents=True)
    (consumer / "Package.swift").write_text('''// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", platforms: [.iOS("16.0")],
    dependencies: [.package(path: "PACKAGE_PATH")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "Wrapper", package: "generated")])])
'''.replace("PACKAGE_PATH", package_path))
    (src / "main.swift").write_text("import Wrapper\nprecondition(wrapper_value() == 42)\n")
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


with tempfile.TemporaryDirectory(prefix="cmake2spm-inferred-archive-") as directory:
    workspace = Path(directory).resolve()
    verify(workspace)
    if platform.system() == "Darwin" and platform.machine() == "arm64":
        verify_ios(workspace / "ios")
