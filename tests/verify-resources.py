"""Validate staged, explicit runtime resources through an independent Swift consumer."""

import base64
import gzip
import os
import shutil
import sys
from pathlib import Path
import subprocess
import tempfile
from example_snapshots import copy_example_source


ROOT = Path(__file__).resolve().parents[1]
CONVERTER = Path(os.environ.get("CMAKE2SPM_BIN", str(ROOT / "build/cmake2spm")))


def write(root, relative, value):
    path = root / relative
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(value, encoding="utf-8")
    return path


def run_consumer(work, consumer, executable, env, dynamic_product=None):
    unrelated = work / "unrelated"
    unrelated.mkdir(exist_ok=True)
    for config in ("debug", "release"):
        build = ["swift", "build", "--package-path", str(consumer), "-c", config]
        subprocess.run(build, env=env, check=True)
        binary = Path(subprocess.check_output([*build, "--show-bin-path"], env=env, text=True).strip())
        if dynamic_product:
            suffix = ".dylib" if sys.platform == "darwin" else ".so"
            if not (binary / f"lib{dynamic_product}{suffix}").is_file():
                raise RuntimeError(f"Expected the built shared library in {config}.")
        subprocess.run([str(binary / executable)], cwd=unrelated, env=env, check=True)


def check_modular_resource(work, env):
    source = work / "modular-source"
    copy_example_source(ROOT / "examples/02-modular-cpp", source)
    resource = "data/nested/value.txt"
    write(source, resource, "42\n")
    facade = source / "src/facade.cpp"
    with facade.open("a", encoding="utf-8") as f:
        f.write('\n#include <fstream>\nextern "C" int modular_from_file(const char *path) {\n'
                '    int value = -1; std::ifstream input(path);\n'
                '    return input >> value ? value : -1;\n}\n')
    header = source / "include/modular.h"
    with header.open("a", encoding="utf-8") as f:
        f.write('\n#ifdef __cplusplus\nextern "C" {\n#endif\n'
                'int modular_from_file(const char *path);\n#ifdef __cplusplus\n}\n#endif\n')
    cmd = [str(CONVERTER), str(source), "ModularCPP", "--headers", "include", "--resource", resource]
    staged = work / "ModularPackage"
    subprocess.run([*cmd, "--stage-dir", str(staged)], check=True)
    (staged / "CMakeLists.txt").unlink()
    consumer = work / "ModularSmoke"
    write(consumer, "Package.swift",
          '// swift-tools-version: 6.0\nimport PackageDescription\n'
          'let package = Package(name: "ModularSmoke", dependencies: [.package(path: "../ModularPackage")],\n'
          '    targets: [.executableTarget(name: "Check", dependencies: [\n'
          '      .product(name: "ModularCPP", package: "ModularPackage"),\n'
          '      .product(name: "ModularCPPResources", package: "ModularPackage")])])\n')
    write(consumer, "Sources/Check/main.swift",
          'import Foundation\nimport ModularCPP\nimport ModularCPPResources\n'
          'let file = Resources.directory!.appendingPathComponent("data/nested/value.txt")\n'
          'precondition(file.path.withCString { modular_from_file($0) } == 42)\n'
          'precondition(modular_answer() == 42)\n')
    run_consumer(work, consumer, "Check", env)

    cmake = source / "CMakeLists.txt"
    cmake.write_text(cmake.read_text(encoding="utf-8").replace("math-engine", "ModularCppResources"),
                     encoding="utf-8")
    result = subprocess.run([*cmd, "--print-manifest"], capture_output=True, text=True)
    if not result.returncode or result.stdout or "Resource module name collides" not in result.stderr:
        raise RuntimeError(f"Expected case-insensitive module collision:\n{result.stdout}\n{result.stderr}")
    print("PASS: runtime resources and a local C++ static dependency graph")


