#!/usr/bin/env python3
"""Verify that an explicit prebuilt header can replace one order-only utility."""
import os
from pathlib import Path
import subprocess
import tempfile


def run(*args, **kwargs):
    return subprocess.run(args, check=True, text=True, **kwargs)


def verify(work):
    parent = work / "source"
    headers = parent / "include" / "detail"
    headers.mkdir(parents=True)
    (headers / "definitions.h").write_text("#define FIXTURE_ANSWER 42\n")
    # A module-named umbrella header cannot sit alongside a subdirectory on macOS.
    (headers.parent / "sdk_api.h").write_text("int answer(void);\n")
    (parent / "fixture.c").write_text(
        '#include <detail/definitions.h>\nint answer(void) { return FIXTURE_ANSWER; }\n')
    (parent / "header-helper.cmake").write_text(
        'file(WRITE "${CMAKE_CURRENT_LIST_DIR}/utility-ran" "unexpected")\n')
    recipe = """cmake_minimum_required(VERSION 4.2)
project(HeaderFixture LANGUAGES C)
add_custom_target(generate-definitions ALL
    COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/header-helper.cmake")
add_library(fixture-core STATIC fixture.c)
target_include_directories(fixture-core PUBLIC include)
add_dependencies(fixture-core generate-definitions)
"""
    build_file = parent / "CMakeLists.txt"
    build_file.write_text(recipe)
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build" / "cmake2spm"))
    command = [converter, str(parent), "fixture-core", "--module-name", "Fixture", "--headers", "include"]
    opt_in = ["--prebuilt-header", "generate-definitions=include/detail/definitions.h"]

    def reject(diagnostic, *options):
        rejected = work / "rejected"
        result = subprocess.run([*command, "--stage-dir", str(rejected), *options],
                                capture_output=True, text=True)
        assert result.returncode and diagnostic in result.stderr and not rejected.exists(), result.stderr
        assert not (parent / "utility-ran").exists()

    reject("Unsupported non-link build dependency")
    reject("Prebuilt header must already exist", "--prebuilt-header", "generate-definitions=include/missing.h")
    (parent / "unrelated.h").write_text("#define UNUSED 1\n")
    reject("Prebuilt header must remain in an evaluated include directory",
           "--prebuilt-header", "generate-definitions=unrelated.h")
    reject("Duplicate prebuilt header", *opt_in, *opt_in)
    build_file.write_text(recipe + "add_custom_target(other-utility)\nadd_dependencies(fixture-core other-utility)\n")
    reject("Unsupported non-link build dependency", *opt_in)
    build_file.write_text(recipe.replace("add_dependencies(fixture-core generate-definitions)", ""))
    reject("no verified order-only dependency", *opt_in)
    build_file.write_text(recipe.replace(
        "add_custom_target(generate-definitions ALL",
        "add_custom_target(other-generator ALL").replace(
        "add_dependencies(fixture-core generate-definitions)",
        "add_library(generate-definitions STATIC other.c)\n"
        "add_dependencies(fixture-core generate-definitions)"))
    (parent / "other.c").write_text("int other(void) { return 0; }\n")
    reject("Unsupported non-link build dependency", *opt_in)
    build_file.write_text(recipe)
    staged = work / "staged"
    run(*command, "--stage-dir", str(staged), *opt_in)
    assert not (parent / "utility-ran").exists() and not (staged / "utility-ran").exists()
    assert (staged / "include" / "detail" / "definitions.h").read_bytes() == (headers / "definitions.h").read_bytes()
    (staged / "CMakeLists.txt").unlink()
    consumer = work / "consumer"
    app = consumer / "Sources" / "Smoke"
    app.mkdir(parents=True)
    (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "Fixture", package: "staged")])])
""")
    (app / "main.swift").write_text("import Fixture\nprecondition(answer() == 42)\n")
    shim = work / "bin"
    shim.mkdir()
    (shim / "cmake").write_text("#!/bin/sh\nexit 99\n")
    (shim / "cmake").chmod(0o755)
    env = {**os.environ, "PATH": str(shim) + os.pathsep + os.environ["PATH"]}
    for config in ("debug", "release"):
        run("swift", "run", "--package-path", str(consumer), "-c", config, "Smoke", env=env, timeout=120)
    print("PASS: previously generated header without running its CMake utility", flush=True)


def verify_configured(work):
    source = work / "configured-source"
    (source / "include").mkdir(parents=True)
    (source / "private").mkdir()
    (source / "include/sdk_api.h").write_text("int configured_answer(void);\n")
    (source / "private/configured.h.in").write_text("#define CONFIGURED_ANSWER @ANSWER@\n")
    (source / "fixture.c").write_text("#include <configured.h>\nint configured_answer(void) { return CONFIGURED_ANSWER; }\n")
    (source / "CMakeLists.txt").write_text("""cmake_minimum_required(VERSION 4.5)
