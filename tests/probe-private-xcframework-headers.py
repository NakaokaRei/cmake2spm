"""Check SwiftPM itself, independently of the converter, for private C++ binary headers."""
import json
from pathlib import Path
import platform
import plistlib
import shutil
import subprocess
import tempfile

def run(*cmd, **kwargs):
    return subprocess.run(cmd, check=True, text=True, timeout=180, **kwargs)

def put(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")

def artifact(work, pkg, with_module_map, native):
    src = work / "fixture.cpp"
    obj = work / "fixture.o"
    archive = work / "libVendorFixture.a"
    headers = work / "Headers"
    include = headers / "VendorFixture" / "fixture.hpp"
    put(include, "namespace fixture { int value(); }\n")
    put(src, "namespace fixture { int value() { return 42; } }\n")
    if with_module_map:
        put(headers / "module.modulemap",
            'module VendorFixture { requires cplusplus header "VendorFixture/fixture.hpp" export * }\n')
    out = pkg / "VendorFixture.xcframework"
    if native:
        run("xcrun", "--sdk", "macosx", "clang++", "-arch", "arm64",
            "-mmacosx-version-min=13.0", "-c", str(src), "-o", str(obj))
        run("xcrun", "ar", "rcs", str(archive), str(obj))
        run("xcodebuild", "-create-xcframework", "-library", str(archive),
            "-headers", str(headers), "-output", str(out))
    else:
        run("clang++", "-target", "arm64-apple-macos13", "-c", str(src), "-o", str(obj))
        run("llvm-ar", "rcs", str(archive), str(obj))
        slice_dir = out / "macos-arm64"
        slice_dir.mkdir(parents=True)
        shutil.copyfile(archive, slice_dir / archive.name)
        shutil.copytree(headers, slice_dir / "Headers")
        (out / "Info.plist").write_bytes(plistlib.dumps({
            "CFBundlePackageType": "XFWK", "XCFrameworkFormatVersion": "1.0",
            "AvailableLibraries": [{
                "LibraryIdentifier": "macos-arm64", "LibraryPath": archive.name,
                "HeadersPath": "Headers", "SupportedArchitectures": ["arm64"],
                "SupportedPlatform": "macos",
            }],
        }))
    assert bool(list(out.rglob("module.modulemap"))) == with_module_map

def verify(work, with_module_map, native):
    pkg = work / "sdk"
    src = pkg / "Sources" / "SDK"
    put(pkg / "Package.swift", """// swift-tools-version: 5.9
import PackageDescription
let package = Package(
    name: "FixtureSDK", platforms: [.macOS("13.0")],
    products: [.library(name: "SDK", targets: ["SDK"])],
    targets: [
        .binaryTarget(name: "VendorFixture", path: "VendorFixture.xcframework"),
        .target(name: "SDK", dependencies: ["VendorFixture"], publicHeadersPath: "include")
    ],
    cxxLanguageStandard: .cxx17
)
""")
    put(src / "include" / "SDK.h", """#ifdef __cplusplus
extern "C" {
#endif
int sdk_answer(void);
#ifdef __cplusplus
}
#endif
""")
    put(src / "sdk.cpp", """#include "SDK.h"
#include <VendorFixture/fixture.hpp>
int sdk_answer(void) { return fixture::value(); }
""")
    artifact(work, pkg, with_module_map, native)
    consumer = work / "consumer"
    put(consumer / "Package.swift", """// swift-tools-version: 5.9
import PackageDescription
let package = Package(
    name: "Smoke", platforms: [.macOS("13.0")],
    dependencies: [.package(path: "../sdk")],
    targets: [.executableTarget(name: "Smoke", dependencies: [.product(name: "SDK", package: "sdk")])]
)
""")
    put(consumer / "Sources" / "Smoke" / "main.swift", "import SDK\nprecondition(sdk_answer() == 42)\n")
    for package in (pkg, consumer):
        parsed = json.loads(run("swift", "package", "--package-path", str(package), "dump-package",
                                capture_output=True).stdout)
        assert parsed["targets"]
    if native:
        for config in ("debug", "release"):
            run("swift", "run", "--package-path", str(consumer), "-c", config, "Smoke")
            print(f"PASS: private C++ binary header consumed by SwiftPM (module_map={with_module_map}, {config})")
    else:
        print(f"PASS: Mach-O archive and manifests staged (module_map={with_module_map}); no native linkage checked")

if __name__ == "__main__":
    native = platform.system() == "Darwin"
    if native and platform.machine() != "arm64":
        raise RuntimeError("This fixture requires native Apple Silicon")
    with tempfile.TemporaryDirectory(prefix="cmake2spm-binary-header-probe-") as tmp:
        for option in (True, False):
            work = Path(tmp) / ("control" if option else "no-map")
            work.mkdir()
            verify(work, option, native)
