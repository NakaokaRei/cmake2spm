"""Check inferred raw archives alongside unchanged existing static XCFrameworks."""
import base64
import json
import os
from pathlib import Path
import platform
import plistlib
import runpy
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
EXAMPLE = ROOT / "examples/87-cxx-inferred-archive"
BIN = ROOT / "build/cmake2spm"
PRIOR = runpy.run_path(str(ROOT / "tests/verify-cxx-inferred-archive.py"))
MAP = 'module XXHash {\n  header "xxhash.h"\n  export *\n}\n'
SLICES = {"macosx": "macos-arm64", "iphoneos": "ios-arm64", "iphonesimulator": "ios-arm64-simulator"}


def run(*args, **kwargs):
    return subprocess.run(args, check=True, text=True, **kwargs).stdout


def prepare(project, work):
    if platform.system() == "Darwin":
        run("python3", EXAMPLE / "variants/mixed-existing/prepare.py", project)
        return
    PRIOR["prepare_fixture"](project, work)
    root = project / "Vendor/XXHash.xcframework"
    slice_dir = root / "macos-arm64"
    headers = slice_dir / "Headers"
    headers.mkdir(parents=True)
    (headers / "xxhash.h").write_text("unsigned int XXH32(const void *, unsigned long, unsigned int);\n")
    (headers / "module.modulemap").write_text(MAP)
    src = work / "synthetic.c"
    src.write_text("int hash_value(void) { return 21; }\n")
    obj = work / "synthetic.o"
    run("clang", "-target", "arm64-apple-macos11.0", "-c", src, "-o", obj)
    run("ar", "rcs", slice_dir / "libxxhash.a", obj)
    (root / "Info.plist").write_bytes(plistlib.dumps({"XCFrameworkFormatVersion": "1.0",
        "AvailableLibraries": [{"LibraryIdentifier": "macos-arm64", "LibraryPath": "libxxhash.a",
            "HeadersPath": "Headers", "SupportedArchitectures": ["arm64"], "SupportedPlatform": "macos"}]}))


def files(root):
    return {p.relative_to(root): p.read_bytes() for p in root.rglob("*") if p.is_file()}


