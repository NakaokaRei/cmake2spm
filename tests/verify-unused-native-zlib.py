"""An unused native import must not trigger an unnecessary configure replay."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
EXAMPLE = ROOT / "examples/89-unused-native-zlib-import"
BIN = ROOT / "build/cmake2spm"


def run(*args, env=None):
    subprocess.run(args, env=env, check=True, timeout=180)


def main():
    with tempfile.TemporaryDirectory(prefix="cmake2spm-unused-zlib-") as tmp:
        work = Path(tmp).resolve()
        source = work / "source"
        shutil.copytree(EXAMPLE / "SDK", source, ignore=shutil.ignore_patterns("Package.swift"))
        # Real CMake projects can evaluate a different graph when a root
        # project include hook is inserted. No such hook should be used here.
        with (source / "CMakeLists.txt").open("a") as f:
            f.write("\nif(CMAKE_PROJECT_TOP_LEVEL_INCLUDES)\n"
                    "  target_compile_definitions(PlainLibrary PRIVATE UNEXPECTED_HOOK=1)\nendif()\n")
        stage = work / "staged"
        run(BIN, source, "--stage-dir", stage)
        manifest = (stage / "Package.swift").read_bytes()
        assert manifest == (EXAMPLE / "SDK/Package.swift").read_bytes()
        assert b'.linkedLibrary("z")' not in manifest and b"UNEXPECTED_HOOK" not in manifest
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
        print("PASS: unused native zlib import skips replay and builds independent Swift and C consumers", flush=True)


if __name__ == "__main__":
    main()
