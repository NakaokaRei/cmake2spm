"""Exercise inferred binary packaging with a pinned xxHash archive and a Swift consumer."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import plistlib
import shlex
import shutil
import subprocess
import tarfile
import tempfile
import urllib.request

URL = "https://codeload.github.com/Cyan4973/xxHash/tar.gz/refs/tags/v0.8.3"
SHA256 = "aae608dfe8213dfd05d909a57718ef82f30722c392344583d3f39050c7f29a80"


def run(*args, env=None):
    try:
        return subprocess.check_output(args, text=True, env=env)
    except subprocess.CalledProcessError as error:
        if error.output:
            print(error.output, flush=True)
        raise


def checkout(archive, work):
    if archive is None:
        archive = work / "xxhash.tar.gz"
        with urllib.request.urlopen(URL, timeout=30) as source:
            archive.write_bytes(source.read(2 * 1024 * 1024))
    assert hashlib.sha256(archive.read_bytes()).hexdigest() == SHA256, "Unexpected xxHash source archive"
    output = work / "upstream"
    output.mkdir()
    with tarfile.open(archive) as tar:
        for name in ("xxhash.c", "xxhash.h", "LICENSE"):
            member = tar.getmember(f"xxHash-0.8.3/{name}")
            assert member.isfile(), member
            (output / name).write_bytes(tar.extractfile(member).read())
    return output


def verify(work, source, binary, sdk=None, *, unknown=False, configured=False):
    ios = sdk in ("iphoneos", "iphonesimulator")
    project = work / "project"
    headers = project / "archive-headers"
    include = project / "include"
    headers.mkdir(parents=True)
    include.mkdir()
    shutil.copyfile(source / "xxhash.h", headers / "xxhash.h")
    shutil.copyfile(source / "LICENSE", project / "LICENSE.xxHash")
    (headers / "module.modulemap").write_text('module XXHashBinary { header "xxhash.h" export * }\n')
    (include / "HashWrapper.h").write_text("unsigned int hash_empty(void);\n")
    (project / "wrapper.c").write_text('#include <xxhash.h>\nunsigned int hash_empty(void) { return XXH32("", 0, 0); }\n')
    (project / "CMakeLists.txt").write_text(r"""
cmake_minimum_required(VERSION 4.5)
project(XXHashWrapper LANGUAGES C)
add_library(XXHash::Binary STATIC IMPORTED)
set_target_properties(XXHash::Binary PROPERTIES
    IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/libxxhash.a" SYSTEM FALSE)
target_sources(XXHash::Binary INTERFACE FILE_SET HEADERS
    BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/archive-headers"
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/archive-headers/xxhash.h")
add_library(Wrapper STATIC wrapper.c)
target_include_directories(Wrapper PUBLIC include)
target_link_libraries(Wrapper PRIVATE XXHash::Binary)
""")
    if unknown:
        # Model a Find module's root-scope UNKNOWN IMPORTED target; the
        # underlying archive is still built from the pinned upstream source.
        cmake = project / "CMakeLists.txt"
        cmake.write_text(cmake.read_text().replace(
            "add_library(XXHash::Binary STATIC IMPORTED)",
            'find_library(XXHASH_ARCHIVE NAMES xxhash PATHS "${CMAKE_CURRENT_SOURCE_DIR}" NO_DEFAULT_PATH REQUIRED)\n'
            "add_library(XXHash::Binary UNKNOWN IMPORTED)"
        ).replace(
            'IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/libxxhash.a"',
            'IMPORTED_LOCATION "${XXHASH_ARCHIVE}"'
        ).replace(
            'target_sources(XXHash::Binary INTERFACE FILE_SET HEADERS\n'
            '    BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/archive-headers"\n'
            '    FILES "${CMAKE_CURRENT_SOURCE_DIR}/archive-headers/xxhash.h")',
            'target_include_directories(XXHash::Binary INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/archive-headers")'
        ))
        if configured:
            cmake.write_text(cmake.read_text().replace(
                'IMPORTED_LOCATION "${XXHASH_ARCHIVE}" SYSTEM FALSE',
                'IMPORTED_CONFIGURATIONS "DEBUG;RELEASE"\n'
                '    IMPORTED_LOCATION_DEBUG "${XXHASH_ARCHIVE}"\n'
                '    IMPORTED_LOCATION_RELEASE "${XXHASH_ARCHIVE}" SYSTEM FALSE'
            ))
    obj = work / "xxhash.o"
    archive = project / "libxxhash.a"
    generated = work / "generated"
    cmd = [binary, project, "Wrapper", "--headers", "include", "--stage-dir", generated,
           "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_FLAGS_RELEASE="]
    options = []
    if ios:
        triple = "arm64-apple-ios16.0" + ("-simulator" if sdk == "iphonesimulator" else "")
        clang = ["xcrun", "--sdk", sdk, "clang", "-target", triple]
        ar = ["xcrun", "--sdk", sdk, "ar"]
        options = ["--sdk", run("xcrun", "--sdk", sdk, "--show-sdk-path").strip(), "--triple", triple]
        cmd += ["--auto-xcframework", "-DCMAKE_SYSTEM_NAME=iOS", f"-DCMAKE_OSX_SYSROOT={sdk}",
                "-DCMAKE_OSX_ARCHITECTURES=arm64", "-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0"]
    elif sdk == "macosx":
        clang = ["xcrun", "--sdk", sdk, "clang", "-target", "arm64-apple-macos13.0"]
        ar = ["xcrun", "--sdk", sdk, "ar"]
        cmd += ["--auto-xcframework", "--macos-minimum", "13.0", "-DCMAKE_OSX_ARCHITECTURES=arm64"]
    else:
        clang, ar = ["cc", "-fPIC"], ["ar"]
        cmd += ["--auto-artifactbundle", f"{platform.machine()}-unknown-linux-gnu",
                "--artifact-version", "0.8.3"]
    run(*clang, "-O2", "-c", source / "xxhash.c", "-o", obj)
    run(*ar, "rcs", archive, obj)
    run(*cmd, env={**os.environ, "CMAKE_GENERATOR": "Ninja"})
    manifest = (generated / "Package.swift").read_text()
    suffix = "xcframework" if sdk else "artifactbundle"
    relative = f"SwiftPMBinaryArtifacts/XXHashBinary.{suffix}"
    assert f'.binaryTarget(name: "XXHashBinary", path: "{relative}")' in manifest
    artifact = generated / relative
    emitted, = artifact.rglob("*.a")
    assert emitted.read_bytes() == archive.read_bytes()
    assert (generated / "LICENSE.xxHash").read_bytes() == (source / "LICENSE").read_bytes()
    if sdk == "macosx" and not unknown:
        verify_forwarded_xcframework(work / "forwarded", source, binary, artifact)
        verify_forwarded_xcframework(work / "forwarded-mixed", source, binary, artifact, mixed=True)
        verify_forwarded_xcframework(work / "forwarded-auto-mixed", source, binary, artifact, mixed=True, automatic=True)
        verify_forwarded_xcframework(work / "forwarded-nested-mixed", source, binary, artifact, mixed=True, nested=True)
        verify_forwarded_xcframework(work / "forwarded-nested-auto-mixed", source, binary, artifact, mixed=True, nested=True, automatic=True)
        verify_public_xcframework_graph(work / "public-graph", source, binary, artifact)
        verify_public_xcframework_graph(work / "public-private-graph", source, binary, artifact, mixed=True)
        verify_public_xcframework_graph(work / "public-private-resources", source, binary, artifact, mixed=True, resources=True)
        verify_public_xcframework_graph(work / "public-private-prebuilt-resources", source, binary, artifact,
                                       mixed=True, resources=True, prebuilt=True)
        verify_public_xcframework_graph(work / "public-private-configured-header-resources", source, binary, artifact,
                                       mixed=True, resources=True, configured=True)
        verify_public_xcframework_graph(work / "public-private-auto-configured-header-resources", source, binary, artifact,
                                       mixed=True, resources=True, automatic=True)
        verify_public_xcframework_graph(work / "public-private-auto-configured-header-owners", source, binary, artifact,
                                       mixed=True, resources=True, automatic=True, forwarded_configured=True)
        verify_public_xcframework_graph(work / "public-private-traced-configured-header-owners", source, binary, artifact,
                                       mixed=True, resources=True, automatic=True, forwarded_configured=True, unlisted=True)

    shutil.rmtree(generated / "archive-headers")
    (generated / "libxxhash.a").unlink()
    (generated / "CMakeLists.txt").unlink()

    exercise_consumer(work, sdk, options)
    result = "linked" if ios else "built and ran"
    if configured:
        print(f'PASS: xxHash v0.8.3 configured UNKNOWN find_library import {result} for {sdk or "native GNU/Linux"} in Debug and Release', flush=True)
    elif unknown:
        print(f'PASS: xxHash v0.8.3 UNKNOWN find_library import {result} for {sdk or "native GNU/Linux"} in Debug and Release', flush=True)
    else:
        print(f'PASS: xxHash v0.8.3 {result} for {sdk or "native GNU/Linux"} in Debug and Release', flush=True)


def exercise_consumer(work, sdk, options, *, public_binary=False, multiple=False,
                      all_products=False, distinct_binary=False, resources=None):
    ios = sdk in ("iphoneos", "iphonesimulator")
    consumer = work / "consumer"
    src = consumer / "Sources/Smoke"
    src.mkdir(parents=True)
    platforms = ('platforms: [.iOS("16.0")], ' if ios else
                 'platforms: [.macOS("13.0")], ' if sdk == "macosx" else "")
    extra_product = ', .product(name: "Other", package: "generated")' if multiple else ""
    if all_products:
        extra_product += ', .product(name: "Unselected", package: "generated")'
    if resources:
        extra_product += ', .product(name: "WrapperResources", package: "generated")'
    (consumer / "Package.swift").write_text(f"""// swift-tools-version: 6.2
import PackageDescription
let package = Package(name: "Smoke", {platforms}dependencies: [.package(path: "../generated")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "Wrapper", package: "generated"){extra_product}])])
""")
    call = ('let hash: XXH32_hash_t = hash_empty()\nprecondition(hash == 0x02CC5D05)' if public_binary
            else 'precondition(hash_empty() == 0x02CC5D05)')
    extra_import = "import Other\n" if multiple else ""
    extra_call = ("precondition(other_hash() == 73)\n" if distinct_binary else
                  "precondition(other_hash() == 0x02CC5D05)\n" if multiple else "")
    if all_products:
        extra_import += "import Unselected\n"
        extra_call += "precondition(unused_value() == 42)\n"
    if resources:
        extra_import += "import WrapperResources\n"
        extra_call += "precondition(Resources.directory != nil)\n"
    (src / "main.swift").write_text(f'import Wrapper\n{extra_import}{call}\n{extra_call}print("xxHash OK")\n')
    shim = work / "no-cmake" / "cmake"
    shim.parent.mkdir()
    shim.write_text("#!/bin/sh\nexit 97\n")
    shim.chmod(0o755)
    env = {**os.environ, "PATH": str(shim.parent) + os.pathsep + os.environ["PATH"]}
    for config in ("debug", "release"):
        if ios:
            command = ["swift", "build", "--package-path", consumer, "-c", config, *options]
            run(*command, env=env)
            output = Path(run(*command, "--show-bin-path", env=env).strip()) / "Smoke"
            with output.open("rb") as stream:
                assert stream.read(4) == b"\xcf\xfa\xed\xfe", output
            if resources:
                bundles = list(output.parent.glob("*_WrapperResources.bundle"))
                assert len(bundles) == 1, bundles
                for relative, expected in resources.items():
                    file, = bundles[0].rglob("Data/" + relative)
                    assert file.read_bytes() == expected
        else:
            assert run("swift", "run", "--package-path", consumer, "-c", config, "Smoke", env=env).strip() == "xxHash OK"


def verify_forwarded_xcframework(work, source, binary, artifact, *, mixed=False, automatic=False, nested=False):
    project = work / "project"
    relative = Path("Vendor/XXHashBinary.xcframework")
    local = project / relative
    shutil.copytree(artifact, local)
    info = plistlib.loads((local / "Info.plist").read_bytes())
    slice_info, = info["AvailableLibraries"]
    assert slice_info["SupportedPlatform"] == "macos"
    assert slice_info["SupportedArchitectures"] == ["arm64"]
    selected = relative / slice_info["LibraryIdentifier"]
    archive = selected / slice_info["LibraryPath"]
    headers = selected / slice_info["HeadersPath"]
    assert (project / headers / "module.modulemap").is_file()
    shutil.copyfile(source / "LICENSE", project / "LICENSE.xxHash")
    (project / "include").mkdir()
    (project / "include" / "Wrapper.h").write_text(
        '#ifdef __cplusplus\nextern "C" {\n#endif\n'
        'unsigned int hash_empty(void);\n#ifdef __cplusplus\n}\n#endif\n')
    (project / "wrapper.cpp").write_text(
        '#include "Wrapper.h"\n#include <xxhash.h>\n'
        'unsigned int hash_empty(void) { return XXH32("", 0, 0); }\n')
    (project / "CMakeLists.txt").write_text(f"""
