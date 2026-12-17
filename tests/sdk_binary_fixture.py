#!/usr/bin/env python3
"""Build test XCFrameworks from public synthetic sources, never checked-in binaries."""
from pathlib import Path
import platform
import plistlib
import shutil
import subprocess


def run(*args, **kwargs):
    return subprocess.run(args, check=True, text=True, **kwargs)


def bundle(work, parent, name, value):
    scratch = work / name
    headers = scratch / "Headers"
    headers.mkdir(parents=True)
    (headers / f"{name}.h").write_text(
        '#pragma once\n#ifdef __cplusplus\nextern "C" {\n#endif\n'
        f'int {name.lower()}_value(void);\n'
        '#ifdef __cplusplus\n}\n#endif\n')
    (headers / "module.modulemap").write_text(f'module {name} {{ header "{name}.h" export * }}\n')
    source = scratch / "value.c"
    source.write_text(f"int {name.lower()}_value(void) {{ return {value}; }}\n")
    obj = scratch / "value.o"
    archive = scratch / f"lib{name}.a"
    destination = parent / "Vendor" / f"{name}.xcframework"
    if platform.system() == "Darwin":
        run("xcrun", "clang", "-c", str(source), "-o", str(obj))
        run("xcrun", "ar", "rcs", str(archive), str(obj))
        run("xcodebuild", "-create-xcframework", "-library", str(archive), "-headers", str(headers),
            "-output", str(destination))
    else:
        # On Linux, prove conversion and Swift manifest loading with a real Mach-O archive.
        # Linking and running the generated package is verified only on macOS.
        run("clang", "-target", "arm64-apple-macos11", "-c", str(source), "-o", str(obj))
        run("llvm-ar", "rcs", str(archive), str(obj))
        slice_dir = destination / "macos-arm64"
        slice_dir.mkdir(parents=True)
        shutil.copyfile(archive, slice_dir / archive.name)
        shutil.copytree(headers, slice_dir / "Headers")
        (destination / "Info.plist").write_bytes(plistlib.dumps({
            "CFBundlePackageType": "XFWK", "XCFrameworkFormatVersion": "1.0",
            "AvailableLibraries": [{"LibraryIdentifier": "macos-arm64", "LibraryPath": archive.name,
                                    "HeadersPath": "Headers", "SupportedArchitectures": ["arm64"],
                                    "SupportedPlatform": "macos"}],
        }))
    slices = plistlib.loads((destination / "Info.plist").read_bytes())["AvailableLibraries"]
    assert len(slices) == 1
    return destination.relative_to(parent) / slices[0]["LibraryIdentifier"]
