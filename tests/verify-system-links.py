"""Exercise supported explicit CMake -l entries from a separate Swift package."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]


def write(root, relative, contents):
    path = root / relative
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(contents, encoding="utf-8")
    return path


def verify(work):
    source = work / "source"
    write(source, "CMakeLists.txt", """cmake_minimum_required(VERSION 4.2)
project(SystemLinks LANGUAGES C)
add_library(SystemLinks STATIC links.c)
target_include_directories(SystemLinks PUBLIC include)
target_link_libraries(SystemLinks PRIVATE -lm m)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(SystemLinks PRIVATE -ldl dl)
endif()
if(UNSUPPORTED_LINK)
    target_link_libraries(SystemLinks PRIVATE -lcmake2spm_unsupported)
endif()
""")
    write(source, "include/SystemLinks.h", "int check_system_links(void);\n")
    write(source, "links.c", """#include <math.h>
#include "SystemLinks.h"
#ifdef __linux__
#include <dlfcn.h>
#endif
int check_system_links(void) {
#ifdef __linux__
    void *handle = dlopen(0, RTLD_LAZY);
    if (!handle || dlclose(handle) != 0) return 0;
#endif
    double (*volatile evaluate)(double) = cos;
    return evaluate(0.0) == 1.0;
}
""")
    staged = work / "SystemLinksPackage"
    command = [ROOT / "build/cmake2spm", source, "SystemLinks", "--headers", "include"]
    subprocess.run([*command, "--stage-dir", staged], check=True)
    (staged / "CMakeLists.txt").unlink()
    manifest = (staged / "Package.swift").read_text(encoding="utf-8")
    if (manifest.count('.linkedLibrary("m")') != 1 or
            manifest.count('.linkedLibrary("dl")') != (1 if sys.platform == "linux" else 0)):
        raise RuntimeError(f"Expected one linker setting per system library: {manifest}")
    rejected = subprocess.run([*command, "--print-manifest", "-DUNSUPPORTED_LINK=ON"],
                              capture_output=True, text=True)
    if (not rejected.returncode or rejected.stdout or
            "Unsupported link relationship" not in rejected.stderr or
            "-lcmake2spm_unsupported" not in rejected.stderr):
        raise RuntimeError(f"Expected rejection of an unknown -l relationship: {rejected.stderr}")

    consumer = work / "consumer"
    write(consumer, "Package.swift", """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../SystemLinksPackage")], targets: [
    .executableTarget(name: "Check", dependencies: [.product(name: "SystemLinks", package: "SystemLinksPackage")])
])
""")
    write(consumer, "Sources/Check/main.swift", "import SystemLinks\nprecondition(check_system_links() == 1)\n")
    blocker = write(work, "no-cmake/cmake", "#!/bin/sh\nexit 97\n")
    blocker.chmod(0o755)
    env = dict(os.environ, PATH=f"{blocker.parent}{os.pathsep}{os.environ['PATH']}")
    for mode in ("debug", "release"):
        subprocess.run(["swift", "run", "--package-path", consumer, "-c", mode, "Check"],
                       env=env, cwd=work, check=True)
    print("PASS: explicit math and Linux dynamic-loader links; rejects unknown -l links")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="cmake2spm-system-links-") as temp:
        verify(Path(temp))
