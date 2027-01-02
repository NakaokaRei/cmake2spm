"""Check automatic C++ module-map generation for a private named Apple archive."""
import os
from pathlib import Path
import platform
import plistlib
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
EXAMPLE = ROOT / "examples/87-cxx-inferred-archive"
BIN = ROOT / "build/cmake2spm"
MODULE = "pugixml"
MAP = 'module pugixml {\n  requires cplusplus\n  header "pugiconfig.hpp"\n  header "pugixml.hpp"\n  export *\n}\n'


def run(*args, env=None, capture=False):
    return subprocess.run(args, text=True, check=True, env=env,
                          stdout=subprocess.PIPE if capture else None).stdout



def normalized_xcframework_plist(data):
    # Xcode can emit AvailableLibraries in either order. The identifier
    # selects the slice, so compare every field by identifier, not position.
    metadata = plistlib.loads(data)
    libraries = metadata["AvailableLibraries"]
    identifiers = [item["LibraryIdentifier"] for item in libraries]
    assert len(identifiers) == len(set(identifiers)), identifiers
    metadata["AvailableLibraries"] = sorted(libraries, key=lambda item: item["LibraryIdentifier"])
    return metadata


def verify_plist_comparison():
    device = {"LibraryIdentifier": "ios-arm64", "SupportedPlatform": "ios"}
    simulator = {"LibraryIdentifier": "ios-arm64-simulator", "SupportedPlatform": "ios",
                 "SupportedPlatformVariant": "simulator"}
    first = plistlib.dumps({"AvailableLibraries": [device, simulator], "XCFrameworkFormatVersion": "1.0"})
    second = plistlib.dumps({"AvailableLibraries": [simulator, device], "XCFrameworkFormatVersion": "1.0"})
    assert normalized_xcframework_plist(first) == normalized_xcframework_plist(second)
    changed = {**simulator, "SupportedPlatformVariant": "unexpected"}
    third = plistlib.dumps({"AvailableLibraries": [changed, device], "XCFrameworkFormatVersion": "1.0"})
    assert normalized_xcframework_plist(first) != normalized_xcframework_plist(third)


def prepare_fixture(project, work):
    # Synthetic Mach-O on Linux verifies against CMake metadata and the
    # actual platform load command before Xcode would create the XCFramework.
    # Real bytes and consumer linkage are verified on Apple Silicon.
    if platform.system() == "Darwin":
        run("python3", EXAMPLE / "prepare.py", project)
        return
    headers = project / "Vendor/include"
    headers.mkdir(parents=True)
    (headers / "pugiconfig.hpp").write_text("#pragma once\n")
    (headers / "pugixml.hpp").write_text("#pragma once\n#include \"pugiconfig.hpp\"\n")
    out = project / "Vendor/lib/macosx"
    out.mkdir(parents=True)
    source = work / "fake.cpp"
    source.write_text("int sample() { return 42; }\n")
    obj = work / "fake.o"
    run("clang++", "-target", "arm64-apple-macos11.0", "-c", source, "-o", obj)
    run("ar", "rcS", out / "libpugixml.a", obj)


