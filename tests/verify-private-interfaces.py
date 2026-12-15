"""Exercise PRIVATE header-only INTERFACE links and reject lossy translations."""

import os
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
CONVERTER = Path(os.environ.get("CMAKE2SPM_TEST_CONVERTER", ROOT / "build/cmake2spm")).resolve()

CMAKE = """\
cmake_minimum_required(VERSION 4.2)
project(InterfaceProbe LANGUAGES CXX)
add_library(headers_bottom INTERFACE)
target_include_directories(headers_bottom INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/detail")
target_compile_definitions(headers_bottom INTERFACE HEADER_BIAS=2)
add_library(headers_top INTERFACE)
target_link_libraries(headers_top INTERFACE headers_bottom)
add_library(Probe STATIC src/probe.cpp)
target_include_directories(Probe PUBLIC include)
target_link_libraries(Probe PRIVATE headers_top)
set_target_properties(Probe PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
"""

REJECTED = {
    "public": (
        CMAKE.replace("Probe PRIVATE headers_top", "Probe PUBLIC headers_top"),
        "Only PRIVATE header-only INTERFACE",
    ),
    "archive": (
        CMAKE + "add_library(backing STATIC src/probe.cpp)\n"
        "target_link_libraries(headers_bottom INTERFACE backing)\n",
        "must not link a compiled target",
    ),
    "link-option": (
        CMAKE + 'target_link_options(headers_bottom INTERFACE "LINKER:-test-option")\n',
        "not proven header-only",
    ),
    "link-directory": (
        CMAKE + 'target_link_directories(headers_bottom INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/detail")\n',
        "not proven header-only",
    ),
    "interface-source": (
        CMAKE + 'target_sources(headers_bottom INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/detail/value.hpp")\n',
        "not proven header-only",
    ),
    "deferred-option": (
        CMAKE + "function(add_late_option)\n"
        '  target_link_options(headers_bottom INTERFACE "$<$<CONFIG:Release>:LINKER:-test-option>")\n'
        "endfunction()\ncmake_language(DEFER CALL add_late_option)\n",
        "not proven header-only",
    ),
}


def write(root, path, contents):
    out = root / path
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(contents, encoding="utf-8")
    return out


def fixture(root, cmake=CMAKE):
    write(root, "CMakeLists.txt", cmake)
    write(root, "detail/value.hpp", "inline constexpr int base = 40;\n")
    write(
        root,
        "include/probe.h",
        '#ifdef __cplusplus\nextern "C" {\n#endif\n'
        'int interface_answer(void);\n#ifdef __cplusplus\n}\n#endif\n',
    )
    write(
        root,
        "src/probe.cpp",
        '#include "probe.h"\n#include "value.hpp"\n'
        "int interface_answer(void) { return base + HEADER_BIAS; }\n",
    )
    return [str(CONVERTER), str(root), "Probe", "--headers", "include",
            "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_CXX_FLAGS_RELEASE="]


def reject(command, diagnostic):
    result = subprocess.run(
        [*command, "--print-manifest"], capture_output=True, text=True, check=False
    )
    if not result.returncode or result.stdout or diagnostic not in result.stderr:
        raise RuntimeError(f"Expected rejection: {diagnostic}\n{result.stdout}\n{result.stderr}")


def main():
    with tempfile.TemporaryDirectory(prefix="cmake2spm-private-interface-") as tmp:
        work = Path(tmp)
        staged = work / "ProbePackage"
        command = fixture(staged)
        reject(command, "not an in-tree build target")
        reject([*command, "--private-interfaces",
                "-DCMAKE_PROJECT_TOP_LEVEL_INCLUDES:FILEPATH=other.cmake"], "cannot replace")
        subprocess.run([*command, "--private-interfaces"], check=True)
        manifest = (staged / "Package.swift").read_text(encoding="utf-8")
        for setting in ('.headerSearchPath("detail")', '.define("HEADER_BIAS", to: "2")'):
            if setting not in manifest:
                raise RuntimeError(f"Missing evaluated setting: {setting}")
        if "headers_bottom" in manifest or "headers_top" in manifest:
            raise RuntimeError("Header-only CMake targets must not become SwiftPM targets.")
        (staged / "CMakeLists.txt").unlink()

        consumer = work / "Consumer"
        write(
            consumer, "Package.swift",
            '// swift-tools-version: 6.0\nimport PackageDescription\n'
            'let package = Package(name: "Smoke", dependencies: [.package(path: "../ProbePackage")],\n'
            '    targets: [.executableTarget(name: "Smoke", dependencies: [\n'
            '        .product(name: "Probe", package: "ProbePackage")])])\n',
        )
        write(
            consumer, "Sources/Smoke/main.swift",
            'import Probe\nprecondition(interface_answer() == 42)\n',
        )
        denied = write(work, "no-cmake/cmake", "#!/bin/sh\nexit 97\n")
        denied.chmod(0o755)
        env = dict(os.environ)
        env["PATH"] = f"{denied.parent}{os.pathsep}{env['PATH']}"
        for config in ("debug", "release"):
            subprocess.run(
                ["swift", "run", "--package-path", str(consumer), "-c", config, "Smoke"],
                env=env, check=True,
            )
        for name, (cmake, diagnostic) in REJECTED.items():
            reject([*fixture(work / name, cmake), "--private-interfaces"], diagnostic)
        print("PASS: private header-only INTERFACE chain, Debug/Release and rejection controls")


if __name__ == "__main__":
    main()
