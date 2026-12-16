"""Build the checked-in manifest and prove the resulting tool regenerates it."""

import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
HEADER = "vendor/nlohmann-json/include/nlohmann/json.hpp"
HEADER_SHA256 = "9bea4c8066ef4a1c206b2be5a36302f8926f7fdc6087af5d20b417d0cf103ea6"


def main():
    if hashlib.sha256((ROOT / HEADER).read_bytes()).hexdigest() != HEADER_SHA256:
        raise RuntimeError("Vendored nlohmann/json does not match the pinned header")
    with tempfile.TemporaryDirectory(prefix="cmake2spm-self-host-") as tmp:
        work = Path(tmp)
        source = work / "source"
        source.mkdir()
        for path in ("src", "vendor"):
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
        command = [bin_path / "cmake2spm", source, "cmake2spm", "--executable",
                   "--print-manifest", "-DCMAKE2SPM_BOOTSTRAP_VENDORED_JSON=ON"]
        generated = subprocess.check_output([*command, "--macos-minimum", "10.15"], timeout=120)
        without_platform = subprocess.check_output(command, timeout=120)
        if generated.replace(b'    platforms: [.macOS("10.15")],\n', b'', 1) != without_platform:
            raise RuntimeError("--macos-minimum should only set the SwiftPM platform")
        rejected = subprocess.run([*command, "--macos-minimum", "bad"], capture_output=True,
                                  check=False, timeout=15)
        if rejected.returncode == 0 or rejected.stdout or b"Expected --macos-minimum" not in rejected.stderr:
            raise RuntimeError("An invalid --macos-minimum must fail before generation")
        if generated != (source / "Package.swift").read_bytes():
            raise RuntimeError("Package.swift is out of date; regenerate it from CMake")
        print(f"PASS: cmake2spm built without CMake and regenerated its own manifest ({config})")


if __name__ == "__main__":
    main()
