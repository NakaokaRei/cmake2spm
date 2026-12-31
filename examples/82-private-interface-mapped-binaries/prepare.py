"""Create two small static XCFrameworks; on Linux prepare Mach-O for manifest inspection."""
import argparse
from pathlib import Path
import platform
import plistlib
import shutil
import subprocess
import tempfile

def prepare(project):
    project = Path(project).resolve()
    for name, value in (("First", 19), ("Second", 20)):
        with tempfile.TemporaryDirectory() as temp:
            work = Path(temp)
            headers = work / "Headers"
            headers.mkdir()
            (headers / f"{name}.h").write_text(f"int {name.lower()}_value(void);\n")
            (headers / "module.modulemap").write_text(f'module {name} {{ header "{name}.h" export * }}\n')
            src = work / "value.c"
            src.write_text(f"int {name.lower()}_value(void) {{ return {value}; }}\n")
            obj = work / "value.o"
            archive = work / f"lib{name}.a"
            destination = project / "Vendor" / f"{name}.xcframework"
            destination.parent.mkdir(exist_ok=True)
            mac = platform.system() == "Darwin"
            clang = ["xcrun", "--sdk", "macosx", "clang"] if mac else ["clang"]
            ar = ["xcrun", "ar"] if mac else ["llvm-ar"]
            subprocess.run([*clang, "-target", "arm64-apple-macos13.0", "-c", src, "-o", obj], check=True)
            subprocess.run([*ar, "rcs", archive, obj], check=True)
            if mac:
                subprocess.run(["xcodebuild", "-create-xcframework", "-library", archive,
                                "-headers", headers, "-output", destination], check=True)
            else:
                slice_dir = destination / "macos-arm64"
                slice_dir.mkdir(parents=True)
                shutil.copyfile(archive, slice_dir / archive.name)
                shutil.copytree(headers, slice_dir / "Headers")
                (destination / "Info.plist").write_bytes(plistlib.dumps({
                    "CFBundlePackageType": "XFWK", "XCFrameworkFormatVersion": "1.0",
                    "AvailableLibraries": [{"LibraryIdentifier": "macos-arm64",
                                            "LibraryPath": archive.name, "HeadersPath": "Headers",
                                            "SupportedArchitectures": ["arm64"], "SupportedPlatform": "macos"}]
                }))

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("project", type=Path)
    prepare(parser.parse_args().project)
