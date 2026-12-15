"""Import a C API whose public header depends on a CMake INTERFACE library."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
CONVERTER = Path(os.environ.get("CMAKE2SPM_TEST_CONVERTER", ROOT / "build/cmake2spm")).resolve()

CMAKE = """\
cmake_minimum_required(VERSION 4.2)
project(PublicProbe LANGUAGES C)
add_library(public_types INTERFACE)
target_include_directories(public_types INTERFACE types)
add_library(PublicProbe STATIC src/probe.c)
target_include_directories(PublicProbe PUBLIC include)
target_link_libraries(PublicProbe PUBLIC public_types)
"""

EXPORTS = (
    "--export-header", "include/probe.h",
    "--export-header", "types/vendor/base.h=vendor/base.h",
    "--export-header", "types/vendor/types.h=vendor/types.h",
)


def write(root, name, contents):
    path = root / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(contents, encoding="utf-8")
    return path


def fixture(root, cmake=CMAKE):
    write(root, "CMakeLists.txt", cmake)
    write(root, "include/probe.h", "#pragma once\n#include <vendor/types.h>\n"
          "ProbeValue interface_answer(void);\n")
    write(root, "types/vendor/base.h", "#pragma once\ntypedef int ProbeInt;\n")
    write(root, "types/vendor/types.h", '#pragma once\n#include "base.h"\n'
          "typedef struct { ProbeInt answer; } ProbeValue;\n")
    write(root, "src/probe.c", '#include "probe.h"\n'
          "ProbeValue interface_answer(void) { return (ProbeValue){42}; }\n")
    return [str(CONVERTER), str(root), "PublicProbe", "--public-interface-headers"]


def reject(command, diagnostic):
    result = subprocess.run([*command, "--print-manifest"], capture_output=True, text=True)
    if not result.returncode or result.stdout or diagnostic not in result.stderr:
        raise RuntimeError(f"Expected rejection: {diagnostic}\n{result.stdout}\n{result.stderr}")


def run_consumer(work, staged):
    consumer = work / f"Consumer-{staged.name}"
    write(consumer, "Package.swift",
          '// swift-tools-version: 6.0\nimport PackageDescription\n'
          'let package = Package(name: "Smoke", dependencies: [.package(path: "../Package")],\n'
          '    targets: [.executableTarget(name: "Smoke", dependencies: [\n'
          '        .product(name: "PublicProbe", package: "Package")])])\n')
    write(consumer, "Sources/Smoke/main.swift",
          "import PublicProbe\nprecondition(interface_answer().answer == 42)\n")
    denied = write(work, "no-cmake/cmake", "#!/bin/sh\nexit 97\n")
    denied.chmod(0o755)
    env = dict(os.environ, PATH=f"{denied.parent}{os.pathsep}{os.environ['PATH']}")
    for config in ("debug", "release"):
        subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", config, "Smoke"],
                       env=env, check=True)


def graph_fixture(root):
    # Four direct dependencies; the first two share public_types in a diamond.
    cmake = CMAKE.replace("target_link_libraries(PublicProbe PUBLIC public_types)\n", "")
    names = ("left", "right", "third", "fourth")
    exports = list(EXPORTS)
    additions = []
    for i, name in enumerate(names):
        additions.extend((
            f"add_library({name}_headers INTERFACE)",
            f"target_include_directories({name}_headers INTERFACE {name})",
        ))
        if i < 2:
            additions.append(f"target_link_libraries({name}_headers INTERFACE public_types)")
        exports.extend(("--export-header", f"{name}/{name}.h"))
    additions.append("target_link_libraries(PublicProbe PUBLIC " +
                     " ".join(f"{name}_headers" for name in names) + ")")
    command = fixture(root, cmake + "\n".join(additions) + "\n")
    for i, name in enumerate(names):
        includes = "#include <vendor/types.h>\n" if i < 2 else ""
        write(root, f"{name}/{name}.h", "#pragma once\n" + includes)
    write(root, "include/probe.h", "#pragma once\n" +
          "".join(f"#include <{name}.h>\n" for name in names) +
          "ProbeValue interface_answer(void);\n")
    return command, exports


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--expect-unsupported", action="store_true",
                        help="Verify the explicit error with CMake 4.2")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="cmake2spm-public-interface-") as tmp:
        work = Path(tmp)
        source = work / "source"
        command = fixture(source)
        if args.expect_unsupported:
            reject([*command, *EXPORTS], "requires CMake 4.5+")
            print("PASS: public header-only INTERFACE rejects an older CMake")
            return
        staged = work / "Package"
        subprocess.run([*command, *EXPORTS, "--stage-dir", str(staged)], check=True)
        if (source / "Package.swift").exists() or (source / "SwiftPMHeaders").exists():
            raise RuntimeError("Conversion must not change the input project.")
        public = staged / "SwiftPMHeaders/PublicProbe"
        for entry in EXPORTS[1::2]:
            original, _, relative = entry.partition("=")
            exported = public / (relative or Path(original).name)
            if exported.read_bytes() != (source / original).read_bytes():
                raise RuntimeError(f"Exported content differs: {exported}")
        manifest = (staged / "Package.swift").read_text(encoding="utf-8")
        if 'publicHeadersPath: "SwiftPMHeaders/PublicProbe"' not in manifest or "public_types" in manifest:
            raise RuntimeError(f"Unexpected SwiftPM target layout:\n{manifest}")
        (staged / "CMakeLists.txt").unlink()

        run_consumer(work, staged)

        reject([*command, *EXPORTS[:2], *EXPORTS[4:]], "original relative path")
        reject([*command, *EXPORTS[:-1], "types/vendor/types.h"], "original relative path")
        macro = fixture(work / "macro", CMAKE +
                        "target_compile_definitions(public_types INTERFACE SDK_FLAG=1)\n")
        reject([*macro, *EXPORTS], "plain static C library")
        compiled = fixture(work / "compiled", CMAKE +
                           "add_library(backing STATIC src/probe.c)\n"
                           "target_link_libraries(public_types INTERFACE backing)\n")
        reject([*compiled, *EXPORTS], "must not link a compiled target")
        overlap = fixture(work / "overlap",
                          CMAKE.replace("public_types INTERFACE types", "public_types INTERFACE include"))
        reject([*overlap, *EXPORTS], "include roots must not overlap")
        extra = fixture(work / "extra", CMAKE +
                        "target_include_directories(PublicProbe PRIVATE private)\n")
        write(work / "extra", "private/probe.h", "#pragma once\n")
        reject([*extra, *EXPORTS], "exactly its public roots")
        reject([*command, *EXPORTS, "-DCMAKE_C_FLAGS=-DPROBE_BUILD=1"], "compile definitions")
        collision = fixture(work / "collision")
        write(work / "collision", "types/Probe.h", "#pragma once\n")
        reject([*collision, *EXPORTS], "Case-insensitive public interface header collision")
        graph = work / "graph"
        graph_command, graph_exports = graph_fixture(graph)
        graph_package = work / "GraphPackage"
        subprocess.run([*graph_command, *graph_exports, "--stage-dir", str(graph_package)], check=True)
        generated = graph_package / "SwiftPMHeaders/PublicProbe"
        headers = sorted(path.relative_to(generated).as_posix() for path in generated.rglob("*.h"))
        if headers != ["fourth.h", "left.h", "probe.h", "right.h", "third.h", "vendor/base.h", "vendor/types.h"]:
            raise RuntimeError(f"Unexpected staged public graph: {headers}")
        (graph_package / "CMakeLists.txt").unlink()
        run_consumer(work, graph_package)

        graph_cmake = graph / "CMakeLists.txt"
        original = graph_cmake.read_text(encoding="utf-8")
        graph_cmake.write_text(original + "target_compile_definitions(public_types INTERFACE SDK_FLAG=1)\n",
                               encoding="utf-8")
        reject([*graph_command, *graph_exports], "plain static C library")
        graph_cmake.write_text(original.replace("PUBLIC left_headers", "PRIVATE left_headers"),
                               encoding="utf-8")
        reject([*graph_command, *graph_exports], "matching direct PUBLIC")
        graph_cmake.write_text(original, encoding="utf-8")
        write(graph, "right/Left.h", "#pragma once\n")
        reject([*graph_command, *graph_exports], "Case-insensitive public interface header collision")
        print("PASS: public INTERFACE graph, four direct dependencies and one shared transitive dependency")
        print("PASS: public header-only INTERFACE exports, Debug/Release and rejection controls")


if __name__ == "__main__":
    main()
