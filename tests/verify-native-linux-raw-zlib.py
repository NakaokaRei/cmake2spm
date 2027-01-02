"""Prove an ordinary Linux absolute native zlib link end to end."""
import os
from pathlib import Path
import platform
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
EXAMPLE = ROOT / "examples/90-native-linux-raw-zlib"
BIN = ROOT / "build/cmake2spm"


def run(*args, env=None):
    return subprocess.run(args, env=env, check=True, text=True, timeout=180).stdout


def main():
    if platform.system() != "Linux":
        return
    with tempfile.TemporaryDirectory(prefix="cmake2spm-raw-linux-zlib-") as tmp:
        work = Path(tmp).resolve()
        source = work / "source"
        shutil.copytree(EXAMPLE / "SDK", source, ignore=shutil.ignore_patterns("Package.swift"))
        stage = work / "staged"
        run(BIN, source, "--stage-dir", stage)
        manifest = (stage / "Package.swift").read_bytes()
        assert manifest == (EXAMPLE / "SDK/Package.swift").read_bytes()
        assert manifest.count(b'.linkedLibrary("z", .when(platforms: [.linux]))') == 1
        assert b"/usr/lib" not in manifest
        (stage / "CMakeLists.txt").unlink()
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLE / "Consumer", consumer)
        blocked = work / "blocked"
        blocked.mkdir()
        (blocked / "cmake").write_text("#!/bin/sh\nexit 97\n")
        (blocked / "cmake").chmod(0o755)
        env = {**os.environ, "PATH": str(blocked) + os.pathsep + os.environ["PATH"]}
        for mode in ("debug", "release"):
            for product in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", mode, product, env=env)
        # The same bytes in a nonnative path must not be mapped to -lz.
        cmake = source / "CMakeLists.txt"
        original = cmake.read_text()
        # CMake copies the symlink on some systems; copy the resolved file
        # explicitly instead so the rejection is at link proof rather than
        # staging's symlink policy.
        cmake.write_text(original + '\nfile(REAL_PATH "${zlib_file}" native_file)\n'
                         'configure_file("${native_file}" "${CMAKE_CURRENT_SOURCE_DIR}/libz.so" COPYONLY)\n')
        # First configure a disposable build to prepare the actual copied file.
        run("cmake", "-S", source, "-B", work / "prepare")
        assert (source / "libz.so").is_file() and not (source / "libz.so").is_symlink()
        cmake.write_text(original.replace('"${zlib_file}"', '"${CMAKE_CURRENT_SOURCE_DIR}/libz.so"'))
        rejected = work / "rejected"
        result = subprocess.run([BIN, source, "--stage-dir", rejected],
                                text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=180)
        assert result.returncode and not rejected.exists(), result.stdout
        assert "Unsupported or unverified native Linux zlib link relationship" in result.stdout, result.stdout
        print("PASS: verified native Linux raw zlib path builds independent Swift and C clients and rejects a copied library", flush=True)


if __name__ == "__main__":
    main()