cmake_minimum_required(VERSION 4.5)
project(ForwardedXXHash LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS OFF)
add_library(XXHash::Binary STATIC IMPORTED)
set_target_properties(XXHash::Binary PROPERTIES
    IMPORTED_LOCATION "${{CMAKE_CURRENT_SOURCE_DIR}}/{archive.as_posix()}"
    INTERFACE_INCLUDE_DIRECTORIES "${{CMAKE_CURRENT_SOURCE_DIR}}/{headers.as_posix()}")
add_library(XXHashInterface INTERFACE)
target_link_libraries(XXHashInterface INTERFACE XXHash::Binary)
add_library(Wrapper STATIC wrapper.cpp)
target_include_directories(Wrapper PUBLIC include)
target_link_libraries(Wrapper PRIVATE XXHashInterface)
""")
    if mixed:
        (project / "offset/include").mkdir(parents=True)
        (project / "offset/include/Offset.h").write_text("unsigned int offset(void);\n")
        (project / "offset/offset.c").write_text('#include "Offset.h"\nunsigned int offset(void) { return 0; }\n')
        cmake = project / "CMakeLists.txt"
        cmake.write_text(cmake.read_text().replace("LANGUAGES CXX", "LANGUAGES C CXX").replace("add_library(XXHashInterface INTERFACE)",
            "add_library(Offset STATIC offset/offset.c)\ntarget_include_directories(Offset PUBLIC offset/include)\n"
            "add_library(XXHashInterface INTERFACE)").replace(
            "XXHashInterface INTERFACE XXHash::Binary", "XXHashInterface INTERFACE XXHash::Binary Offset"))
        wrapper = project / "wrapper.cpp"
        wrapper.write_text(wrapper.read_text().replace('#include <xxhash.h>', '#include <xxhash.h>\nextern "C" {\n#include "Offset.h"\n}').replace(
            'return XXH32("", 0, 0);', 'return XXH32("", 0, 0) + offset();'))
    if nested:
        assert mixed
        cmake = project / "CMakeLists.txt"
        cmake.write_text(cmake.read_text().replace(
            "target_link_libraries(XXHashInterface INTERFACE XXHash::Binary Offset)",
            "add_library(Inner INTERFACE)\n"
            "target_link_libraries(Inner INTERFACE XXHash::Binary)\n"
            "target_link_libraries(XXHashInterface INTERFACE Inner Offset)"))
    mapping = work / "mapping.json"
    if automatic:
        mode = ["--auto-xcframework"]
    else:
        mapping.write_text(json.dumps({"XXHash::Binary": {"binaryTarget": {"path": relative.as_posix()}}}))
        mode = ["--package-map", mapping]
    generated = work / "generated"
    run(binary, project, "Wrapper", "--headers", "include", "--stage-dir", generated,
        "--forward-private-interfaces", *mode, "--macos-minimum", "13.0",
        "-DCMAKE_OSX_ARCHITECTURES=arm64", env={**os.environ, "CMAKE_GENERATOR": "Ninja"})
    manifest = json.loads(run("swift", "package", "--package-path", generated, "dump-package"))
    graph = {t["name"]: (t["type"], [d["byName"][0] for d in t["dependencies"]]) for t in manifest["targets"]}
    expected = {"Wrapper": ("regular", ["XXHashBinary"]), "XXHashBinary": ("binary", [])}
    if mixed:
        expected["Wrapper"][1].append("Offset")
        expected["Offset"] = ("regular", [])
    assert graph == expected, graph
    assert (generated / archive).read_bytes() == (project / archive).read_bytes()
    assert (generated / "LICENSE.xxHash").read_bytes() == (source / "LICENSE").read_bytes()
    (generated / "CMakeLists.txt").unlink()
    exercise_consumer(work, "macosx", [])
    if nested and automatic:
        print("PASS: automatically reused nested forwarded xxHash v0.8.3 XCFramework with local source in Debug and Release", flush=True)
    elif automatic:
        print("PASS: automatically reused forwarded xxHash v0.8.3 XCFramework with local source in Debug and Release", flush=True)
    elif nested:
        print("PASS: nested forwarded xxHash v0.8.3 XCFramework and local source built and ran in Debug and Release", flush=True)
    elif mixed:
        print("PASS: mixed forwarded xxHash v0.8.3 XCFramework and local source built and ran in Debug and Release", flush=True)
    else:
        print("PASS: forwarded xxHash v0.8.3 XCFramework built and ran in Debug and Release", flush=True)


def prepare_xxhash_cxx_module_header(header, original):
    """Prepare a C++-module-compatible *input* XCFramework using xxHash 0.8.3.

    Clang's C++ standard header modules cannot be imported inside extern "C".
    In the pinned upstream header, move the public API's C stddef/stdint
    includes outside language linkage in C++ mode. Keep the API declarations
    and compiled archive unmodified. cmake2spm must copy this input unchanged;
    it does not silently repair a vendor's non-importable headers.
    """
    assert header.read_bytes() == original.read_bytes()
    text = header.read_text()
    linkage = '#if defined (__cplusplus)\nextern "C" {\n#endif'
    stddef = '#include <stddef.h>   /* size_t */'
    stdint = '#     include <stdint.h>'
    assert text.count(linkage) == 1 and text.count(stddef) == 1 and text.count(stdint) >= 2
    text = text.replace(linkage, '#if defined (__cplusplus)\n# include <stddef.h>\n# include <stdint.h>\nextern "C" {\n#endif', 1)
    text = text.replace(stddef, '#if !defined(__cplusplus)\n' + stddef + '\n#endif', 1)
    text = text.replace(stdint, '#     if !defined(__cplusplus)\n#       include <stdint.h>\n#     endif', 2)
    header.write_text(text)


def verify_public_xcframework_graph(work, source, binary, artifact, *, mixed=False, resources=False, prebuilt=False,
                                    configured=False, automatic=False, forwarded_configured=False, unlisted=False):
    # Reuse the public example with the real pinned xxHash binary and API.
    example = Path(__file__).resolve().parents[1] / "examples/83-public-binary-source-graph"
    project = work / "project"
    shutil.copytree(example / "SDK", project)
    (project / "Package.swift").unlink()
    shutil.rmtree(project / "SwiftPMHeaders")
    if mixed:
        run("python3", example / "prepare.py", project, "--mixed-private")
        shutil.rmtree(project / "Vendor/Number.xcframework")
    bundle = project / "Vendor/XXHashBinary.xcframework"
    shutil.copytree(artifact, bundle)
    metadata, = plistlib.loads((bundle / "Info.plist").read_bytes())["AvailableLibraries"]
    archive = bundle / metadata["LibraryIdentifier"] / metadata["LibraryPath"]
    header = bundle / metadata["LibraryIdentifier"] / metadata["HeadersPath"] / "xxhash.h"
    prepare_xxhash_cxx_module_header(header, source / "xxhash.h")
    cmake = project / "CMakeLists.txt"
    cmake.write_text(cmake.read_text().replace("Number.xcframework", "XXHashBinary.xcframework")
                     .replace("libNumber.a", archive.name).replace("Number::Binary", "XXHash::Binary"))
    for path in [*project.rglob("*.hpp"), *project.rglob("*.cpp")]:
        path.write_text(path.read_text().replace("Number.h", "xxhash.h")
                        .replace("NumberValue", "XXH32_hash_t")
                        .replace("number_value()", 'XXH32("", 0, 0)'))
    shutil.copyfile(source / "LICENSE", project / "LICENSE.xxHash")
    staged = work / "staged"
    command = [binary, project, "Top", "--headers", "top/include",
               "--export-dependency-headers", "--auto-xcframework",
               "--macos-minimum", "13.0", "-DCMAKE_OSX_ARCHITECTURES=arm64"]
    if mixed:
        command += ["--forward-private-interfaces", "-DSAMPLE_MIXED_PRIVATE=ON"]
    if resources:
        assert mixed
        command += ["-DSAMPLE_RESOURCES=ON", "--resource-dir", "assets",
                    "--configured-resource", "configured/settings.txt"]
    if prebuilt:
        assert resources
        command += ["-DSAMPLE_PREBUILT_HEADER=ON", "--prebuilt-header",
                    "core-definitions=core/definitions/version.h"]
    if configured:
        assert resources and not prebuilt
        command += ["-DSAMPLE_CONFIGURED_HEADER=ON", "--generated-header", "generated/version.h",
                    "--prebuilt-header", "core-definitions=generated/version.h"]
    if automatic:
        assert resources and not prebuilt and not configured
        command += ["-DSAMPLE_AUTO_CONFIGURED_HEADER=ON"]
    if forwarded_configured:
        assert automatic and mixed
        command += ["-DSAMPLE_FORWARDED_CONFIGURED_HEADER=ON"]
    if unlisted:
        assert forwarded_configured
        command += ["-DSAMPLE_UNLISTED_CONFIGURED_HEADERS=ON"]
    env = {**os.environ, "CMAKE_GENERATOR": "Ninja"}
    run(*command, "--stage-dir", staged, env=env)
    assert run(*command, "--print-manifest", env=env) == (staged / "Package.swift").read_text()
    package = json.loads(run("swift", "package", "--package-path", staged, "dump-package"))
    graph = {t["name"]: (t["type"], [d["byName"][0] for d in t["dependencies"]])
             for t in package["targets"]}
    expected = {"Core": ("regular", ["XXHashBinary"]), "Middle": ("regular", ["Core"]),
                "Top": ("regular", ["Middle"]), "XXHashBinary": ("binary", [])}
    if mixed:
        expected["Top"][1].extend(["Side", "Offset"])
        expected["Offset"] = ("regular", [])
        expected["Side"] = ("binary", [])
    if resources:
        expected["TopResources"] = ("regular", [])
    assert graph == expected, graph
    for item in bundle.rglob("*"):
        if item.is_file():
            assert (staged / item.relative_to(project)).read_bytes() == item.read_bytes(), item
    assert (staged / "LICENSE.xxHash").read_bytes() == (source / "LICENSE").read_bytes()
    (staged / "CMakeLists.txt").unlink()
    client = work / "Consumer"
    shutil.copytree(example / ("ResourceConsumer" if resources else "Consumer"), client)
    main = client / "Sources/Smoke/main.swift"
    if resources:
        expected_value = ("0x02CC5D27" if forwarded_configured else "0x02CC5D24" if configured or automatic
                          else "0x02CC5D22" if prebuilt else "0x02CC5D1D")
        main.write_text(main.read_text().replace("value == 64", "value == " + expected_value))
    else:
        main.write_text(main.read_text().replace("== 42", "== 0x02CC5D1D" if mixed else "== 0x02CC5D07"))
    blocker = work / "no-cmake" / "cmake"
    blocker.parent.mkdir()
    blocker.write_text("#!/bin/sh\nexit 97\n")
    blocker.chmod(0o755)
    env = {**env, "PATH": str(blocker.parent) + os.pathsep + env["PATH"]}
    for config in ("debug", "release"):
        assert run("swift", "run", "--package-path", client, "-c", config, "Smoke", env=env).strip() == "ok"
    if unlisted:
        print("PASS: automatic macOS xxHash v0.8.3 mixed binary graph infers both traced unlisted headers and uses resources in Debug and Release", flush=True)
    elif forwarded_configured:
        print("PASS: automatic macOS xxHash v0.8.3 mixed binary graph infers both private configured headers and uses resources in Debug and Release", flush=True)
    elif automatic:
        print("PASS: automatic macOS xxHash v0.8.3 mixed binary graph infers configured header without generated-header options and uses resources in Debug and Release", flush=True)
    elif configured:
        print("PASS: automatic macOS xxHash v0.8.3 mixed binary graph with configured utility header and resources in Debug and Release", flush=True)
    elif prebuilt:
        print("PASS: automatic macOS xxHash v0.8.3 mixed binary graph with prebuilt utility header and resources in Debug and Release", flush=True)
    elif resources:
        print("PASS: automatic macOS xxHash v0.8.3 PUBLIC and PRIVATE binary graph with runtime resources in Debug and Release", flush=True)
    elif mixed:
        print("PASS: automatic macOS xxHash v0.8.3 PUBLIC C++ graph with nested PRIVATE binary and source forwarding in Debug and Release", flush=True)
    else:
        print("PASS: automatic existing macOS xxHash v0.8.3 XCFramework through PUBLIC C++ headers in Debug and Release", flush=True)


def probe_xcframework_location(work, bundle, slices, env):
    """Check CMake's actual link for a folder-valued imported location."""
    source = work / "probe-xcframework-location"
    source.mkdir()
    (source / "main.c").write_text(
        '#include <xxhash.h>\nint main(void) { return XXH32("", 0, 0) != 0x02CC5D05; }\n')
    (source / "CMakeLists.txt").write_text(r"""
cmake_minimum_required(VERSION 4.5)
project(ProbeBundleLocation LANGUAGES C)
add_library(XXHash::Binary STATIC IMPORTED)
set_target_properties(XXHash::Binary PROPERTIES
    IMPORTED_CONFIGURATIONS RELEASE
    IMPORTED_LOCATION_RELEASE "${BUNDLE}"
    SYSTEM FALSE)
add_executable(probe main.c)
target_link_libraries(probe PRIVATE XXHash::Binary)
""")
    for sdk, (archive, headers) in slices.items():
        build = work / f"probe-xcframework-{sdk}"
        query = build / ".cmake/api/v1/query"
        query.mkdir(parents=True)
        (query / "codemodel-v2").touch()
        run("cmake", "-S", source, "-B", build, "-G", "Ninja",
            "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_SYSTEM_NAME=iOS",
            "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
            f"-DCMAKE_OSX_SYSROOT={sdk}", "-DCMAKE_OSX_ARCHITECTURES=arm64",
            "-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0", f"-DBUNDLE={bundle}", env=env)
        reply = build / ".cmake/api/v1/reply"
        index, = sorted(reply.glob("index-*.json"))
        codemodel = json.loads(index.read_text())["reply"]["codemodel-v2"]["jsonFile"]
        config, = json.loads((reply / codemodel).read_text())["configurations"]
        target, = (t for t in config["targets"] if t["name"] == "probe")
        result = json.loads((reply / target["jsonFile"]).read_text())
        include_dirs = {(build / i["path"]).resolve() for group in result["compileGroups"]
                        for i in group.get("includes", [])}
        # Bundle-selected headers are not necessarily present in codemodel.
        # Verify them in the exact generated compiler command instead.
        commands = json.loads((build / "compile_commands.json").read_text())
        compile_entry, = (entry for entry in commands if Path(entry["file"]).name == "main.c")
        compile_args = shlex.split(compile_entry["command"])
        compile_dir = Path(compile_entry["directory"])
        actual_includes = set()
        for idx, arg in enumerate(compile_args):
            for flag in ("-I", "-isystem"):
                if arg.startswith(flag):
                    directory = arg[len(flag):] or compile_args[idx + 1]
                    actual_includes.add((compile_dir / directory).resolve())
        assert headers.resolve() in actual_includes, compile_entry["command"]
        fragments = [item["fragment"] for item in result["link"]["commandFragments"]
                     if item["role"] == "libraries"]
        api_paths = {(build / arg).resolve() for part in fragments for arg in shlex.split(part)
                     if arg.endswith(".a")}
        for entry in config.get("abstractTargets", []):
            if entry["name"] == "XXHash::Binary":
                imported = json.loads((reply / entry["jsonFile"]).read_text())
                print(f"PROBE: CMake {sdk} imported artifacts = {imported.get('artifacts', [])!r}", flush=True)
        completed = subprocess.run(
            ["cmake", "--build", build, "--target", "probe", "--verbose"],
            text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env, check=False)
        actual = completed.stdout
        assert completed.returncode == 0, actual
        actual_paths = {(build / arg).resolve() for line in actual.splitlines()
                        for arg in shlex.split(line) if arg.endswith(".a")}
        assert archive.resolve() in actual_paths, actual
        assert actual_paths.isdisjoint(other_archive.resolve()
                                       for other_sdk, (other_archive, _) in slices.items()
                                       if other_sdk != sdk), actual
        expect_in_api = archive.resolve() in api_paths
        print(f"PASS: CMake folder import selected the {sdk} archive and headers"
              f" (File API headers: {headers.resolve() in include_dirs};"
              f" File API link archive: {expect_in_api})", flush=True)