def main():
    with tempfile.TemporaryDirectory(prefix="cmake2spm-mixed-static-bundles-") as folder:
        work = Path(folder).resolve()
        project = work / "input"
        shutil.copytree(EXAMPLE / "SDK", project)
        prepare(project, work)
        before = files(project)
        env = {**os.environ, "CMAKE_GENERATOR": os.environ.get("CMAKE_GENERATOR", "Ninja")}
        common = [BIN, project, "PugiArchive", "--headers", "include", "--auto-xcframework",
                  "-DPUGI_FIND_LIBRARY=ON", "-DPUGI_MIXED_EXISTING=ON",
                  "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_CXX_FLAGS_RELEASE=", "-DCMAKE_OSX_ARCHITECTURES=arm64"]
        command = [*common, "--macos-minimum", "11.0", "-DCMAKE_OSX_DEPLOYMENT_TARGET=11.0"]
        def reject(args, diagnostic=None):
            dest = work / "rejected"
            result = subprocess.run([*args, "--stage-dir", dest], text=True, env=env,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            assert result.returncode and not dest.exists(), result.stdout
            if diagnostic:
                assert diagnostic in result.stdout, result.stdout

        if platform.system() == "Linux":
            reject(command, "XCFramework creation requires macOS with Xcode.")
            print("PASS: mixed raw static archives and existing XCFrameworks reach Xcode guard on Linux", flush=True)
        else:
            blocked = work / "blocked"
            blocked.mkdir()
            (blocked / "cmake").write_text("#!/bin/sh\nexit 97\n")
            (blocked / "cmake").chmod(0o755)
            blocked_env = {**env, "PATH": str(blocked) + os.pathsep + env["PATH"]}
            snapshots = {}
            for sdk in SLICES:
                args = command if sdk == "macosx" else [*common, "-DCMAKE_SYSTEM_NAME=iOS",
                    "-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0", f"-DCMAKE_OSX_SYSROOT={sdk}"]
                dest = work / sdk
                dest.mkdir()
                stage = dest / "staged"
                run(*args, "--stage-dir", stage, env=env)
                manifest = (stage / "Package.swift").read_bytes()
                assert manifest.count(b".binaryTarget(") == 2
                assert b'path: "Vendor/XXHash.xcframework"' in manifest
                assert b'path: "SwiftPMBinaryArtifacts/pugixml.xcframework"' in manifest
                assert files(stage / "Vendor/XXHash.xcframework") == files(project / "Vendor/XXHash.xcframework")
                raw = stage / "SwiftPMBinaryArtifacts/pugixml.xcframework"
                rows = plistlib.loads((raw / "Info.plist").read_bytes())["AvailableLibraries"]
                assert len(rows) == 1 and rows[0]["LibraryIdentifier"] == SLICES[sdk]
                slice_dir = raw / rows[0]["LibraryIdentifier"]
                assert (slice_dir / rows[0]["LibraryPath"]).read_bytes() == (project / "Vendor/lib" / sdk / "libpugixml.a").read_bytes()
                module_map = (slice_dir / rows[0]["HeadersPath"] / "module.modulemap").read_bytes()
                assert module_map.decode() == PRIOR["MAP"]
                for license_name in ("LICENSE.pugixml", "LICENSE.xxhash"):
                    assert (stage / license_name).read_bytes() == (project / license_name).read_bytes()
                payload = {"Package.swift": base64.b64encode(manifest).decode(),
                           "module.modulemap": base64.b64encode(module_map).decode()}
                if sdk == "iphonesimulator":
                    assert payload == snapshots["iphoneos"]
                else:
                    snapshots[sdk] = payload
                    print(f"MIXED_STATIC_BUNDLE_SNAPSHOT_{sdk}: {json.dumps(payload)}", flush=True)
                shutil.rmtree(stage / "Vendor/lib")
                shutil.rmtree(stage / "Vendor/include")
                (stage / "CMakeLists.txt").unlink()
                consumer = dest / "Consumer"
                shutil.copytree(EXAMPLE / "Consumer", consumer)
                for mode in ("debug", "release"):
                    for executable in ("CppSmoke", "SwiftSmoke"):
                        if sdk == "macosx":
                            run("swift", "run", "--package-path", consumer, "-c", mode, executable, env=blocked_env)
                        else:
                            sdk_path = run("xcrun", "--sdk", sdk, "--show-sdk-path", stdout=subprocess.PIPE).strip()
                            triple = "arm64-apple-ios16.0" + ("-simulator" if sdk == "iphonesimulator" else "")
                            build = ["swift", "build", "--package-path", consumer, "--scratch-path", dest / "build",
                                     "-c", mode, "--sdk", sdk_path, "--triple", triple, "--product", executable]
                            run(*build, env=blocked_env)
                            output = Path(run(*build, "--show-bin-path", env=blocked_env, stdout=subprocess.PIPE).strip()) / executable
                            assert output.is_file() and output.read_bytes()[:4] == b"\xcf\xfa\xed\xfe"
                print(f"PASS: pinned pugixml raw archive and existing xxHash XCFramework linked for {sdk} in Debug and Release", flush=True)
        assert files(project) == before
        shadow = project / "Vendor/XXHash.xcframework/macos-arm64/Headers/PUGIXML.HPP"
        shadow.write_text("// shadow\n")
        reject(command, "colliding mixed static binary public header names")
        shadow.unlink()
        cmake = project / "CMakeLists.txt"
        original = cmake.read_text()
        for dependency in ("Vendor::xxHash", "Vendor::pugixml"):
            cmake.write_text(original.replace(f"PRIVATE {dependency}", f"PUBLIC {dependency}"))
            reject(command)
        cmake.write_text(original)
        archive = project / "Vendor/lib/macosx/libpugixml.a"
        saved = archive.read_bytes()
        archive.unlink()
        source, obj = work / "wrong.cpp", work / "wrong.o"
        source.write_text("int sample() { return 2; }\n")
        clang = ["xcrun", "--sdk", "iphoneos", "clang++"] if platform.system() == "Darwin" else ["clang++"]
        run(*clang, "-target", "arm64-apple-ios16.0", "-c", source, "-o", obj)
        run("ar", "rcs", archive, obj)
        reject(command, "Mach-O platform")
        archive.write_bytes(saved)
        assert files(project) == before
        print("PASS: mixed raw static archives and existing XCFrameworks reject conflicting headers, PUBLIC usage and wrong platform", flush=True)


if __name__ == "__main__":
    main()
