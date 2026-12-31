"""Verify automatic macOS binary reuse through PUBLIC C++ source dependencies."""
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
EXAMPLE = ROOT / "examples/83-public-binary-source-graph"


def run(*args, **kwargs):
    return subprocess.run(args, check=True, text=True, **kwargs)


def verify(work):
    source, stage = work / "input", work / "staged"
    shutil.copytree(EXAMPLE / "SDK", source)
    (source / "Package.swift").unlink()
    shutil.rmtree(source / "SwiftPMHeaders")
    run("python3", EXAMPLE / "prepare.py", source)
    converter = os.environ.get("CMAKE2SPM_BIN", str(ROOT / "build/cmake2spm"))
    command = [converter, source, "Top", "--headers", "top/include",
               "--export-dependency-headers", "--auto-xcframework",
               "--macos-minimum", "13.0", "-DCMAKE_OSX_ARCHITECTURES=arm64"]
    preview = run(*command, "--print-manifest", stdout=subprocess.PIPE).stdout
    run(*command, "--stage-dir", stage)
    assert preview == (stage / "Package.swift").read_text()
    snapshot = EXAMPLE / "SDK"
    for path in [snapshot / "Package.swift", *sorted((snapshot / "SwiftPMHeaders").rglob("*"))]:
        if path.is_file():
            assert path.read_bytes() == (stage / path.relative_to(snapshot)).read_bytes(), path
    assert not (stage / "SwiftPMBinaryArtifacts").exists()
    assert not (source / "Package.swift").exists()
    assert str(work) not in preview
    model = json.loads(run("swift", "package", "--package-path", stage, "dump-package",
                           stdout=subprocess.PIPE).stdout)
    graph = {t["name"]: (t["type"], [d["byName"][0] for d in t["dependencies"]])
             for t in model["targets"]}
    assert graph == {"Core": ("regular", ["Number"]), "Middle": ("regular", ["Core"]),
                     "Top": ("regular", ["Middle"]), "Number": ("binary", [])}, graph
    vendor = source / "Vendor"
    for path in vendor.rglob("*"):
        if path.is_file():
            assert path.read_bytes() == (stage / path.relative_to(source)).read_bytes(), path
    print("PASS: automatic macOS XCFramework reuse preserves a transitive PUBLIC C++ source graph and snapshots", flush=True)

    output = work / "rejected"
    def reject(diagnostic, options=command):
        result = subprocess.run([*options, "--stage-dir", output], capture_output=True, text=True)
        assert result.returncode and not output.exists() and diagnostic in result.stderr, result.stderr

    module_map = next(vendor.rglob("module.modulemap"))
    saved = module_map.read_bytes()
    module_map.unlink()
    reject("requires the selected archive and a regular module map")
    module_map.write_bytes(saved)

    cmake = source / "CMakeLists.txt"
    recipe = cmake.read_text()
    archive = next(vendor.rglob("libNumber.a"))
    shutil.copyfile(archive, source / "libNumber.a")
    cmake.write_text(recipe.replace("${slices}/libNumber.a", "${CMAKE_CURRENT_SOURCE_DIR}/libNumber.a"))
    reject("requires an existing local macOS XCFramework")
    cmake.write_text(recipe.replace("target_link_libraries(Core PUBLIC Number::Binary)",
                                    "target_link_libraries(Core PRIVATE Number::Binary)\n"
                                    'target_include_directories(Core PUBLIC "${slices}/Headers")'))
    reject("XCFramework headers must come from a proven direct CMake link")
    cmake.write_text(recipe)
    lower_minimum = ["11.0" if item == "13.0" else item for item in command]
    reject("Mach-O deployment target exceeds or does not declare the requested minimum", lower_minimum)
    saved_archive = archive.read_bytes()
    archive.unlink()
    wrong_source = work / "wrong.c"
    wrong_object = work / "wrong.o"
    wrong_source.write_text("int number_value(void) { return 40; }\n")
    clang = ["xcrun", "--sdk", "iphoneos", "clang"] if platform.system() == "Darwin" else ["clang"]
    ar = ["xcrun", "ar"] if platform.system() == "Darwin" else ["llvm-ar"]
    run(*clang, "-target", "arm64-apple-ios16.0", "-c", wrong_source, "-o", wrong_object)
    run(*ar, "rcs", archive, wrong_object)
    reject("Mach-O platform")
    archive.write_bytes(saved_archive)
    print("PASS: automatic macOS PUBLIC binary graph rejects missing module maps, bare archives, unproven headers and incompatible Mach-O members", flush=True)

    if platform.system() == "Darwin":
        (stage / "CMakeLists.txt").unlink()
        client = work / "Consumer"
        shutil.copytree(EXAMPLE / "Consumer", client)
        denied = work / "denied"
        denied.mkdir()
        blocked = denied / "cmake"
        blocked.write_text("#!/bin/sh\nexit 121\n")
        blocked.chmod(0o755)
        env = {**os.environ, "PATH": str(denied) + os.pathsep + os.environ["PATH"]}
        for mode in ("debug", "release"):
            assert run("swift", "run", "--package-path", client, "-c", mode, "Smoke",
                       stdout=subprocess.PIPE, env=env, timeout=180).stdout.strip() == "ok"
        print("PASS: independent Swift C++ consumer of automatic macOS PUBLIC binary graph in Debug and Release", flush=True)


