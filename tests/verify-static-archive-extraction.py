#!/usr/bin/env python3
"""Known source/static archive semantics discrepancy; verify binary mitigation, not generic equivalence."""
import argparse
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import tempfile

parser = argparse.ArgumentParser()
ROOT = Path(__file__).resolve().parents[1]
EXAMPLE = ROOT / "examples/91-static-archive-extraction-caveat"

parser.add_argument("converter", type=Path, nargs="?", default=ROOT / "build/cmake2spm")
args = parser.parse_args()
converter = args.converter.resolve()

def load_fixture(name):
    case = name.capitalize()
    native = EXAMPLE / case
    sources = ("CMakeLists.txt", "api.cpp", "registration.cpp", "main.cpp", "include/registry.h") if name == "registry" else (
        "CMakeLists.txt", "api.c", "override.c", "main.c", "include/hooks.h")
    data = {"project/" + rel: (native / rel).read_text() for rel in sources}
    snapshot = "actual-converted.Package.swift" if name == "registry" else "actual.Package.swift"
    data[snapshot] = (native / "Package.swift").read_text()
    for path in (EXAMPLE / "Consumers" / case).iterdir():
        if path.is_file():
            data["templates/" + path.name] = path.read_text()
    return data

fixtures = {name: load_fixture(name) for name in ("registry", "hooks")}


def run(*command, env=None, cwd=None):
    result = subprocess.run(command, env=env, cwd=cwd, text=True, capture_output=True, timeout=180)
    if result.returncode:
        raise RuntimeError(f"{command!r}: {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result.stdout.strip()


def write(path, content):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content)


def consumer(root, manifest, main, swift, executable, environment, expected):
    write(root / "Package.swift", manifest)
    ext = "cpp" if executable == "CppProbe" else "c"
    write(root / "Sources" / executable / f"main.{ext}", main)
    write(root / "Sources/SwiftProbe/main.swift", swift)
    outcomes = []
    for config in ("debug", "release"):
        for product in (executable, "SwiftProbe"):
            value = run("swift", "run", "--package-path", root, "-j", "2", "-c", config, product, env=environment)
            if value != expected:
                raise AssertionError(f"{root.name} {config} {product}: expected {expected!r}, got {value!r}; review documented SwiftPM linker behavior")
            outcomes.append(value)
    return outcomes


def verify(root, name, data, triple):
    native = root / "project"
    for key, val in data.items():
        if key.startswith("project/"):
            write(root / key, val)
    cpp = name == "registry"
    ext = "cpp" if cpp else "c"
    exe = "CppProbe" if cpp else "CProbe"
    binary_module = "Registry" if cpp else "Hooks"
    env = {**os.environ, "CC": shutil.which("clang"), "CXX": shutil.which("clang++"), "CMAKE_GENERATOR": "Ninja"}
    assert env["CC"] and env["CXX"]
    for config in ("Debug", "Release"):
        build = root / f"native-{config}"
        run("cmake", "-S", native, "-B", build, "-G", "Ninja", f"-DCMAKE_BUILD_TYPE={config}", env=env)
        run("cmake", "--build", build, "--parallel", "2", env=env)
        assert run(build / "probe") == "42"
    archive = root / "native-Release" / f"lib{name}.a"
    if cpp:
        whole = root / "native-whole-archive"
        run("cmake", "-S", native, "-B", whole, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", "-DWHOLE=ON", env=env)
        run("cmake", "--build", whole, "--parallel", "2", env=env)
        assert run(whole / "probe") == "73"
    converted = root / "converted"
    run(converter, native, name, "--stage-dir", converted, env=env)
    # The snapshots are actual converter outputs, not hand-written manifests.
    snapshot_key = "actual-converted.Package.swift" if cpp else "actual.Package.swift"
    assert (converted / "Package.swift").read_text() == data[snapshot_key]
    headers = root / "binary-headers"
    shutil.copytree(native / "include", headers)
    write(headers / "module.modulemap", data["templates/binary.modulemap"])
    binary = root / "binary-package"
    binary.mkdir()
    bundle = binary / f"{binary_module}.artifactbundle"
    run(converter, "artifactbundle", "--create", bundle, triple, archive, headers, "1.0.0", env=env)
    assert (bundle / "library.a").read_bytes() == archive.read_bytes()
    write(binary / "Package.swift", data["templates/Binary.Package.swift"])
    marker = root / "unexpected-cmake"
    blocked = root / "blocked"
    write(blocked / "cmake", '#!/bin/sh\ntouch "$CMAKE2SPM_UNEXPECTED_CMAKE"\nexit 97\n')
    (blocked / "cmake").chmod(0o755)
    cache = root / "cache"
    home = root / "home"
    cache.mkdir(); home.mkdir()
    no_cmake = {**env, "PATH": str(blocked) + os.pathsep + env["PATH"],
                "HOME": str(home), "XDG_CACHE_HOME": str(cache),
                "CMAKE2SPM_UNEXPECTED_CMAKE": str(marker),
                "CLANG_MODULE_CACHE_PATH": str(cache / "clang"),
                "SWIFTPM_MODULECACHE_OVERRIDE": str(cache / "swift")}
    main = data[f"project/main.{ext}"]
    # A known differential observation is intentionally pinned. If a new SwiftPM
    # toolchain returns the native result, reassess this documented limitation.
    source_manifest = data["templates/ConvertedConsumer.Package.swift" if cpp else "templates/Consumer.Package.swift"]
    source_swift = data["templates/ConvertedSwiftProbe.swift" if cpp else "templates/SwiftProbe.swift"]
    source = consumer(root/"source-consumer", source_manifest, main, source_swift, exe, no_cmake, "73")
    binary_swift = data["templates/SwiftProbe.swift" if cpp else "templates/BinarySwiftProbe.swift"]
    binary_result = consumer(root/"binary-consumer", data["templates/BinaryConsumer.Package.swift"], main, binary_swift, exe, no_cmake, "42")
    assert not marker.exists()
    print(f"PASS: {name} known source archive extraction difference {source}; binary mitigation {binary_result}", flush=True)


if __name__ == "__main__":
    if platform.system() != "Linux":
        raise SystemExit("Static archive extraction differential is verified only on x86_64 GNU/Linux")
    triple = json.loads(run("swift", "-print-target-info"))["target"]["triple"]
    assert triple == "x86_64-unknown-linux-gnu", f"Archive extraction differential is verified only on x86_64 GNU/Linux; got {triple}"
    with tempfile.TemporaryDirectory(prefix="cmake2spm-extraction-") as work:
        for name, data in fixtures.items():
            root = Path(work).resolve() / name
            root.mkdir()
            verify(root, name, data, triple)
