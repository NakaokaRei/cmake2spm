"""Build the checked-in manifest and prove the resulting tool regenerates it."""

import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
HEADER = "SwiftPMFetchContent/nlohmann_json/single_include/nlohmann/json.hpp"
LICENSE = "SwiftPMFetchContent/nlohmann_json/LICENSE.MIT"
HEADER_SHA256 = "9bea4c8066ef4a1c206b2be5a36302f8926f7fdc6087af5d20b417d0cf103ea6"


def main():
    if hashlib.sha256((ROOT / HEADER).read_bytes()).hexdigest() != HEADER_SHA256:
        raise RuntimeError("Vendored nlohmann/json does not match the pinned header")
    with tempfile.TemporaryDirectory(prefix="cmake2spm-self-host-") as tmp:
        work = Path(tmp)
        source = work / "source"
        source.mkdir()
        for path in ("src", "SwiftPMFetchContent"):
            shutil.copytree(ROOT / path, source / path)
        for path in ("CMakeLists.txt", "Package.swift"):
            shutil.copy2(ROOT / path, source / path)
        blocker = work / "no-cmake"
        blocker.mkdir()
        cmake = blocker / "cmake"
        cmake.write_text("#!/bin/sh\nexit 99\n")
        cmake.chmod(0o755)
        env = {**os.environ, "PATH": str(blocker) + os.pathsep + os.environ["PATH"]}
        config = os.environ.get("CMAKE2SPM_SELF_HOST_CONFIGURATION", "debug")
        swift = ["swift", "build", "--package-path", source, "--scratch-path", work / "build", "-c", config]
        subprocess.run(swift, env=env, check=True, timeout=360)
        bin_path = Path(subprocess.check_output([*swift, "--show-bin-path"], env=env, text=True).strip())
        command = [bin_path / "cmake2spm", source, "cmake2spm", "--executable", "--private-interfaces",
                   "--auto-fetchcontent", "--stage-exclude", "SwiftPMFetchContent",
                   "-DBUILD_TESTING=OFF", "--macos-minimum", "10.15"]
        expected = {path: (source / path).read_bytes() for path in ("Package.swift", HEADER, LICENSE)}
        (source / "Package.swift").unlink()  # Only the temporary copy, never the checked-in manifest.
        regenerated = work / "generated"
        subprocess.run([*command, "--stage-dir", regenerated], check=True, timeout=180)
        for path, contents in expected.items():
            if (regenerated / path).read_bytes() != contents:
                raise RuntimeError(f"{path} differs from the generated package")
        rejected = subprocess.run([*command[:-2], "--macos-minimum", "bad", "--print-manifest"],
                                  capture_output=True, check=False, timeout=15)
        if rejected.returncode == 0 or rejected.stdout or b"Expected --macos-minimum" not in rejected.stderr:
            raise RuntimeError("An invalid --macos-minimum must fail before generation")
        cmake = regenerated / "CMakeLists.txt"
        with cmake.open("a", encoding="utf-8") as file:
            file.write("\nadd_library(unexpected STATIC src/resources.cpp)\n"
                       "target_link_libraries(nlohmann_json INTERFACE unexpected)\n")
        negative = subprocess.run([bin_path / "cmake2spm", regenerated, "cmake2spm", "--executable",
                                   "--private-interfaces", "--fetchcontent-source",
                                   "nlohmann_json=SwiftPMFetchContent/nlohmann_json",
                                   "-DBUILD_TESTING=OFF", "--print-manifest"],
                                  capture_output=True, check=False, timeout=120)
        if negative.returncode == 0 or negative.stdout or b"must not link a compiled target" not in negative.stderr:
            raise RuntimeError(f"Expected compiled dependency rejection: {negative.stderr.decode()}")
        print(f"PASS: cmake2spm built without CMake and regenerated its own manifest ({config})")


if __name__ == "__main__":
    main()
