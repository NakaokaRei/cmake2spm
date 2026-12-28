"""Build a synthetic prebuilt vendor archive, outside its public headers."""
import argparse
from pathlib import Path
import platform
import subprocess
import tempfile


def prepare(source):
    vendor = source / "Vendor"
    output = vendor / "lib"
    output.mkdir(exist_ok=True)
    archive = output / "libnumber.a"
    if archive.exists():
        raise RuntimeError(f"Will not overwrite {archive}")
    if platform.system() == "Darwin" and platform.machine() == "arm64":
        compiler = ["clang", "-target", "arm64-apple-macos11"]
    elif platform.system() == "Linux":
        compiler = ["cc", "-fPIC"]
    else:
        raise RuntimeError("This example requires Linux or Apple Silicon")
    with tempfile.TemporaryDirectory() as temporary:
        obj = Path(temporary) / "number.o"
        subprocess.run([*compiler, "-I", vendor / "include", "-c", vendor / "number.c", "-o", obj], check=True)
        subprocess.run(["ar", "rcs", archive, obj], check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    prepare(parser.parse_args().source.resolve())
