"""Import a C++17 API whose public header includes an INTERFACE dependency."""

import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
CONVERTER = Path(os.environ.get("CMAKE2SPM_TEST_CONVERTER", ROOT / "build/cmake2spm")).resolve()
CMAKE = """\
cmake_minimum_required(VERSION 4.5)
project(PublicCPP LANGUAGES CXX)
add_library(public_types INTERFACE)
target_include_directories(public_types INTERFACE types)
add_library(PublicCPP STATIC src/sdk.cpp)
set_target_properties(PublicCPP PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(PublicCPP PUBLIC include)
target_link_libraries(PublicCPP PUBLIC public_types)
"""
EXPORTS = ("--export-header", "include/sdk.hpp",
           "--export-header", "types/vendor/types.hpp=vendor/types.hpp",
           "--export-header", "types/vendor/base.hpp=vendor/base.hpp")


def write(root, relative, text):
    p = root / relative
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(text, encoding="utf-8")
    return p


def reject(command, expected):
    result = subprocess.run([*command, "--print-manifest"], text=True, capture_output=True, timeout=120)
    if result.returncode == 0 or result.stdout or expected not in result.stderr:
        raise RuntimeError(f"Expected {expected!r}:\n{result.stdout}\n{result.stderr}")


def main():
    with tempfile.TemporaryDirectory(prefix="cmake2spm-public-cxx-") as tmp:
        work = Path(tmp)
        source = work / "source"
        cmake = write(source, "CMakeLists.txt", CMAKE)
        write(source, "include/sdk.hpp", "#pragma once\n#include <vendor/types.hpp>\nConfig sdk_default_config();\n")
        write(source, "types/vendor/types.hpp", '#pragma once\n#include "base.hpp"\nstruct Config { Count answer; };\n')
        write(source, "types/vendor/base.hpp", "#pragma once\nusing Count = int;\n")
        write(source, "src/sdk.cpp", '#include "sdk.hpp"\nConfig sdk_default_config() { return {42}; }\n')
        command = [CONVERTER, source, "PublicCPP", "--public-interface-headers"]
        package = work / "Package"
        subprocess.run([*command, *EXPORTS, "--stage-dir", package], check=True, timeout=120)
        reject([*command, *EXPORTS[:-2]], "original relative path")
        cmake.write_text(CMAKE.replace("CXX_STANDARD 17", "CXX_STANDARD 14"), encoding="utf-8")
        reject([*command, *EXPORTS], "requires ISO C++17")
        cmake.write_text(CMAKE, encoding="utf-8")
        (package / "CMakeLists.txt").unlink()
        for item in EXPORTS[1::2]:
            name, _, dest = item.partition("=")
            assert (package / "SwiftPMHeaders/PublicCPP" / (dest or Path(name).name)).read_bytes() == (source / name).read_bytes()
        consumer = work / "Consumer"
        write(consumer, "Package.swift", """\
// swift-tools-version: 6.0
import PackageDescription
let package = Package(name: "Consumer", dependencies: [.package(path: "../Package")],
    targets: [.executableTarget(name: "App", dependencies: [.product(name: "PublicCPP", package: "Package")],
        swiftSettings: [.interoperabilityMode(.Cxx)])], cxxLanguageStandard: .cxx17)
""")
        write(consumer, "Sources/App/main.swift",
              'import PublicCPP\nlet value: Config = sdk_default_config()\nprecondition(value.answer == 42)\n')
        blocker = write(work, "no-cmake/cmake", "#!/bin/sh\nexit 99\n")
        blocker.chmod(0o755)
        env = {**os.environ, "PATH": str(blocker.parent) + os.pathsep + os.environ["PATH"]}
        for config in ("debug", "release"):
            subprocess.run(["swift", "run", "--package-path", consumer, "-c", config, "App"],
                           env=env, check=True, timeout=180)
        print("PASS: public C++17 INTERFACE exports, Debug/Release and rejection controls")


if __name__ == "__main__":
    main()
