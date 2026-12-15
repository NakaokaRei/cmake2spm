#!/usr/bin/env python3
"""Rebuild a tiny synthetic macOS XCFramework ZIP. Requires clang and llvm-ar."""
from pathlib import Path
import plistlib
import subprocess
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

fixture = Path(__file__).resolve().parent
with tempfile.TemporaryDirectory() as work:
    root = Path(work)
    bundle = root / "RemoteNumber.xcframework"
    for arch in ("arm64", "x86_64"):
        slice_dir = bundle / f"macos-{arch}"
        headers = slice_dir / "Headers"
        headers.mkdir(parents=True)
        (headers / "RemoteNumber.h").write_text("int remotenumber_value(void);\n")
        (headers / "module.modulemap").write_text(
            'module RemoteNumber { header "RemoteNumber.h" export * }\n')
        obj = root / f"{arch}.o"
        subprocess.run(["clang", "-target", f"{arch}-apple-macos11", "-c",
                        str(fixture / "value.c"), "-o", str(obj)], check=True)
        subprocess.run(["llvm-ar", "rcsD", str(slice_dir / "libRemoteNumber.a"), str(obj)], check=True)
    (bundle / "Info.plist").write_bytes(plistlib.dumps({
        "CFBundlePackageType": "XFWK", "XCFrameworkFormatVersion": "1.0",
        "AvailableLibraries": [{"LibraryIdentifier": f"macos-{arch}",
                                "LibraryPath": "libRemoteNumber.a", "HeadersPath": "Headers",
                                "SupportedArchitectures": [arch], "SupportedPlatform": "macos"}
                               for arch in ("arm64", "x86_64")],
    }))
    with ZipFile(fixture / "remote-number.zip", "w") as archive:
        for file in sorted(bundle.rglob("*")):
            if file.is_file():
                info = ZipInfo(file.relative_to(root).as_posix())
                info.create_system = 3
                info.external_attr = 0o100644 << 16
                archive.writestr(info, file.read_bytes(), compress_type=ZIP_DEFLATED)