def verify_mapped_ios(work, source, binary, *, nested=False, public_binary=False,
                      folder_location=False, forwarded=False, auto_existing=False, multiple=False,
                      all_products=False, distinct_binary=False, auto_graph=False, auto_resources=False,
                      auto_prebuilt=False):
    assert not auto_prebuilt or (auto_existing and folder_location and not nested and not multiple)
    auto_folder = auto_graph and folder_location
    assert not auto_resources or (auto_existing and folder_location and not nested and not multiple)
    assert not auto_graph or (auto_existing and nested and not public_binary)
    assert not distinct_binary or (multiple and not all_products)
    assert not public_binary or nested
    assert not folder_location or public_binary or auto_existing
    auto_public = auto_existing and public_binary
    auto_forward = auto_existing and forwarded
    assert not auto_public or (nested and not folder_location and not multiple)
    assert not auto_forward or (not nested and not folder_location and not multiple)
    assert not auto_existing or ((folder_location or auto_graph or auto_public or auto_forward) and
                                 (not nested or auto_graph or auto_public))
    assert not forwarded or not nested
    assert not multiple or auto_existing
    assert not all_products or multiple
    suffix = ("-distinct-binaries" if distinct_binary else "-all-products" if all_products else
              "-multiple" if multiple else "-auto-folder-graph" if auto_folder else "-auto-graph" if auto_graph else
              "-auto-public" if auto_public else "-auto-forward" if auto_forward else
              "-auto-prebuilt-resources" if auto_prebuilt and auto_resources else
              "-auto-prebuilt" if auto_prebuilt else
              "-auto-resources" if auto_resources else
              "-auto-existing" if auto_existing else
              "-forwarded" if forwarded else "-folder" if folder_location else
              "-public" if public_binary else "-graph" if nested else "")
    project = work / f"prebuilt-ios{suffix}"
    include = project / "include"
    include.mkdir(parents=True)
    shutil.copyfile(source / "LICENSE", project / "LICENSE.xxHash")
    (include / "HashWrapper.h").write_text("unsigned int hash_empty(void);\n")
    (project / "wrapper.c").write_text('#include <xxhash.h>\nunsigned int hash_empty(void) { return XXH32("", 0, 0); }\n')
    (project / "CMakeLists.txt").write_text(r"""
cmake_minimum_required(VERSION 4.5)
project(PrebuiltXxHash LANGUAGES C)
add_library(XXHash::Binary STATIC IMPORTED)
set_target_properties(XXHash::Binary PROPERTIES
    IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/${XXHASH_ARCHIVE}" SYSTEM FALSE)
target_include_directories(XXHash::Binary INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/${XXHASH_HEADERS}")
add_library(Wrapper STATIC wrapper.c)
target_include_directories(Wrapper PUBLIC include)
target_link_libraries(Wrapper PRIVATE XXHash::Binary)
""")
    if nested:
        # Wrapper publishes its own dependency's C header, but the XCFramework
        # belongs to Lower's implementation and must not be exposed by Wrapper.
        if not auto_graph:
            (include / "HashWrapper.h").write_text('#include <low.h>\nunsigned int hash_empty(void);\n')
        lower_headers = project / "lower" / "include"
        lower_headers.mkdir(parents=True)
        (lower_headers / "low.h").write_text("unsigned int low_hash(void);\n")
        (project / "low.c").write_text('#include <xxhash.h>\nunsigned int low_hash(void) { return XXH32("", 0, 0); }\n')
        private_include = '#include <low.h>\n' if auto_graph else ''
        if auto_folder:
            private_include += '#include <xxhash.h>\n'
        body = "return XXH32(\"\", 0, 0) == low_hash() ? low_hash() : 0;" if auto_folder else "return low_hash();"
        (project / "wrapper.c").write_text(
            '#include "HashWrapper.h"\n' + private_include +
            f'unsigned int hash_empty(void) {{ {body} }}\n')
        cmake = project / "CMakeLists.txt"
        original = cmake.read_text()
        cmake.write_text(original.replace(
            "target_link_libraries(Wrapper PRIVATE XXHash::Binary)",
            "add_library(Lower STATIC low.c)\n"
            "target_include_directories(Lower PUBLIC lower/include)\n"
            "target_link_libraries(Lower PRIVATE XXHash::Binary)\n"
            + ("target_link_libraries(Wrapper PRIVATE Lower)" if auto_graph else
               "target_link_libraries(Wrapper PUBLIC Lower)")
        ))
    if public_binary:
        # Make the public C API require the binary's Clang module. Merely
        # linking through Lower without importing its headers cannot pass.
        (lower_headers / "low.h").write_text("#include <xxhash.h>\nXXH32_hash_t low_hash(void);\n")
        (include / "HashWrapper.h").write_text("#include <low.h>\nXXH32_hash_t hash_empty(void);\n")
        cmake.write_text(cmake.read_text().replace(
            "target_link_libraries(Lower PRIVATE XXHash::Binary)",
            "target_link_libraries(Lower PUBLIC XXHash::Binary)",
        ))
    relative = "Vendor/XXHashBinary.xcframework"
    bundle = project / relative
    bundle.parent.mkdir()
    inputs = []
    for sdk in ("iphoneos", "iphonesimulator"):
        existing = work / sdk / "generated/SwiftPMBinaryArtifacts/XXHashBinary.xcframework"
        with (existing / "Info.plist").open("rb") as stream:
            spec, = plistlib.load(stream)["AvailableLibraries"]
        slice_dir = existing / spec["LibraryIdentifier"]
        inputs += ["-library", slice_dir / spec["LibraryPath"], "-headers", slice_dir / spec["HeadersPath"]]
    run("xcodebuild", "-create-xcframework", *inputs, "-output", bundle)
    with (bundle / "Info.plist").open("rb") as stream:
        info = plistlib.load(stream)
    slices = {
        "iphonesimulator" if spec.get("SupportedPlatformVariant") == "simulator" else "iphoneos":
        (bundle / spec["LibraryIdentifier"] / spec["LibraryPath"],
         bundle / spec["LibraryIdentifier"] / spec["HeadersPath"])
        for spec in info["AvailableLibraries"]
    }
    assert len(info["AvailableLibraries"]) == 2
    assert set(slices) == {"iphoneos", "iphonesimulator"}
    if not nested and not forwarded and not folder_location:
        probe_xcframework_location(work, bundle, slices, os.environ.copy())
    cmake = project / "CMakeLists.txt"
    if forwarded:
        cmake.write_text(cmake.read_text().replace(
            "target_link_libraries(Wrapper PRIVATE XXHash::Binary)",
            "add_library(XXHashInterface INTERFACE)\n"
            "target_link_libraries(XXHashInterface INTERFACE XXHash::Binary)\n"
            "target_link_libraries(Wrapper PRIVATE XXHashInterface)",
        ))
    if folder_location:
        cmake.write_text(cmake.read_text().replace(
            'IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/${XXHASH_ARCHIVE}" SYSTEM FALSE)\n'
            'target_include_directories(XXHash::Binary INTERFACE\n'
            '    "${CMAKE_CURRENT_SOURCE_DIR}/${XXHASH_HEADERS}")',
            'IMPORTED_CONFIGURATIONS RELEASE\n'
            '    IMPORTED_LOCATION_RELEASE "${CMAKE_CURRENT_SOURCE_DIR}/${XXHASH_ARCHIVE}" SYSTEM FALSE)',
        ))
        assert "target_include_directories(XXHash::Binary" not in cmake.read_text()
    if multiple:
        other_headers = project / "other" / "include"
        other_headers.mkdir(parents=True)
        (other_headers / "OtherHash.h").write_text("unsigned int other_hash(void);\n")
        (project / "other.c").write_text(
            '#include <xxhash.h>\nunsigned int other_hash(void) { return XXH32("", 0, 0); }\n')
        (project / "unused.c").write_text("int unused(void) { return 0; }\n")
        cmake.write_text(cmake.read_text() + '''
add_library(Other STATIC other.c)
target_include_directories(Other PUBLIC other/include)
target_link_libraries(Other PRIVATE XXHash::Binary)
add_library(Unselected STATIC unused.c)
''')
    if distinct_binary:
        fixture = work / "second-binary-fixture"
        fixture_headers = fixture / "Headers"
        fixture_headers.mkdir(parents=True)
        (fixture_headers / "second_binary.h").write_text("unsigned int second_binary(void);\n")
        (fixture_headers / "module.modulemap").write_text(
            'module SecondBinary { header "second_binary.h" export * }\n')
        fixture_source = fixture / "second.c"
        fixture_source.write_text('#include "second_binary.h"\nunsigned int second_binary(void) { return 73; }\n')
        second_inputs = []
        for sdk in slices:
            triple = "arm64-apple-ios16.0" + ("-simulator" if sdk == "iphonesimulator" else "")
            sdk_dir = fixture / sdk
            sdk_dir.mkdir()
            obj, archive = sdk_dir / "second.o", sdk_dir / "libsecond.a"
            run("xcrun", "--sdk", sdk, "clang", "-target", triple, "-I", fixture_headers,
                "-c", fixture_source, "-o", obj)
            run("xcrun", "--sdk", sdk, "ar", "rcs", archive, obj)
            second_inputs += ["-library", archive, "-headers", fixture_headers]
        second_bundle = bundle.parent / "SecondBinary.xcframework"
        run("xcodebuild", "-create-xcframework", *second_inputs, "-output", second_bundle)
        cmake.write_text(cmake.read_text().replace(
            "target_link_libraries(Other PRIVATE XXHash::Binary)",
            "add_library(Second::Binary STATIC IMPORTED)\n"
            'set_target_properties(Second::Binary PROPERTIES IMPORTED_LOCATION '
            '"${CMAKE_CURRENT_SOURCE_DIR}/Vendor/SecondBinary.xcframework" SYSTEM FALSE)\n'
            "target_link_libraries(Other PRIVATE Second::Binary)",
        ))
        (project / "other.c").write_text(
            '#include <second_binary.h>\nunsigned int other_hash(void) { return second_binary(); }\n')
    if all_products:
        plain_headers = project / "plain" / "include"
        plain_headers.mkdir(parents=True)
        (plain_headers / "Plain.h").write_text("int unused_value(void);\n")
        (project / "unused.c").write_text('#include "Plain.h"\nint unused_value(void) { return 42; }\n')
        cmake.write_text(cmake.read_text() +
                         "target_include_directories(Unselected PUBLIC plain/include)\n")
    prebuilt_header = "definitions/version.h"
    if auto_prebuilt:
        (project / "definitions").mkdir()
        (project / prebuilt_header).write_text("#define WRAPPER_VERSION 42\n")
        with cmake.open("a") as handle:
            handle.write('target_include_directories(Wrapper PRIVATE definitions)\n'
                         'add_custom_target(wrapper-definitions COMMAND false)\n'
                         'add_dependencies(Wrapper wrapper-definitions)\n')
        wrapper = project / "wrapper.c"
        wrapper.write_text("#include <version.h>\n"
                           "#if WRAPPER_VERSION != 42\n"
                           "#error Unexpected version header\n"
                           "#endif\n" + wrapper.read_text())
    resources = {"settings.json": b'{"level": 1}\n',
                 "assets/models/config.txt": b"model fixture\n"} if auto_resources else {}
    for relative_file, contents in resources.items():
        path = project / relative_file
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(contents)
    configured_file = "configured/model.cfg"
    if auto_prebuilt and auto_resources:
        (project / "model.cfg.in").write_text("schema=@MODEL_SCHEMA@\n")
        with cmake.open("a") as handle:
            handle.write("set(MODEL_SCHEMA 42)\n"
                         "configure_file(model.cfg.in configured/model.cfg @ONLY)\n")
        resources[configured_file] = b"schema=42\n"
    mapping = work / f"ios-binary-map{suffix}.json"
    if not auto_existing:
        mapping.write_text(json.dumps({"XXHash::Binary": {"binaryTarget": {"path": relative}}}))
    env = {**os.environ, "CMAKE_GENERATOR": "Ninja"}

    def command(sdk, output, archive_sdk=None, *, wrapper_only=False, with_prebuilt=True):
        archive, _ = slices[archive_sdk or sdk]
        library = bundle if folder_location else archive
        _, headers = slices[sdk]
        headers_option = ["--export-dependency-headers"] if nested and not auto_graph else []
        if forwarded:
            headers_option.append("--forward-private-interfaces")
        cmake_headers = [] if folder_location else [f"-DXXHASH_HEADERS={headers.relative_to(project)}"]
        binary_options = ["--auto-xcframework"] if auto_existing else ["--package-map", mapping]
        products = (["Wrapper", "--headers", "include"] if wrapper_only else
                    [] if all_products else ["Wrapper", "Other"] if multiple else
                    ["Wrapper"] if auto_prebuilt and auto_resources else
                    ["Wrapper", "--headers", "include"])
        resource_options = ["--resource", "settings.json", "--resource-dir", "assets"] if auto_resources else []
        if auto_prebuilt and auto_resources:
            resource_options.extend(("--configured-resource", configured_file))
        prebuilt_options = (["--prebuilt-header", f"wrapper-definitions={prebuilt_header}"]
                            if auto_prebuilt and with_prebuilt else [])
        return [binary, project, *products, *binary_options, *resource_options, *prebuilt_options,
                *headers_option, "--stage-dir", output, "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_FLAGS_RELEASE=",
                "-DCMAKE_SYSTEM_NAME=iOS", f"-DCMAKE_OSX_SYSROOT={sdk}",
                "-DCMAKE_OSX_ARCHITECTURES=arm64", "-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0",
                f"-DXXHASH_ARCHIVE={library.relative_to(project)}", *cmake_headers]

    for sdk in slices:
        client = work / f"mapped-{sdk}{suffix}"
        client.mkdir()
        generated = client / "generated"
        run(*command(sdk, generated), env=env)
        text = (generated / "Package.swift").read_text()
        assert '.iOS("16.0")' in text
        assert f'.binaryTarget(name: "XXHashBinary", path: "{relative}")' in text
        assert 'dependencies: ["XXHashBinary"]' in text
        assert not forwarded or "XXHashInterface" not in text
        if auto_prebuilt:
            assert "wrapper-definitions" not in text
            assert (generated / prebuilt_header).read_bytes() == (project / prebuilt_header).read_bytes()
        if multiple:
            assert text.count('.binaryTarget(name: "XXHashBinary"') == 1
            assert text.count('dependencies: ["XXHashBinary"]') == (1 if distinct_binary else 2)
            if distinct_binary:
                assert '.binaryTarget(name: "SecondBinary", path: "Vendor/SecondBinary.xcframework")' in text
                assert text.count('dependencies: ["SecondBinary"]') == 1
                for member in second_bundle.rglob("*.a"):
                    assert (generated / member.relative_to(project)).read_bytes() == member.read_bytes()
            assert '.library(name: "Other", targets: ["Other"])' in text
            if all_products:
                assert '.library(name: "Unselected", targets: ["Unselected"])' in text
                assert text.count('"unused.c"') == 1
            else:
                assert "Unselected" not in text
        if auto_existing:
            assert not mapping.exists()
            assert not (generated / "SwiftPMBinaryArtifacts").exists()
            assert (generated / relative / "Info.plist").read_bytes() == (bundle / "Info.plist").read_bytes()
        if nested:
            assert 'dependencies: ["Lower"]' in text
            if auto_graph:
                assert text.count('dependencies: ["XXHashBinary"]') == 1
                assert not (generated / "SwiftPMHeaders/Lower/low.h").exists()
            else:
                assert (generated / "SwiftPMHeaders/Lower/low.h").is_file()
        assert str(work) not in text
        for archive, _ in slices.values():
            assert (generated / archive.relative_to(project)).read_bytes() == archive.read_bytes()
        assert (generated / "LICENSE.xxHash").read_bytes() == (source / "LICENSE").read_bytes()
        (generated / "CMakeLists.txt").unlink()
        triple = "arm64-apple-ios16.0" + ("-simulator" if sdk == "iphonesimulator" else "")
        options = ["--sdk", run("xcrun", "--sdk", sdk, "--show-sdk-path").strip(), "--triple", triple]
        try:
            exercise_consumer(client, sdk, options, public_binary=public_binary, multiple=multiple,
                              all_products=all_products, distinct_binary=distinct_binary, resources=resources)
        except subprocess.CalledProcessError:
            if auto_graph or auto_public or auto_prebuilt or auto_resources:
                print(f"Generated manifest for {sdk}:\n{text}", flush=True)
            raise
        case = ("through two products using distinct named XCFrameworks without a package map "
                if distinct_binary else "through automatically discovered products sharing one binary without a package map "
                if all_products else "through two products sharing one binary without a package map " if multiple else
                "from a folder import through a private source dependency without a package map " if auto_folder else
                "through a private source dependency without a package map " if auto_graph else
                "through public source and binary headers without a package map " if auto_public else
                "through a PRIVATE INTERFACE wrapper without a package map " if auto_forward else
                "with a prebuilt utility header and runtime resources without a package map "
                if auto_prebuilt and auto_resources else
                "with a prebuilt utility header without a package map " if auto_prebuilt else
                "with bundled runtime resources without a package map " if auto_resources else
                "from a CMake folder import without a package map " if auto_existing else
                "through a PRIVATE INTERFACE wrapper " if forwarded else
                "from a CMake folder import " if folder_location else
                "through public headers " if public_binary else
                "through a source target " if nested else "")
        print(f"PASS: mapped existing xxHash iOS XCFramework linked {case}for {sdk} in Debug and Release", flush=True)
        if auto_prebuilt and auto_resources:
            print(f"PASS: inferred XCFramework stages the evaluated configured resource for {sdk} in Debug and Release",
                  flush=True)

    if nested and not public_binary and not auto_folder:
        return

    def expect_failure(output, arguments, diagnostic):
        result = subprocess.run(arguments, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                env=env, check=False)
        assert result.returncode != 0 and diagnostic in result.stdout, result.stdout
        assert not (output / "Package.swift").exists()

    if auto_prebuilt:
        sdk = "iphonesimulator"
        unmapped = work / "auto-prebuilt-without-option"
        expect_failure(unmapped, command(sdk, unmapped, with_prebuilt=False),
                       "Unsupported non-link build dependency:")
        decoy = project / "other" / "version.h"
        decoy.parent.mkdir()
        decoy.write_bytes((project / prebuilt_header).read_bytes())
        outside = work / "auto-prebuilt-outside-includes"
        expect_failure(outside, [
            "wrapper-definitions=other/version.h" if arg == f"wrapper-definitions={prebuilt_header}" else arg
            for arg in command(sdk, outside)
        ], "Prebuilt header must remain in an evaluated include directory")
        bare_archive = project / "libBareXXHash.a"
        shutil.copyfile(slices[sdk][0], bare_archive)
        bare = work / "auto-prebuilt-with-bare-archive"
        expect_failure(bare, [
            "-DXXHASH_ARCHIVE=libBareXXHash.a" if str(arg).startswith("-DXXHASH_ARCHIVE=") else arg
            for arg in command(sdk, bare)
        ], "--auto-xcframework with runtime resources requires an existing local iOS XCFramework."
           if auto_resources else "--auto-xcframework with --prebuilt-header requires an existing local iOS XCFramework.")
        if auto_resources:
            overlap_file = bundle / "not-a-runtime-resource.txt"
            overlap_file.write_text("inside XCFramework\n")
            overlap = work / "auto-prebuilt-resources-overlap"
            expect_failure(overlap, [*command(sdk, overlap), "--resource", overlap_file.relative_to(project)],
                           "Runtime resource overlaps an XCFramework mapping")
            header_as_resource = work / "auto-prebuilt-header-as-resource"
            expect_failure(header_as_resource, [
                *command(sdk, header_as_resource), "--resource-extension", ".h", "--resource", prebuilt_header,
            ], "Runtime resource must not be a header or module map")
            print("PASS: combined runtime resources reject XCFramework overlap and prebuilt headers", flush=True)
            absent = work / "auto-configured-resource-absent"
            expect_failure(absent, [
                "configured/missing.cfg" if arg == configured_file else arg
                for arg in command(sdk, absent)
            ], "Configured resource was not produced as a regular file by CMake configure")
            print("PASS: inferred XCFramework requires configured resources to be produced by CMake", flush=True)
            (project / "extra-include").mkdir()
            with cmake.open("a") as handle:
                handle.write("target_include_directories(Wrapper PUBLIC extra-include)\n")
            ambiguous = work / "auto-prebuilt-resources-ambiguous-headers"
            expect_failure(ambiguous, command(sdk, ambiguous),
                           "--auto-headers found multiple public include directories. Use an explicit header option.")
            print("PASS: combined iOS conversion does not guess between public include directories", flush=True)
        else:
            print("PASS: inferred XCFramework prebuilt headers require an explicit utility mapping and a consumer include root",
                  flush=True)
        return

    if auto_resources:
        marker = bundle / "not-a-runtime-resource.txt"
        marker.write_text("inside XCFramework\n")
        overlap = work / "auto-resource-with-overlap"
        expect_failure(overlap, [*command("iphonesimulator", overlap),
                                 "--resource", marker.relative_to(project)],
                       "Runtime resource overlaps an XCFramework mapping")
        bare_archive = project / "libBareXXHash.a"
        shutil.copyfile(slices["iphonesimulator"][0], bare_archive)
        bare = work / "auto-resources-with-bare-archive"
        expect_failure(bare, [
            "-DXXHASH_ARCHIVE=libBareXXHash.a" if str(arg).startswith("-DXXHASH_ARCHIVE=") else arg
            for arg in command("iphonesimulator", bare)
        ], "--auto-xcframework with runtime resources requires an existing local iOS XCFramework.")
        print("PASS: runtime resources reject XCFramework overlap and bare archive packaging", flush=True)
        return

    if auto_folder:
        _, headers = slices["iphonesimulator"]
        with cmake.open("a") as handle:
            handle.write('\ntarget_compile_options(Wrapper PRIVATE "-I${CMAKE_CURRENT_SOURCE_DIR}/'
                         + headers.relative_to(project).as_posix() + '")\n')
        output = work / "auto-folder-graph-duplicate-include"
        expect_failure(output, command("iphonesimulator", output),
                       "Ambiguous implicit XCFramework headers")
        print("PASS: automatic inherited XCFramework headers reject a duplicate compile option", flush=True)
        return

    if auto_public:
        bare_archive = project / "libBareXXHash.a"
        shutil.copyfile(slices["iphonesimulator"][0], bare_archive)
        output = work / "auto-public-with-bare-archive"
        expect_failure(output, [
            "-DXXHASH_ARCHIVE=libBareXXHash.a" if str(arg).startswith("-DXXHASH_ARCHIVE=") else arg
            for arg in command("iphonesimulator", output)
        ], "--auto-xcframework with --export-dependency-headers requires an existing local iOS XCFramework")
        print("PASS: automatic public header export rejects a bare iOS archive", flush=True)
        return

    if all_products:
        # Product discovery must not ignore a found but unsupported executable.
        cmake.write_text(cmake.read_text() + '\nadd_executable(Unsupported unsupported.c)\n')
        (project / "unsupported.c").write_text("int main(void) { return 0; }\n")
        unsupported = work / "auto-all-with-unsupported-executable"
        expect_failure(unsupported, command("iphonesimulator", unsupported),
                       "Cannot convert product Unsupported: iOS XCFramework mappings require ordinary static")
        return

    if distinct_binary:
        cmake.write_text(cmake.read_text() + "\ntarget_link_libraries(Wrapper PRIVATE Second::Binary)\n")
        (project / "wrapper.c").write_text(
            '#include <xxhash.h>\n#include <second_binary.h>\n'
            'unsigned int hash_empty(void) { return second_binary() == 73 ? XXH32("", 0, 0) : 0; }\n')
        for sdk in slices:
            client = work / f"two-binaries-one-product-{sdk}"
            client.mkdir()
            generated = client / "generated"
            run(*command(sdk, generated, wrapper_only=True), env=env)
            manifest = (generated / "Package.swift").read_text()
            assert manifest.count(".binaryTarget(") == 2
            assert ('dependencies: ["XXHashBinary", "SecondBinary"]' in manifest or
                    'dependencies: ["SecondBinary", "XXHashBinary"]' in manifest)
            assert '.library(name: "Other"' not in manifest
            (generated / "CMakeLists.txt").unlink()
            triple = "arm64-apple-ios16.0" + ("-simulator" if sdk == "iphonesimulator" else "")
            options = ["--sdk", run("xcrun", "--sdk", sdk, "--show-sdk-path").strip(), "--triple", triple]
            exercise_consumer(client, sdk, options)
            print(f"PASS: one SwiftPM product linked two distinct existing XCFrameworks for {sdk} in Debug and Release",
                  flush=True)
        shutil.copyfile(fixture / "iphonesimulator" / "libsecond.a", project / "Bare.a")
        cmake.write_text(cmake.read_text() +
                         "\nadd_library(Bare::Binary STATIC IMPORTED)\n"
                         'set_target_properties(Bare::Binary PROPERTIES IMPORTED_LOCATION '
                         '"${CMAKE_CURRENT_SOURCE_DIR}/Bare.a" SYSTEM FALSE)\n'
                         "target_link_libraries(Wrapper PRIVATE Bare::Binary)\n")
        mixed = work / "existing-bundles-with-unresolved-static-import"
        expect_failure(mixed, command("iphonesimulator", mixed, wrapper_only=True),
                       "cannot mix existing iOS XCFrameworks with unresolved imported static libraries")
        print("PASS: automatic iOS reuse rejects a bare archive mixed with existing XCFrameworks", flush=True)
        return
    if multiple:
        conflicting = bundle.parent / "Conflict" / bundle.name
        shutil.copytree(bundle, conflicting)
        cmake.write_text(cmake.read_text().replace(
            "target_link_libraries(Other PRIVATE XXHash::Binary)",
            "add_library(Second::Binary STATIC IMPORTED)\n"
            'set_target_properties(Second::Binary PROPERTIES IMPORTED_LOCATION '
            '"${CMAKE_CURRENT_SOURCE_DIR}/Vendor/Conflict/XXHashBinary.xcframework" SYSTEM FALSE)\n'
            "target_link_libraries(Other PRIVATE Second::Binary)",
        ))
        conflict = work / "multiple-conflicting-bundles"
        expect_failure(conflict, command("iphonesimulator", conflict),
                       "Conflicting automatic iOS XCFramework imports for XXHashBinary")
        print("PASS: automatic iOS XCFramework reuse rejects two bundles sharing a module name", flush=True)
        return

    if forwarded:
        original = cmake.read_text()
        cmake.write_text(original.replace("Wrapper PRIVATE XXHashInterface",
                                          "Wrapper PUBLIC XXHashInterface"))
        public_wrapper = work / "forwarded-public-wrapper"
        expect_failure(public_wrapper, command("iphonesimulator", public_wrapper),
                       "Unsupported PRIVATE INTERFACE static forwarding")
        cmake.write_text(original)
    if auto_forward:
        print("PASS: automatic forwarding rejects a PUBLIC INTERFACE edge", flush=True)
        return
    if not public_binary and not forwarded and not folder_location:
        mismatched = work / "mapped-wrong-slice"
        expect_failure(mismatched, command("iphonesimulator", mismatched, "iphoneos"),
                       "CMake archive does not match the selected XCFramework slice")
    if folder_location:
        original = cmake.read_text()
        _, wrong_headers = slices["iphoneos"]
        # This is a valid directory and contains matching ARM64 API headers,
        # but it must not be consumed for a Simulator conversion.
        target = "Wrapper" if auto_existing else "Lower"
        cmake.write_text(original + '''
if(DEFINED WRONG_SLICE_HEADERS)
    target_compile_options(CMAKE_TARGET_PLACEHOLDER PRIVATE "-I${CMAKE_CURRENT_SOURCE_DIR}/${WRONG_SLICE_HEADERS}")
endif()
'''.replace("CMAKE_TARGET_PLACEHOLDER", target))
        wrong_include = work / f"mapped-wrong-slice-header{suffix}"
        expect_failure(wrong_include,
                       [*command("iphonesimulator", wrong_include),
                        f"-DWRONG_SLICE_HEADERS={wrong_headers.relative_to(project)}"],
                       "Unmapped compiler flags:")
        cmake.write_text(original)
    if auto_existing:
        outer = bundle.parent / "Outer.xcframework"
        outer.mkdir()
        inner = outer / bundle.name
        shutil.copytree(bundle, inner)
        ambiguous = work / "auto-ambiguous-existing-bundle"
        archive, headers = slices["iphonesimulator"]
        nested_archive = inner / archive.relative_to(bundle)
        nested_headers = inner / headers.relative_to(bundle)
        original = cmake.read_text()
        # Point CMake straight at the archive so Xcode does not interpret the
        # deliberately nested fixture before the converter can reject it.
        cmake.write_text(original.replace(
            'IMPORTED_CONFIGURATIONS RELEASE\n'
            '    IMPORTED_LOCATION_RELEASE "${CMAKE_CURRENT_SOURCE_DIR}/${XXHASH_ARCHIVE}" SYSTEM FALSE)',
            'IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/${XXHASH_ARCHIVE}" SYSTEM FALSE)\n'
            'target_include_directories(XXHash::Binary INTERFACE\n'
            '    "${CMAKE_CURRENT_SOURCE_DIR}/${XXHASH_HEADERS}")',
        ))
        alternate = [
            f"-DXXHASH_ARCHIVE={nested_archive.relative_to(project)}"
            if isinstance(arg, str) and arg.startswith("-DXXHASH_ARCHIVE=") else arg
            for arg in command("iphonesimulator", ambiguous)
        ]
        expect_failure(ambiguous, [*alternate, f"-DXXHASH_HEADERS={nested_headers.relative_to(project)}"],
                       "multiple XCFramework parent directories")
        cmake.write_text(original)
        shutil.rmtree(outer)
    missing_map = work / f"mapped-no-module{suffix}"
    (slices["iphonesimulator"][1] / "module.modulemap").unlink()
    expect_failure(missing_map, command("iphonesimulator", missing_map),
                   "iOS binaryTarget mappings require a regular Headers/module.modulemap")


