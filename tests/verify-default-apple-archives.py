"""Exercise only the bare staged invocation for native static Apple archives."""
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
EXAMPLE = ROOT / "examples/88-default-native-apple-archives"
BIN = ROOT / "build/cmake2spm"
PRIOR = runpy.run_path(str(ROOT / "tests/verify-cxx-inferred-archive.py"))


def run(*args, **kwargs):
    return subprocess.run(args, text=True, check=True, **kwargs).stdout


def main():
    with tempfile.TemporaryDirectory(prefix="cmake2spm-default-apple-archives-") as folder:
        work = Path(folder).resolve()
        project = work / "input"
        shutil.copytree(EXAMPLE / "SDK", project)
        PRIOR["prepare_fixture"](project, work)
        before = {p.relative_to(project): p.read_bytes() for p in project.rglob("*") if p.is_file()}
        env = {**os.environ, "CMAKE_GENERATOR": os.environ.get("CMAKE_GENERATOR", "Ninja")}
        def reject():
            target = work / "rejected"
            result = subprocess.run([BIN, project, "--stage-dir", target], env=env,
                                    text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            assert result.returncode and not target.exists(), result.stdout
        if platform.system() != "Darwin":
            reject()
            target = work / "explicit"
            result = subprocess.run([BIN, project, "--auto-xcframework", "--stage-dir", target,
                                     "-DCMAKE_OSX_ARCHITECTURES=arm64", "-DCMAKE_OSX_DEPLOYMENT_TARGET=11.0"],
                                    env=env, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            assert result.returncode and not target.exists() and "XCFramework creation requires macOS with Xcode." in result.stdout, result.stdout
            print("PASS: bare staged invocation does not infer Apple archive packaging on Linux", flush=True)
            return
        stage = work / "staged"
        run(BIN, project, "--stage-dir", stage, env=env)
        manifest = (stage / "Package.swift").read_bytes()
        assert b'.binaryTarget(name: "pugixml"' in manifest
        assert b'.library(name: "PugiArchive"' in manifest and b'.library(name: "Standalone"' in manifest
        explicit = work / "explicit"
        run(BIN, project, "--auto-xcframework", "--stage-dir", explicit, env=env)
        assert (explicit / "Package.swift").read_bytes() == manifest
        artifact = stage / "SwiftPMBinaryArtifacts/pugixml.xcframework"
        metadata = plistlib.loads((artifact / "Info.plist").read_bytes())["AvailableLibraries"]
        assert len(metadata) == 1 and metadata[0]["SupportedPlatform"] == "macos"
        library = artifact / metadata[0]["LibraryIdentifier"]
        assert (library / metadata[0]["LibraryPath"]).read_bytes() == (project / "Vendor/lib/macosx/libpugixml.a").read_bytes()
        map_bytes = (library / metadata[0]["HeadersPath"] / "module.modulemap").read_bytes()
        assert map_bytes.decode() == PRIOR["MAP"]
        assert {p.relative_to(project): p.read_bytes() for p in project.rglob("*") if p.is_file()} == before
        print("DEFAULT_APPLE_ARCHIVE_SNAPSHOT: " + json.dumps({
            "Package.swift": base64.b64encode(manifest).decode(),
            "module.modulemap": base64.b64encode(map_bytes).decode()}), flush=True)
        shutil.rmtree(stage / "Vendor")
        (stage / "CMakeLists.txt").unlink()
        blocked = work / "blocked"
        blocked.mkdir()
        (blocked / "cmake").write_text("#!/bin/sh\nexit 97\n")
        (blocked / "cmake").chmod(0o755)
        env["PATH"] = str(blocked) + os.pathsep + env["PATH"]
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLE / "Consumer", consumer)
        for mode in ("debug", "release"):
            for executable in ("CppSmoke", "SwiftSmoke"):
                run("swift", "run", "--package-path", consumer, "-c", mode, executable, env=env)
        print("PASS: bare staged macOS command packages pinned pugixml and exports both independent products in Debug and Release", flush=True)
        env["PATH"] = os.environ["PATH"]
        cmake = project / "CMakeLists.txt"
        original = cmake.read_text()
        cmake.write_text(original.replace("PRIVATE Vendor::pugixml", "PUBLIC Vendor::pugixml"))
        reject()
        cmake.write_text(original)
        archive = project / "Vendor/lib/macosx/libpugixml.a"
        saved = archive.read_bytes()
        archive.write_bytes((project / "Vendor/lib/iphoneos/libpugixml.a").read_bytes())
        reject()
        archive.write_bytes(saved)
        assert {p.relative_to(project): p.read_bytes() for p in project.rglob("*") if p.is_file()} == before
        print("PASS: bare staged macOS command refuses PUBLIC raw archives and wrong Mach-O platforms", flush=True)


if __name__ == "__main__":
    main()