def verify_mixed(work):
    source, stage = work / "input", work / "staged"
    shutil.copytree(EXAMPLE / "SDK", source)
    (source / "Package.swift").unlink()
    shutil.rmtree(source / "SwiftPMHeaders")
    run("python3", EXAMPLE / "prepare.py", source, "--mixed-private")
    converter = os.environ.get("CMAKE2SPM_BIN", str(ROOT / "build/cmake2spm"))
    command = [converter, source, "Top", "--headers", "top/include",
               "--export-dependency-headers", "--forward-private-interfaces", "--auto-xcframework",
               "--macos-minimum", "13.0", "-DCMAKE_OSX_ARCHITECTURES=arm64",
               "-DSAMPLE_MIXED_PRIVATE=ON"]
    preview = run(*command, "--print-manifest", stdout=subprocess.PIPE).stdout
    run(*command, "--stage-dir", stage)
    snapshot = EXAMPLE / "variants/mixed-private"
    assert preview == (stage / "Package.swift").read_text()
    for path in [snapshot / "Package.swift", *sorted((snapshot / "SwiftPMHeaders").rglob("*"))]:
        if path.is_file():
            assert path.read_bytes() == (stage / path.relative_to(snapshot)).read_bytes(), path
    assert not (stage / "SwiftPMBinaryArtifacts").exists()
    model = json.loads(run("swift", "package", "--package-path", stage, "dump-package",
                           stdout=subprocess.PIPE).stdout)
    graph = {t["name"]: (t["type"], [d["byName"][0] for d in t["dependencies"]])
             for t in model["targets"]}
    assert graph == {"Core": ("regular", ["Number"]), "Middle": ("regular", ["Core"]),
                     "Offset": ("regular", []), "Top": ("regular", ["Middle", "Side", "Offset"]),
                     "Number": ("binary", []), "Side": ("binary", [])}, graph
    for path in (source / "Vendor").rglob("*"):
        if path.is_file():
            assert path.read_bytes() == (stage / path.relative_to(source)).read_bytes()
    mapping = work / "map.json"
    mapping.write_text(json.dumps({name + "::Binary": {"binaryTarget": {"path": f"Vendor/{name}.xcframework"}}
                                   for name in ("Number", "Side")}))
    explicit = [arg for arg in command if arg != "--auto-xcframework"] + ["--package-map", mapping]
    assert run(*explicit, "--print-manifest", stdout=subprocess.PIPE).stdout == preview
    print("PASS: combined PUBLIC source graph and nested PRIVATE INTERFACE reuse match explicit binary map and snapshots", flush=True)

    cmake = source / "CMakeLists.txt"
    original = cmake.read_text()
    for recipe, diagnostic in (
        (original.replace("Inner INTERFACE Side::Binary Offset", "Inner INTERFACE Number::Binary Offset"),
         "Conflicting automatic macOS XCFramework imports"),
        (original.replace("Top PRIVATE Implementation", "Top PUBLIC Implementation"),
         "Unsupported PRIVATE INTERFACE static forwarding"),
        (original + '\ntarget_include_directories(Inner INTERFACE top/include)\n',
         "Unsupported PRIVATE INTERFACE static forwarding"),
    ):
        cmake.write_text(recipe)
        rejected = work / "rejected"
        result = subprocess.run([*command, "--stage-dir", rejected], capture_output=True, text=True)
        assert result.returncode and not rejected.exists() and diagnostic in result.stderr, result.stderr
    cmake.write_text(original)
    print("PASS: combined automatic PUBLIC and PRIVATE binary discovery rejects conflicting imports and unsafe wrappers", flush=True)
    if platform.system() == "Darwin":
        (stage / "CMakeLists.txt").unlink()
        client = work / "Consumer"
        shutil.copytree(EXAMPLE / "Consumer", client)
        main = client / "Sources/Smoke/main.swift"
        main.write_text(main.read_text().replace("== 42", "== 64"))
        denied = work / "denied"
        denied.mkdir()
        blocked = denied / "cmake"
        blocked.write_text("#!/bin/sh\nexit 121\n")
        blocked.chmod(0o755)
        env = {**os.environ, "PATH": str(denied) + os.pathsep + os.environ["PATH"]}
        for mode in ("debug", "release"):
            assert run("swift", "run", "--package-path", client, "-c", mode, "Smoke",
                       stdout=subprocess.PIPE, env=env, timeout=180).stdout.strip() == "ok"
        print("PASS: independent Swift C++ consumer of combined automatic PUBLIC and PRIVATE binary graph in Debug and Release", flush=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="cmake2spm-auto-public-binary-") as scratch:
        verify(Path(scratch).resolve() / "public")
        verify_mixed(Path(scratch).resolve() / "mixed")
