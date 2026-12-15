"""Validate staged, explicit runtime resources through an independent Swift consumer."""

import os
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
CONVERTER = ROOT / "build/cmake2spm"


def write(root, relative, value):
    path = root / relative
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(value, encoding="utf-8")
    return path


def main():
    with tempfile.TemporaryDirectory(prefix="cmake2spm-runtime-resource-") as tmp:
        work = Path(tmp)
        source = work / "source"
        write(source, "CMakeLists.txt",
              'cmake_minimum_required(VERSION 4.2)\nproject(CReader LANGUAGES C)\n'
              'add_library(CReader STATIC src/reader.c)\n'
              'target_include_directories(CReader PUBLIC include)\n'
              'install(FILES tests/fixture.txt DESTINATION share/test COMPONENT tests)\n'
              'configure_file(tests/fixture.txt "${CMAKE_CURRENT_SOURCE_DIR}/generated-only.txt" COPYONLY)\n')
        write(source, "include/reader.h", "int read_answer(const char *path);\n")
        write(source, "src/reader.c", '#include "reader.h"\n#include <stdio.h>\n'
              'int read_answer(const char *path) {\n'
              '    FILE *f = fopen(path, "r");\n'
              '    if (!f) return -1;\n'
              '    int n; int result = fscanf(f, "%d", &n) == 1 ? n : -2;\n'
              '    fclose(f); return result;\n}\n')
        first = "assets/nested/answer.txt"
        second = "data/nested/answer.txt"
        write(source, first, "42\n")
        write(source, second, "24\n")
        write(source, "tests/fixture.txt", "nobody reads this\n")
        command = [str(CONVERTER), str(source), "CReader", "--headers", "include"]
        resources = ["--resource", first, "--resource", second]
        staged = work / "ReaderPackage"
        preview = subprocess.run([*command, *resources, "--print-manifest"],
                                 check=True, capture_output=True, text=True).stdout
        subprocess.run([*command, *resources, "--stage-dir", str(staged)], check=True)
        if (staged / "Package.swift").read_text() != preview:
            raise RuntimeError("Preview must match staged manifest.")
        if (source / "Package.swift").exists() or (source / "SwiftPMResources").exists():
            raise RuntimeError("Original checkout was modified.")
        data = staged / "SwiftPMResources/Data"
        if sorted(path.relative_to(data).as_posix() for path in data.rglob("*.txt")) != [first, second]:
            raise RuntimeError("Only the named resources should be bundled, preserving their paths.")
        for path in (first, second):
            if (data / path).read_bytes() != (source / path).read_bytes():
                raise RuntimeError(f"Bundled data differs: {path}")
            (staged / path).write_text("999\n", encoding="utf-8")
        (staged / "CMakeLists.txt").unlink()
        consumer = work / "Smoke"
        write(consumer, "Package.swift",
              '// swift-tools-version: 6.0\nimport PackageDescription\n'
              'let package = Package(name: "Smoke", dependencies: [.package(path: "../ReaderPackage")],\n'
              '    targets: [.executableTarget(name: "Check", dependencies: [\n'
              '      .product(name: "CReader", package: "ReaderPackage"),\n'
              '      .product(name: "CReaderResources", package: "ReaderPackage")])])\n')
        write(consumer, "Sources/Check/main.swift",
              'import Foundation\nimport CReader\nimport CReaderResources\n'
              'let data = Resources.directory!\n'
              'func answer(_ name: String) -> Int32 {\n'
              '    data.appendingPathComponent(name).path.withCString { read_answer($0) }\n}\n'
              'precondition(answer("assets/nested/answer.txt") == 42)\n'
              'precondition(answer("data/nested/answer.txt") == 24)\n'
              'precondition(answer("tests/fixture.txt") == -1)\n')
        denied = write(work, "no-cmake/cmake", "#!/bin/sh\nexit 97\n")
        denied.chmod(0o755)
        env = dict(os.environ, PATH=f"{denied.parent}{os.pathsep}{os.environ['PATH']}")
        unrelated = work / "unrelated"
        unrelated.mkdir()
        for config in ("debug", "release"):
            build = ["swift", "build", "--package-path", str(consumer), "-c", config]
            subprocess.run(build, env=env, check=True)
            binary = Path(subprocess.check_output([*build, "--show-bin-path"], env=env, text=True).strip())
            subprocess.run([str(binary / "Check")], cwd=unrelated, env=env, check=True)

        def reject(args, diagnostic):
            result = subprocess.run([*command, *args], capture_output=True, text=True)
            if not result.returncode or result.stdout or diagnostic not in result.stderr:
                raise RuntimeError(f"Expected rejection: {diagnostic}\n{result.stdout}\n{result.stderr}")

        reject(["--resource", first], "requires a staged local source library")
        reject(["--print-manifest", "--resource", "generated-only.txt"], "before CMake runs")
        reject(["--print-manifest", "--resource", "../answer.txt"], "relative project file")
        reject(["--print-manifest", "--resource", "src/reader.c"], "Unsupported runtime resource type")
        reject(["--print-manifest", "--resource", first, "--resource", first], "Duplicate runtime resource")
        reject(["--print-manifest", "--stage-exclude", "assets", "--resource", first], "before CMake runs")
        # Distinct files whose directory spelling collides after case folding, even on APFS.
        collision = "Assets/other.txt"
        write(source, collision, "9\n")
        reject(["--print-manifest", "--resource", first, "--resource", collision],
               "Case-insensitive resource path collision")
        print("PASS: explicit runtime resources through a separate Swift package in Debug and Release")


if __name__ == "__main__":
    main()
