"""Convert the CMake-selected Linux archive without handwritten mapping JSON."""
import json
import os
from pathlib import Path
import platform
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT / "build" / "cmake2spm"


def run(*args, **kwargs):
    return subprocess.run(args, check=True, text=True, **kwargs)


def verify(work):
    source = work / "source"
    headers = source / "vendor" / "headers"
    public = source / "include"
    headers.mkdir(parents=True)
    public.mkdir()
    (headers / "Probe.h").write_text("int archive_pid(void);\n")
    (headers / "Private.h").write_text("#error Not part of the public file set\n")
    (headers / "module.modulemap").write_text('module Probe { header "Probe.h" export * }\n')
    (public / "Wrapper.h").write_text("int wrapper_pid(void);\n")
    (source / "wrapper.c").write_text('#include <Probe.h>\nint wrapper_pid(void) { return archive_pid(); }\n')
    for config, delta in (("Debug", 1), ("Release", 7)):
        out = source / "vendor" / config
        out.mkdir()
        c_file = work / "archive.c"
        c_file.write_text(f"#include <unistd.h>\nint archive_pid(void) {{ return getpid() + {delta}; }}\n")
        obj = work / "archive.o"
        run("cc", "-fPIC", "-c", c_file, "-o", obj)
        run("ar", "rcs", out / "libProbe.a", obj)
    (source / "CMakeLists.txt").write_text(r'''
cmake_minimum_required(VERSION 4.5)
project(InferredArtifact LANGUAGES C)
add_library(Dependency::Probe STATIC IMPORTED)
set_property(TARGET Dependency::Probe PROPERTY SYSTEM FALSE)
set_target_properties(Dependency::Probe PROPERTIES
    IMPORTED_CONFIGURATIONS "DEBUG;RELEASE"
    IMPORTED_LOCATION_DEBUG "${CMAKE_CURRENT_SOURCE_DIR}/vendor/Debug/libProbe.a"
    IMPORTED_LOCATION_RELEASE "${CMAKE_CURRENT_SOURCE_DIR}/vendor/Release/libProbe.a")
target_sources(Dependency::Probe INTERFACE FILE_SET HEADERS
    BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/vendor/headers"
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/vendor/headers/Probe.h")
add_library(Wrapper STATIC wrapper.c)
target_include_directories(Wrapper PUBLIC include)
if(EXPORT_PROBE)
    target_link_libraries(Wrapper PUBLIC Dependency::Probe)
else()
    target_link_libraries(Wrapper PRIVATE Dependency::Probe)
endif()
''')
    arch = platform.machine()
    assert arch in ("x86_64", "aarch64"), arch
    triple = f"{arch}-unknown-linux-gnu"
    stage = work / "stage"
    base = [BIN, source, "Wrapper", "--headers", "include",
            "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_FLAGS_RELEASE="]
    args = [*base, "--auto-artifactbundle", triple, "--artifact-version", "1.2.3"]

    def rejected(cmd, message):
        result = subprocess.run(cmd, capture_output=True, text=True)
        assert result.returncode and message in result.stderr, result.stdout + result.stderr
        assert not stage.exists() and not (source / "Package.swift").exists()

    rejected([*args, "--stage-dir", stage, "-DEXPORT_PROBE=ON"],
             "public header dependency needs explicit mapping")
    other = "aarch64" if arch == "x86_64" else "x86_64"
    rejected([*base, "--auto-artifactbundle", f"{other}-unknown-linux-gnu",
              "--artifact-version", "1.2.3", "--stage-dir", stage], "matching this Linux host")
    rejected([*base, "--auto-artifactbundle", triple, "--print-manifest"], "must be specified together")
    preview = run(*args, "--print-manifest", capture_output=True).stdout
    assert preview.startswith("// swift-tools-version: 6.2\n"), preview
    assert ".binaryTarget(name: \"Probe\", path: \"SwiftPMBinaryArtifacts/Probe.artifactbundle\")" in preview
    assert not (source / "SwiftPMBinaryArtifacts").exists()
    run(*args, "--stage-dir", stage)
    assert (stage / "Package.swift").read_text() == preview
    bundle = stage / "SwiftPMBinaryArtifacts" / "Probe.artifactbundle"
    assert not (bundle / "include" / "Private.h").exists()
    assert (bundle / "library.a").read_bytes() == (source / "vendor" / "Release" / "libProbe.a").read_bytes()
    entry = json.loads((bundle / "info.json").read_text())["artifacts"]["Probe"]
    assert entry["version"] == "1.2.3" and entry["variants"][0]["supportedTriples"] == [triple]
    consumer = work / "consumer"
    src = consumer / "Sources" / "Smoke"
    src.mkdir(parents=True)
    (consumer / "Package.swift").write_text('''// swift-tools-version: 6.2
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../stage")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "Wrapper", package: "stage")])])
''')
    (src / "main.swift").write_text("import Wrapper\nimport Glibc\nprecondition(wrapper_pid() == getpid() + 7)\n")
    blocked = work / "blocked"
    blocked.mkdir()
    shim = blocked / "cmake"
    shim.write_text("#!/bin/sh\nexit 97\n")
    shim.chmod(0o755)
    env = {**os.environ, "PATH": str(blocked) + os.pathsep + os.environ["PATH"]}
    for config in ("debug", "release"):
        run("swift", "run", "--package-path", consumer, "-c", config, "Smoke", env=env)
    print("PASS: inferred Linux artifact bundle builds without a mapping file in Debug and Release")


if platform.system() == "Linux":
    with tempfile.TemporaryDirectory(prefix="cmake2spm-inferred-artifact-") as temp:
        verify(Path(temp).resolve())