project(ConfiguredUtility LANGUAGES C)
set(ANSWER 42)
configure_file(private/configured.h.in "${CMAKE_CURRENT_BINARY_DIR}/private/configured.h" @ONLY)
add_custom_target(generate-definitions COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_CURRENT_SOURCE_DIR}/utility-ran")
add_library(ConfiguredSDK STATIC fixture.c)
target_include_directories(ConfiguredSDK PUBLIC include PRIVATE private "${CMAKE_CURRENT_BINARY_DIR}/private")
add_dependencies(ConfiguredSDK generate-definitions)
""")
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build" / "cmake2spm"))
    base = [converter, source, "ConfiguredSDK", "--headers", "include"]
    generated = "--generated-header=private/configured.h"
    prebuilt = "--prebuilt-header=generate-definitions=private/configured.h"
    for label, options, diagnostic in (
        ("missing-generated", [prebuilt], "Prebuilt header must already exist"),
        ("missing-utility", [generated], "Unsupported non-link build dependency"),
        ("unproven-destination", [generated, "--prebuilt-header=generate-definitions=private/missing.h"], "Prebuilt header must already exist"),
    ):
        destination = work / f"configured-rejected-{label}"
        result = subprocess.run([*base, *options, "--stage-dir", destination], text=True, capture_output=True)
        assert result.returncode != 0 and diagnostic in result.stderr and not destination.exists(), result.stderr
    staged = work / "configured-staged"
    preview = run(*base, generated, prebuilt, "--print-manifest", stdout=subprocess.PIPE).stdout
    run(*base, generated, prebuilt, "--stage-dir", staged)
    assert (staged / "Package.swift").read_text() == preview
    assert (staged / "private/configured.h").read_text() == "#define CONFIGURED_ANSWER 42\n"
    assert not (source / "private/configured.h").exists()
    assert not (source / "utility-ran").exists() and not (staged / "utility-ran").exists()
    # The actual CMake compile group need not include the mirrored source
    # directory if it directly includes the original configure directory.
    cmakelists = source / "CMakeLists.txt"
    recipe = cmakelists.read_text()
    cmakelists.write_text(recipe.replace('PUBLIC include PRIVATE private ', 'PUBLIC include PRIVATE '))
    build_only = work / "configured-build-only"
    run(*base, generated, prebuilt, "--stage-dir", build_only)
    assert (build_only / "Package.swift").read_text() == preview
    assert (build_only / "private/configured.h").read_bytes() == (staged / "private/configured.h").read_bytes()
    bad_alias = work / "configured-unrelated-alias"
    result = subprocess.run([*base, "--generated-header=private/configured.h=other/configured.h",
                             "--prebuilt-header=generate-definitions=other/configured.h", "--stage-dir", bad_alias],
                            text=True, capture_output=True)
    assert result.returncode and "Prebuilt header must remain in an evaluated include directory" in result.stderr and not bad_alias.exists(), result.stderr
    (staged / "CMakeLists.txt").unlink()
    (build_only / "CMakeLists.txt").unlink()
    consumer = work / "configured-consumer"
    app = consumer / "Sources/Smoke"
    app.mkdir(parents=True)
    (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../configured-staged")],
    targets: [.executableTarget(name: "Smoke", dependencies: [.product(name: "ConfiguredSDK", package: "configured-staged")])])
""")
    (app / "main.swift").write_text("import ConfiguredSDK\nprecondition(configured_answer() == 42)\n")
    shim = work / "configured-bin"
    shim.mkdir()
    (shim / "cmake").write_text("#!/bin/sh\nexit 99\n")
    (shim / "cmake").chmod(0o755)
    env = {**os.environ, "PATH": str(shim) + os.pathsep + os.environ["PATH"]}
    for config in ("debug", "release"):
        run("swift", "run", "--package-path", consumer, "-c", config, "Smoke", env=env, timeout=120)
    (consumer / "Package.swift").write_text((consumer / "Package.swift").read_text().replace("configured-staged", "configured-build-only"))
    for config in ("debug", "release"):
        run("swift", "run", "--package-path", consumer, "-c", config, "Smoke", env=env, timeout=120)
    print("PASS: explicitly staged configure-generated header replaces its proven order-only utility without execution", flush=True)
    print("PASS: build-only configured include preserves the exact mirrored prebuilt header", flush=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="cmake2spm-prebuilt-") as scratch:
        verify(Path(scratch).resolve())
        verify_configured(Path(scratch).resolve())