def main():
    verify_plist_comparison()
    with tempfile.TemporaryDirectory(prefix="cmake2spm-cxx-inferred-archive-") as folder:
        work = Path(folder).resolve()
        project = work / "input"
        shutil.copytree(EXAMPLE / "SDK", project)
        prepare_fixture(project, work)
        headers = project / "Vendor/include"
        assert not (headers / "module.modulemap").exists()
        env = {**os.environ, "CMAKE_GENERATOR": os.environ.get("CMAKE_GENERATOR", "Ninja")}
        common = [BIN, project, "PugiArchive", "--headers", "include", "--auto-xcframework",
                  "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_CXX_FLAGS_RELEASE="]
        mac_args = [*common, "-DCMAKE_OSX_ARCHITECTURES=arm64", "-DCMAKE_OSX_DEPLOYMENT_TARGET=11.0"]
        if platform.system() == "Linux":
            result = subprocess.run([*mac_args, "--print-manifest"], env=env,
                                    text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            assert result.returncode and "XCFramework creation requires macOS with Xcode." in result.stdout, result.stdout
            assert not (project / "SwiftPMBinaryArtifacts").exists()
            directory_args = [*mac_args, "-DPUGI_FIND_LIBRARY=ON", "--print-manifest"]
            result = subprocess.run(directory_args, env=env, text=True,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            assert result.returncode and "XCFramework creation requires macOS with Xcode." in result.stdout, result.stdout
            extra = headers / "implementation.cpp"
            extra.write_text("int hidden;\n")
            try:
                result = subprocess.run(directory_args, env=env, text=True,
                                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
                assert result.returncode and "inferred include directory must contain only" in result.stdout, result.stdout
            finally:
                extra.unlink()
            print("PASS: C++ find_library UNKNOWN archive with complete header tree reaches Xcode guard on Linux", flush=True)
            # A C++ header set alone is not sufficient for mixed C/C++ compile
            # groups; the converter must refuse instead of generating a map.
            cmake = project / "CMakeLists.txt"
            cmake.write_text(cmake.read_text().replace("LANGUAGES CXX", "LANGUAGES C CXX") +
                             "\ntarget_sources(PugiArchive PRIVATE mixed.c)\n")
            (project / "mixed.c").write_text("int mixed(void) { return 0; }\n")
            result = subprocess.run([*mac_args, "--print-manifest"], env=env,
                                    text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            assert result.returncode and "exclusively C++ consumer" in result.stdout, result.stdout
            print("PASS: Apple C++ inferred archive module-map provenance before Xcode on Linux", flush=True)
            return
        shim = work / "blocked/cmake"
        shim.parent.mkdir()
        shim.write_text("#!/bin/sh\nexit 97\n")
        shim.chmod(0o755)
        blocked_env = {**env, "PATH": str(shim.parent) + os.pathsep + env["PATH"]}
        for variant, args, sdks in (
            ("macos", mac_args, ("macosx",)),
            ("ios", [*common, "--ios-device-and-simulator", "-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0"],
             ("iphoneos", "iphonesimulator")),
        ):
            dest = work / variant
            dest.mkdir()
            stage = dest / "staged"
            run(*args, "--stage-dir", stage, env=env)
            snapshot = EXAMPLE / "variants" / variant
            assert (stage / "Package.swift").read_bytes() == (snapshot / "Package.swift").read_bytes()
            manifest = (stage / "Package.swift").read_text()
            for sdk in sdks:
                preview = mac_args if sdk == "macosx" else [
                    *common, "-DCMAKE_SYSTEM_NAME=iOS", "-DCMAKE_OSX_ARCHITECTURES=arm64",
                    "-DCMAKE_OSX_DEPLOYMENT_TARGET=16.0", f"-DCMAKE_OSX_SYSROOT={sdk}"]
                assert run(*preview, "--print-manifest", env=env, capture=True) == manifest
            assert '.binaryTarget(name: "pugixml", path: "SwiftPMBinaryArtifacts/pugixml.xcframework")' in manifest
            assert 'dependencies: ["pugixml"]' in manifest and 'cxxLanguageStandard: .cxx17' in manifest
            assert str(work) not in manifest and "Vendor/include" not in manifest
            framework = stage / "SwiftPMBinaryArtifacts/pugixml.xcframework"
            slices = plistlib.loads((framework / "Info.plist").read_bytes())["AvailableLibraries"]
            assert len(slices) == len(sdks)
            for item in slices:
                if variant == "macos":
                    assert item["SupportedPlatform"] == "macos"
                    sdk = "macosx"
                else:
                    assert item["SupportedPlatform"] == "ios"
                    sdk = "iphonesimulator" if item.get("SupportedPlatformVariant") == "simulator" else "iphoneos"
                assert item["SupportedArchitectures"] == ["arm64"]
                path = framework / item["LibraryIdentifier"]
                assert (path / item["LibraryPath"]).read_bytes() == (project / "Vendor/lib" / sdk / "libpugixml.a").read_bytes()
                public = path / item["HeadersPath"]
                assert (public / "module.modulemap").read_text() == MAP
                assert (public / "module.modulemap").read_bytes() == (snapshot / "module.modulemap").read_bytes()
                assert {p.name for p in public.iterdir()} == {"pugiconfig.hpp", "pugixml.hpp", "module.modulemap"}
                for header in headers.iterdir():
                    assert (public / header.name).read_bytes() == header.read_bytes()
            assert not (headers / "module.modulemap").exists()
            assert (stage / "LICENSE.pugixml").read_bytes() == (project / "LICENSE.pugixml").read_bytes()
            # Exercise a real CMake Find-module shape without a FILE_SET or
            # a user-supplied module map. Equivalent staging must be proven
            # before reusing the following independent client verification.
            alternate = dest / "find-library"
            run(*args, "-DPUGI_FIND_LIBRARY=ON", "--stage-dir", alternate, env=env)
            original_files = {p.relative_to(stage) for p in stage.rglob("*") if p.is_file()}
            alternate_files = {p.relative_to(alternate) for p in alternate.rglob("*") if p.is_file()}
            assert original_files == alternate_files, (original_files - alternate_files, alternate_files - original_files)
            for path in sorted(original_files):
                actual, expected = alternate / path, stage / path
                if path.name == "Info.plist":
                    actual_metadata = normalized_xcframework_plist(actual.read_bytes())
                    expected_metadata = normalized_xcframework_plist(expected.read_bytes())
                    assert actual_metadata == expected_metadata, (path, actual_metadata, expected_metadata)
                else:
                    assert actual.read_bytes() == expected.read_bytes(), path
            shutil.rmtree(stage)
            alternate.rename(stage)
            print(f"PASS: pugixml C++ find_library UNKNOWN archive produces identical {variant} package", flush=True)
            shutil.rmtree(stage / "Vendor")
            (stage / "CMakeLists.txt").unlink()
            consumer = dest / "Consumer"
            shutil.copytree(EXAMPLE / "Consumer", consumer)
            for sdk in sdks:
                for mode in ("debug", "release"):
                    for executable in ("CppSmoke", "SwiftSmoke"):
                        if sdk == "macosx":
                            run("swift", "run", "--package-path", consumer, "-c", mode, executable, env=blocked_env)
                        else:
                            sdk_path = run("xcrun", "--sdk", sdk, "--show-sdk-path", capture=True).strip()
                            triple = "arm64-apple-ios16.0" + ("-simulator" if sdk == "iphonesimulator" else "")
                            command = ["swift", "build", "--package-path", consumer, "--scratch-path", dest / sdk,
                                       "-c", mode, "--sdk", sdk_path, "--triple", triple, "--product", executable]
                            run(*command, env=blocked_env)
                            output = Path(run(*command, "--show-bin-path", env=blocked_env, capture=True).strip()) / executable
                            assert output.is_file() and output.read_bytes()[:4] == b"\xcf\xfa\xed\xfe"
            print(f"PASS: pugixml C++ bare archive module map and independent {variant} Debug and Release consumers", flush=True)


if __name__ == "__main__":
    main()