def main():
    with tempfile.TemporaryDirectory(prefix="cmake2spm-runtime-resource-") as tmp:
        work = Path(tmp)
        source = work / "source"
        write(source, "CMakeLists.txt",
              'cmake_minimum_required(VERSION 4.2)\nproject(CReader LANGUAGES C)\n'
              'add_library(CReader STATIC src/reader.c)\n'
              'target_include_directories(CReader PUBLIC include)\n'
              'configure_file(answer.in "${CMAKE_CURRENT_BINARY_DIR}/configured/nested/value.txt" @ONLY)\n'
              'file(CREATE_LINK "${CMAKE_CURRENT_BINARY_DIR}/configured/nested/value.txt"\n'
              '  "${CMAKE_CURRENT_BINARY_DIR}/linked.txt" SYMBOLIC)\n'
              'add_custom_target(later ALL COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/build-only.txt")\n'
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
        generated = "configured/nested/value.txt"
        write(source, "answer.in", "@ANSWER@\n")
        write(source, first, "42\n")
        write(source, second, "24\n")
        write(source, "tests/fixture.txt", "nobody reads this\n")
        command = [str(CONVERTER), str(source), "CReader", "--headers", "include"]
        configured = ["--configured-resource", generated, "-DANSWER=73"]
        model = "assets/models/model.onnx"
        packed = "assets/models/weights.yml.gz"
        model_bytes = bytes([3, 0, 255, 9])
        packed_bytes = gzip.compress(b"weights: [1, 2, 3]\n", mtime=0)
        write(source, model, "").write_bytes(model_bytes)
        write(source, packed, "").write_bytes(packed_bytes)
        extensions = ["--resource-extension", ".onnx", "--resource-extension", ".gz"]
        resources = ["--resource-dir", "assets", "--resource", second, *configured, *extensions]
        staged = work / "ReaderPackage"
        preview = subprocess.run([*command, *resources, "--print-manifest"],
                                 check=True, capture_output=True, text=True).stdout
        subprocess.run([*command, *resources, "--stage-dir", str(staged)], check=True)
        if (staged / "Package.swift").read_text() != preview:
            raise RuntimeError("Preview must match staged manifest.")
        if (source / "Package.swift").exists() or (source / "SwiftPMResources").exists():
            raise RuntimeError("Original checkout was modified.")
        data = staged / "SwiftPMResources/Data"
        if sorted(path.relative_to(data).as_posix() for path in data.rglob("*.txt")) != [first, generated, second]:
            raise RuntimeError("Only the named resources should be bundled, preserving their paths.")
        if (data / generated).read_bytes() != b"73\n":
            raise RuntimeError("Configure output bytes did not make it into the staged package.")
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
              'precondition(answer("tests/fixture.txt") == -1)\n'
              'precondition(answer("configured/nested/value.txt") == 73)\n'
              f'let model = try Data(contentsOf: data.appendingPathComponent("{model}"))\n'
              f'let packed = try Data(contentsOf: data.appendingPathComponent("{packed}"))\n'
              f'precondition(model.base64EncodedString() == "{base64.b64encode(model_bytes).decode()}")\n'
              f'precondition(packed.base64EncodedString() == "{base64.b64encode(packed_bytes).decode()}")\n')
        denied = write(work, "no-cmake/cmake", "#!/bin/sh\nexit 97\n")
        denied.chmod(0o755)
        env = dict(os.environ, PATH=f"{denied.parent}{os.pathsep}{os.environ['PATH']}")
        run_consumer(work, consumer, "Check", env)

        dynamic_source = work / "shared-source"
        shutil.copytree(source, dynamic_source)
        cmake_file = dynamic_source / "CMakeLists.txt"
        cmake_file.write_text(cmake_file.read_text().replace("CReader STATIC", "CReader SHARED"))
        dynamic_stage = work / "SharedPackage"
        dynamic_command = [str(CONVERTER), str(dynamic_source), "CReader", "--headers", "include", "--omit-flag=-fPIC"]
        subprocess.run([*dynamic_command, *resources, "--stage-dir", str(dynamic_stage)], check=True)
        manifest = (dynamic_stage / "Package.swift").read_text()
        if '.library(name: "CReader", type: .dynamic' not in manifest or '.copy("Data")' not in manifest:
            raise RuntimeError("Expected independent dynamic library and resource products.")
        if (dynamic_stage / "SwiftPMResources/Data" / generated).read_bytes() != b"73\n":
            raise RuntimeError("Configured runtime data missing from the shared library package.")
        (dynamic_stage / "CMakeLists.txt").unlink()
        dynamic_consumer = work / "SharedSmoke"
        shutil.copytree(consumer, dynamic_consumer, ignore=shutil.ignore_patterns(".build"))
        dynamic_manifest = dynamic_consumer / "Package.swift"
        dynamic_manifest.write_text(dynamic_manifest.read_text().replace("ReaderPackage", "SharedPackage"))
        run_consumer(work, dynamic_consumer, "Check", env, dynamic_product="CReader")

        write(dynamic_source, "src/helper.c", "int helper(void) { return 1; }\n")
        with cmake_file.open("a") as cmake:
            cmake.write("\nadd_library(Helper STATIC src/helper.c)\n"
                        "target_link_libraries(CReader PRIVATE Helper)\n")
        linked = subprocess.run([*dynamic_command, *resources, "--print-manifest"], capture_output=True, text=True)
        if not linked.returncode or linked.stdout or "no explicit link dependencies" not in linked.stderr:
            raise RuntimeError(f"Expected shared library link-graph rejection: {linked.stderr}")
        print("PASS: standalone shared library with runtime resources, Debug/Release and rejection control")

        def reject(args, diagnostic):
            result = subprocess.run([*command, *args], capture_output=True, text=True)
            if not result.returncode or result.stdout or diagnostic not in result.stderr:
                raise RuntimeError(f"Expected rejection: {diagnostic}\n{result.stdout}\n{result.stderr}")

        configured_only = subprocess.check_output([*command, *configured, "--print-manifest"], text=True)
        if 'resources: [.copy("Data")]' not in configured_only:
            raise RuntimeError("A configured-only package must contain the resource target.")
        reject(["--configured-resource", generated], "requires a staged local source library")
        reject(["--print-manifest", "--configured-resource", "build-only.txt"], "was not produced")
        reject(["--print-manifest", "--configured-resource", "CMakeCache.txt"], "CMake metadata")
        reject(["--print-manifest", "--configured-resource", "linked.txt"], "was not produced")
        reject(["--print-manifest", "--configured-resource", "../answer.in"], "relative project file")
        reject(["--print-manifest", "--configured-resource", "generated-only.txt"], "was not produced")
        write(source, generated, "91\n")
        reject(["--print-manifest", "--resource", generated, *configured], "Duplicate runtime resource")
        print("PASS: configure-generated runtime resource and build-only rejection")
        reject(["--resource", first], "requires a staged local source library")
        reject(["--print-manifest", "--resource", "generated-only.txt"], "before CMake runs")
        reject(["--print-manifest", "--resource", "../answer.txt"], "relative project file")
        reject(["--print-manifest", "--resource", "src/reader.c"], "Unsupported runtime resource type")
        reject(["--print-manifest", "--resource", model], "Unsupported runtime resource type")
        reject(["--print-manifest", "--resource", packed, "--resource-extension", ".yml.gz"],
               "expects a single extension")
        reject(["--print-manifest", "--resource-extension", ".onnx"], "requires --resource")
        reject(["--print-manifest", "--resource", "CMakeLists.txt"], "CMake metadata")
        reject(["--print-manifest", "--resource", "src/reader.c", "--resource-extension", ".c"],
               "overlaps a compiled source")
        reject(["--print-manifest", "--resource", "include/reader.h", "--resource-extension", ".h"],
               "must not be a header or module map")
        link = source / "assets/models/alias.onnx"
        link.symlink_to("model.onnx")
        reject(["--print-manifest", "--resource", "assets/models/alias.onnx",
                "--resource-extension", ".onnx"], "only copies regular files")
        link.unlink()
        reject(["--print-manifest", "--resource", first, "--resource", first], "Duplicate runtime resource")
        reject(["--print-manifest", "--stage-exclude", "assets", "--resource", first], "before CMake runs")
        reject(["--resource-dir", "assets"], "requires a staged local source library")
        reject(["--print-manifest", "--resource-dir", "../assets"], "relative project subdirectory")
        reject(["--print-manifest", "--resource-dir", "assets/not-here"], "existing non-symlink")
        (source / "empty").mkdir()
        reject(["--print-manifest", "--resource-dir", "empty"], "contains no files")
        reject(["--print-manifest", "--resource-dir", "assets"], "Unsupported runtime resource type")
        reject(["--print-manifest", "--resource-dir", "assets", "--resource", first, *extensions],
               "Duplicate runtime resource")
        reject(["--print-manifest", "--resource-dir", "assets", "--stage-exclude", "assets/models", *extensions],
               "before CMake runs")
        linked_dir = source / "assets/nested-link"
        linked_dir.symlink_to("nested", target_is_directory=True)
        reject(["--print-manifest", "--resource-dir", "assets", *extensions], "only accepts regular files")
        reject(["--print-manifest", "--resource-dir", "assets/nested-link"], "existing non-symlink")
        linked_dir.unlink()
        write(source, "assets/nested/CMakeLists.txt", "# unrelated build metadata\n")
        reject(["--print-manifest", "--resource-dir", "assets", *extensions], "CMake metadata")
        (source / "assets/nested/CMakeLists.txt").unlink()
        print("PASS: directory runtime resources preserve nested paths and reject unsafe inputs")
        # Distinct files whose directory spelling collides after case folding, even on APFS.
        collision = "Assets/other.txt"
        write(source, collision, "9\n")
        reject(["--print-manifest", "--resource", first, "--resource", collision],
               "Case-insensitive resource path collision")
        print("PASS: explicit runtime resources through a separate Swift package in Debug and Release")
        check_modular_resource(work, env)


if __name__ == "__main__":
    main()