def exercise_independent_binary_products(work):
    consumer = work / "consumer"
    src = consumer / "Sources/Smoke"
    src.mkdir(parents=True)
    (consumer / "Package.swift").write_text("""
// swift-tools-version: 6.2
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../generated")],
    targets: [.executableTarget(name: "Smoke", dependencies: [
        .product(name: "FirstWrapper", package: "generated"),
        .product(name: "SecondWrapper", package: "generated")
    ])])
""".lstrip())
    (src / "main.swift").write_text(
        "import FirstWrapper\nimport SecondWrapper\n"
        "precondition(first_hash() == 0x02CC5D05)\n"
        "precondition(second_hash() == 0x02CC5D06)\n"
        'print("xxHash shared binary OK")\n')
    blocker = work / "no-cmake" / "cmake"
    blocker.parent.mkdir()
    blocker.write_text("#!/bin/sh\nexit 97\n")
    blocker.chmod(0o755)
    env = {**os.environ, "PATH": str(blocker.parent) + os.pathsep + os.environ["PATH"]}
    for config in ("debug", "release"):
        assert run("swift", "run", "--package-path", consumer, "-c", config, "Smoke", env=env).strip() == "xxHash shared binary OK"


def verify_independent_products_linux(work, source, binary):
    project = work / "project"
    headers = project / "archive-headers"
    headers.mkdir(parents=True)
    shutil.copyfile(source / "xxhash.h", headers / "xxhash.h")
    shutil.copyfile(source / "LICENSE", project / "LICENSE.xxHash")
    (headers / "module.modulemap").write_text('module XXHashBinary { header "xxhash.h" export * }\n')
    for product, function, increment in (("FirstWrapper", "first_hash", 0), ("SecondWrapper", "second_hash", 1)):
        folder = project / product
        (folder / "include").mkdir(parents=True)
        (folder / "include" / f"{product}.h").write_text(f"unsigned int {function}(void);\n")
        (folder / "wrapper.c").write_text(
            f'#include "{product}.h"\n#include <xxhash.h>\n'
            f'unsigned int {function}(void) {{ return XXH32("", 0, 0) + {increment}; }}\n')
    (project / "CMakeLists.txt").write_text(r"""
cmake_minimum_required(VERSION 4.5)
project(SharedXXHashProducts LANGUAGES C)
find_library(XXHASH_ARCHIVE NAMES xxhash PATHS "${CMAKE_CURRENT_SOURCE_DIR}" NO_DEFAULT_PATH REQUIRED)
add_library(XXHash::Binary UNKNOWN IMPORTED)
set_target_properties(XXHash::Binary PROPERTIES IMPORTED_LOCATION "${XXHASH_ARCHIVE}" SYSTEM FALSE)
target_include_directories(XXHash::Binary INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/archive-headers")
foreach(product IN ITEMS FirstWrapper SecondWrapper)
    add_library(${product} STATIC ${product}/wrapper.c)
    target_include_directories(${product} PUBLIC ${product}/include)
    target_link_libraries(${product} PRIVATE XXHash::Binary)
endforeach()
""")
    obj = work / "xxhash.o"
    archive = project / "libxxhash.a"
    run("cc", "-fPIC", "-O2", "-c", source / "xxhash.c", "-o", obj)
    run("ar", "rcs", archive, obj)
    generated = work / "generated"
    command = [binary, project, "--auto-artifactbundle", f"{platform.machine()}-unknown-linux-gnu",
               "--artifact-version", "0.8.3"]
    env = {**os.environ, "CMAKE_GENERATOR": "Ninja"}
    run(*command, "--stage-dir", generated, env=env)
    manifest = (generated / "Package.swift").read_text()
    assert manifest.count('.binaryTarget(name: "XXHashBinary"') == 1
    assert manifest.count('dependencies: ["XXHashBinary"]') == 2
    assert run(*command, "--print-manifest", env=env) == manifest
    artifact = generated / "SwiftPMBinaryArtifacts/XXHashBinary.artifactbundle"
    assert (artifact / "library.a").read_bytes() == archive.read_bytes()
    assert (generated / "LICENSE.xxHash").read_bytes() == (source / "LICENSE").read_bytes()
    shutil.rmtree(generated / "archive-headers")
    (generated / "libxxhash.a").unlink()
    (generated / "CMakeLists.txt").unlink()
    exercise_independent_binary_products(work)
    print("PASS: two independent products share one xxHash v0.8.3 binary target on GNU/Linux", flush=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--bin", required=True, type=Path)
    parser.add_argument("--archive", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="cmake2spm-xxhash-") as temporary:
        work = Path(temporary).resolve()
        source = checkout(args.archive, work)
        if platform.system() == "Darwin" and platform.machine() == "arm64":
            for sdk in ("macosx", "iphoneos", "iphonesimulator"):
                verify(work / sdk, source, args.bin.resolve(strict=True), sdk)
            verify(work / "macos-unknown", source, args.bin.resolve(strict=True), "macosx", unknown=True)
            verify(work / "macos-configured", source, args.bin.resolve(strict=True), "macosx", unknown=True, configured=True)
            verify_mapped_ios(work, source, args.bin.resolve(strict=True))
            verify_mapped_ios(work, source, args.bin.resolve(strict=True), nested=True)
            verify_mapped_ios(work, source, args.bin.resolve(strict=True), nested=True, public_binary=True)
            verify_mapped_ios(work, source, args.bin.resolve(strict=True),
                              nested=True, public_binary=True, folder_location=True)
            verify_mapped_ios(work, source, args.bin.resolve(strict=True), forwarded=True)
            verify_mapped_ios(work, source, args.bin.resolve(strict=True),
                              folder_location=True, auto_existing=True)
            verify_mapped_ios(work, source, args.bin.resolve(strict=True),
                              folder_location=True, auto_existing=True, multiple=True)
            verify_mapped_ios(work, source, args.bin.resolve(strict=True),
                              folder_location=True, auto_existing=True, multiple=True, all_products=True)
            verify_mapped_ios(work, source, args.bin.resolve(strict=True),
                              folder_location=True, auto_existing=True, multiple=True, distinct_binary=True)
            verify_mapped_ios(work, source, args.bin.resolve(strict=True),
                              auto_existing=True, nested=True, auto_graph=True)
            verify_mapped_ios(work, source, args.bin.resolve(strict=True),
                              auto_existing=True, nested=True, public_binary=True)
            verify_mapped_ios(work, source, args.bin.resolve(strict=True), folder_location=True,
                              auto_existing=True, nested=True, auto_graph=True)
            verify_mapped_ios(work, source, args.bin.resolve(strict=True),
                              auto_existing=True, forwarded=True)
            verify_mapped_ios(work, source, args.bin.resolve(strict=True), folder_location=True,
                              auto_existing=True, auto_resources=True)
            verify_mapped_ios(work, source, args.bin.resolve(strict=True), folder_location=True,
                              auto_existing=True, auto_prebuilt=True)
            verify_mapped_ios(work, source, args.bin.resolve(strict=True), folder_location=True,
                              auto_existing=True, auto_prebuilt=True, auto_resources=True)
        elif platform.system() == "Linux":
            verify(work / "linux", source, args.bin.resolve(strict=True))
            verify(work / "linux-unknown", source, args.bin.resolve(strict=True), unknown=True)
            verify(work / "linux-configured", source, args.bin.resolve(strict=True), unknown=True, configured=True)
            verify_independent_products_linux(work / "linux-products", source, args.bin.resolve(strict=True))
        else:
            raise SystemExit("Requires Apple Silicon or a supported native Linux host")


if __name__ == "__main__":
    main()
