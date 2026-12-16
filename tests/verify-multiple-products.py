"""Build one generated Swift package exposing several CMake products."""
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
CONVERTER = ROOT / "build/cmake2spm"


def write(root, rel, content):
    path = root / rel
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content, encoding="utf-8")
    return path


def run(*args, cwd=None, env=None):
    result = subprocess.run(args, cwd=cwd, env=env, text=True, capture_output=True)
    if result.returncode:
        raise RuntimeError(f"{args}:\n{result.stdout}\n{result.stderr}")
    return result.stdout


def verify(work):
    source = work / "source"
    write(source, "CMakeLists.txt", """cmake_minimum_required(VERSION 4.2)
project(MultiKit LANGUAGES C)
add_library(Core STATIC core/core.c)
target_include_directories(Core PUBLIC core/include)
add_library(Reader STATIC reader/reader.c)
target_include_directories(Reader PUBLIC reader/include)
target_link_libraries(Reader PRIVATE Core)
add_library(Writer STATIC writer/writer.c)
target_include_directories(Writer PUBLIC writer/include)
target_link_libraries(Writer PRIVATE Core)
add_library(OptionalShared SHARED optional/other.c)
target_include_directories(OptionalShared PUBLIC optional/include)
add_executable(CheckPair tools/main.c)
target_link_libraries(CheckPair PRIVATE Reader)
add_custom_target(Documentation)
if(UNSUPPORTED)
  add_dependencies(Reader Documentation)
endif()
if(COLLISION)
  add_library(core STATIC collision.c)
endif()
""")
    for folder, name, declaration, implementation in [
        ("core", "Core", "int seed(void);", "int seed(void) { return 40; }"),
        ("reader", "Reader", "int read_value(void);",
         '#include <Core.h>\nint read_value(void) { return seed() + 2; }'),
        ("writer", "Writer", "int write_value(void);",
         '#include <Core.h>\nint write_value(void) { return seed() + 3; }'),
        ("optional", "OptionalShared", "int shared_value(void);",
         "int shared_value(void) { return 44; }"),
    ]:
        write(source, f"{folder}/include/{name}.h", declaration + "\n")
        file = "other" if folder == "optional" else folder
        write(source, f"{folder}/{file}.c", f"#include <{name}.h>\n{implementation}\n")
    write(source, "collision.c", "int clash(void) { return 0; }\n")
    write(source, "tools/main.c", '#include <Reader.h>\n#include <stdio.h>\n'
          'int main(void) { printf("%d\\n", read_value()); return 0; }\n')
    staged_subset = work / "Selected"
    staged_all = work / "All"
    for args, staged, products, targets in [
        (("Reader", "Writer"), staged_subset, {"Reader", "Writer"}, {"Core", "Reader", "Writer"}),
        ((), staged_all, {"Core", "Reader", "Writer", "OptionalShared", "CheckPair"},
         {"Core", "Reader", "Writer", "OptionalShared", "CheckPair"}),
    ]:
        flags = () if args else ("--omit-flag=-fPIC",)
        preview = run(CONVERTER, source, *args, *flags, "--print-manifest")
        run(CONVERTER, source, *args, *flags, "--stage-dir", staged)
        assert (staged / "Package.swift").read_text() == preview
        (staged / "CMakeLists.txt").unlink()
        descriptor = json.loads(run("swift", "package", "--package-path", staged, "dump-package"))
        assert descriptor["name"] == "MultiKit", descriptor["name"]
        assert {product["name"] for product in descriptor["products"]} == products
        assert len(descriptor["targets"]) == len(targets)
        assert {target["name"] for target in descriptor["targets"]} == targets
        if not args:
            assert '.library(name: "OptionalShared", type: .dynamic' in preview
            assert '.executable(name: "CheckPair", targets: ["CheckPair"])' in preview
    assert run(CONVERTER, source, "Reader", "Writer", "--print-manifest") == run(
        CONVERTER, source, "Writer", "Reader", "--print-manifest")
    for args, diagnostic in [
        (("Reader", "Reader"), "Duplicate CMake target selection"),
        (("Reader", "Missing"), "Not a project-owned CMake library or executable: Missing"),
        (("Reader", "Documentation"), "Not a project-owned CMake library or executable: Documentation"),
        (("-DUNSUPPORTED=ON",), "Unsupported non-link build dependency"),
        (("-DCOLLISION=ON",), "Invalid or duplicate SwiftPM target name"),
    ]:
        rejected = work / "Rejected"
        result = subprocess.run([CONVERTER, source, *args, "--omit-flag=-fPIC", "--stage-dir", rejected],
                                text=True, capture_output=True)
        assert result.returncode != 0 and diagnostic in result.stderr, result.stderr
        assert not rejected.exists()
    assert not (source / "Package.swift").exists()
    env = dict(os.environ)
    blocked = write(work, "blocked/cmake", "#!/bin/sh\nexit 121\n")
    blocked.chmod(0o755)
    env["PATH"] = str(blocked.parent) + os.pathsep + env["PATH"]
    for staged, uses_shared in [(staged_subset, False), (staged_all, True)]:
        app = work / f"App{staged.name}"
        plist = ['.product(name: "Reader", package: "under-test")',
                 '.product(name: "Writer", package: "under-test")']
        if uses_shared:
            plist.append('.product(name: "OptionalShared", package: "under-test")')
        write(app, "Package.swift", f"""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Probe", dependencies: [.package(name: "under-test", path: "{staged}")],
    targets: [.executableTarget(name: "Probe", dependencies: [{", ".join(plist)}])])
""")
        app_src = "import Reader\nimport Writer\nprecondition(read_value() == 42 && write_value() == 43)\n"
        if uses_shared:
            app_src += "import OptionalShared\nprecondition(shared_value() == 44)\n"
        write(app, "Sources/Probe/main.swift", app_src + 'print("ok")\n')
        for mode in ("debug", "release"):
            assert run("swift", "run", "-c", mode, "Probe", cwd=app, env=env).strip() == "ok"
    for mode in ("debug", "release"):
        assert run("swift", "run", "-c", mode, "CheckPair", cwd=staged_all, env=env).strip() == "42"
    print("PASS: selected and all CMake products share a single generated manifest and build without CMake")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="cmake2spm-multiple-products-") as work:
        verify(Path(work).resolve())
