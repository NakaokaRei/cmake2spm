"""Compile synthetic prebuilt archives in a disposable input tree."""
from pathlib import Path
import argparse
import platform
import subprocess
import tempfile


def prepare(source, ios=False):
    host = platform.system()
    if ios:
        if host != "Darwin" or platform.machine() != "arm64":
            raise RuntimeError("Preparing iOS archives requires Apple Silicon and Xcode")
        modes = (("iphoneos", ["xcrun", "--sdk", "iphoneos", "clang", "-target", "arm64-apple-ios16.0"]),
                 ("iphonesimulator", ["xcrun", "--sdk", "iphonesimulator", "clang", "-target", "arm64-apple-ios16.0-simulator"]))
    elif host == "Darwin" and platform.machine() == "arm64":
        modes = (("", ["clang", "-target", "arm64-apple-macos11"]),)
    elif host == "Linux":
        modes = (("", ["cc", "-fPIC"]),)
    else:
        raise RuntimeError("This example requires native Linux or Apple Silicon with Xcode")
    with tempfile.TemporaryDirectory(prefix="cmake2spm-example-archives-") as temporary:
        for name in ("First", "Second"):
            vendor = source / "Vendor" / name
            for mode, compiler in modes:
                output = vendor / mode
                output.mkdir(exist_ok=True)
                archive = output / f"lib{name}.a"
                if archive.exists():
                    raise RuntimeError(f"Will not overwrite {archive}")
                obj = Path(temporary) / f"{name}-{mode}.o"
                subprocess.run([*compiler, "-I", vendor / "headers", "-c", vendor / "value.c",
                                "-o", obj], check=True)
                subprocess.run(["ar", "rcs", archive, obj], check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Copy SDK to this directory first")
    parser.add_argument("--ios", action="store_true", help="Build separate device and Simulator archives")
    args = parser.parse_args()
    prepare(args.source.resolve(), args.ios)
