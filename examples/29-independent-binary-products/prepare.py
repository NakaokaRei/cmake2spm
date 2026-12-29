"""Build two synthetic vendor archives for the configured native destination."""
import argparse
from pathlib import Path
import platform
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("source", type=Path)
destination = parser.add_mutually_exclusive_group()
destination.add_argument("--sdk", choices=("macosx", "iphoneos", "iphonesimulator"))
destination.add_argument("--ios-pair", action="store_true")
options = parser.parse_args()
source = options.source.resolve()
def prepare(sdk, paired):
    if platform.system() == "Linux" and sdk is None and not paired:
        compiler, ar = ["cc", "-fPIC"], ["ar"]
    elif platform.system() == "Darwin" and platform.machine() == "arm64":
        sdk = sdk or "macosx"
        triple = {"macosx": "arm64-apple-macos11",
                  "iphoneos": "arm64-apple-ios16.0",
                  "iphonesimulator": "arm64-apple-ios16.0-simulator"}[sdk]
        compiler = ["xcrun", "--sdk", sdk, "clang", "-target", triple]
        ar = ["xcrun", "--sdk", sdk, "ar"]
    else:
        raise RuntimeError("Requires native GNU/Linux or Apple Silicon")
    for name in ("number", "bonus"):
        vendor = source / "Vendor" / name
        output = vendor / "lib" / sdk if paired else vendor / "lib"
        output.mkdir(parents=True)
        with tempfile.TemporaryDirectory() as directory:
            obj = Path(directory) / f"{name}.o"
            subprocess.run([*compiler, "-I", vendor / "include", "-c", vendor / f"{name}.c", "-o", obj], check=True)
            subprocess.run([*ar, "rcs", output / f"lib{name}.a", obj], check=True)

if options.ios_pair:
    for sdk in ("iphoneos", "iphonesimulator"):
        prepare(sdk, True)
else:
    prepare(options.sdk, False)
