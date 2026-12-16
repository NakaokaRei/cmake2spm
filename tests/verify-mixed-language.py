"""Convert a mixed C/C++ target and exercise its C API from a separate Swift package."""
import os
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
CONVERTER = ROOT / "build/cmake2spm"


def write(root, relative, text):
    path = root / relative
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")
    return path


def verify(work, exported=False):
    source = work / "source"
    write(source, "CMakeLists.txt", """cmake_minimum_required(VERSION 4.2)
project(Mixed LANGUAGES C CXX)
add_library(Mixed STATIC core.c facade.cpp)
set_target_properties(Mixed PROPERTIES C_STANDARD 11 C_EXTENSIONS OFF CXX_STANDARD 17 CXX_EXTENSIONS OFF)
target_include_directories(Mixed PUBLIC include)
target_compile_definitions(Mixed PRIVATE SHARED_VALUE=41)
if(PER_LANGUAGE_DEFINITION)
    target_compile_definitions(Mixed PRIVATE $<$<COMPILE_LANGUAGE:CXX>:ONLY_CXX=1>)
endif()
if(PER_LANGUAGE_INCLUDE)
    target_include_directories(Mixed PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/private>)
endif()
""")
    write(source, "include/Mixed.h", """#ifdef __cplusplus
extern "C" {
#endif
int answer(void);
#ifdef __cplusplus
}
#endif
""")
    write(source, "private/helper.h", "/* Include-path rejection control. */\n")
    write(source, "core.c", """_Static_assert(__STDC_VERSION__ == 201112L, "C11 required");
int core(void) { return SHARED_VALUE; }
""")
    write(source, "facade.cpp", """#include "Mixed.h"
extern "C" int core(void);
static_assert(__cplusplus == 201703L && SHARED_VALUE == 41, "C++17 and shared macro required");
extern "C" int answer(void) { return core() + 1; }
""")
    if exported:
        write(source, "include/internal.hpp", "#include <type_traits>\nstruct CxxOnly {};\n")
        facade = source / "facade.cpp"
        facade.write_text('#include "internal.hpp"\n' + facade.read_text(encoding="utf-8"), encoding="utf-8")
    staged = work / "MixedPackage"
    header_flags = ["--export-header", "include/Mixed.h=Mixed.h"] if exported else ["--headers", "include"]
    command = [CONVERTER, source, "Mixed", *header_flags]
    subprocess.run([*command, "--stage-dir", staged], check=True)
    (staged / "CMakeLists.txt").unlink()
    manifest = (staged / "Package.swift").read_text(encoding="utf-8")
    required = ('sources: ["core.c", "facade.cpp"]', 'cLanguageStandard: .c11',
                'cxxLanguageStandard: .cxx17', '.define("SHARED_VALUE", to: "41")')
    if any(fragment not in manifest for fragment in required):
        raise RuntimeError("Missing mixed-language settings in the generated manifest")

    if exported:
        public = staged / "SwiftPMHeaders/Mixed"
        if [path.name for path in public.iterdir()] != ["Mixed.h"]:
            raise RuntimeError("Only the requested C facade may be exported")

    consumer = work / "consumer"
    write(consumer, "Package.swift", """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../MixedPackage")], targets: [
    .executableTarget(name: "Check", dependencies: [.product(name: "Mixed", package: "MixedPackage")])
])
""")
    write(consumer, "Sources/Check/main.swift", "import Mixed\nprecondition(answer() == 42)\n")
    blocker = write(work, "no-cmake/cmake", "#!/bin/sh\nexit 97\n")
    blocker.chmod(0o755)
    env = dict(os.environ, PATH=f"{blocker.parent}{os.pathsep}{os.environ['PATH']}")
    for mode in ("debug", "release"):
        subprocess.run(["swift", "run", "--package-path", consumer, "-c", mode, "Check"],
                       env=env, cwd=work, check=True)
    for flag in ("PER_LANGUAGE_DEFINITION", "PER_LANGUAGE_INCLUDE"):
        rejected = subprocess.run([*command, "--print-manifest", f"-D{flag}=ON"], capture_output=True, text=True)
        if (not rejected.returncode or rejected.stdout or
                "SwiftPM cannot preserve different compile definitions or include paths" not in rejected.stderr):
            raise RuntimeError(f"Expected rejection of {flag}: {rejected.stderr}")
    if exported:
        print("PASS: C facade exported from a mixed C/C++ target without exposing private C++ headers")
    else:
        print("PASS: one C11/C++17 static target in Debug and Release; rejects per-language settings")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="cmake2spm-mixed-language-") as tmp:
        verify(Path(tmp) / "directory")
        verify(Path(tmp) / "exported", exported=True)
