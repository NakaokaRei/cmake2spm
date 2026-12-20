"""Exercise a versioned macOS dynamic framework through CMake and SwiftPM."""
import json
import os
from pathlib import Path
import plistlib
import shutil
import subprocess
import tempfile


NAME = "CMakeMacDynamicProbe"
SDK = "macosx"
DEPLOYMENT = "13.0"
PROBE = Path(__file__).resolve().parents[1] / "build/tests/cmake2spm_apple_slice_probe"
BINARY = Path(__file__).resolve().parents[1] / "build/cmake2spm"


def run(*args, env=None):
    command = [str(arg) for arg in args]
    result = subprocess.run(command, env=env, text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT)
    if result.returncode:
        raise RuntimeError(f"{command}\n{result.stdout}")
    return result.stdout


def write(root, relative, content):
    path = root / relative
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content)
    return path


def bundle(work):
    frame = work / (NAME + ".framework")
    version = frame / "Versions/A"
    write(version, f"Headers/{NAME}.h", "int mac_probe_number(void);\n")
    write(version, "Modules/module.modulemap", f'framework module {NAME} {{\n'
          f'  umbrella header "{NAME}.h"\n  export *\n}}\n')
    (version / "Resources").mkdir()
    (version / "Resources/Info.plist").write_bytes(plistlib.dumps({
        "CFBundleIdentifier": "org.example.cmake2spm.mac-dynamic-probe",
        "CFBundleName": NAME, "CFBundleExecutable": NAME, "CFBundlePackageType": "FMWK",
        "CFBundleVersion": "1", "CFBundleShortVersionString": "1.0", "LSMinimumSystemVersion": DEPLOYMENT,
    }))
    (frame / "Versions/Current").symlink_to("A", target_is_directory=True)
    for entry in ("Headers", "Modules", "Resources", NAME):
        (frame / entry).symlink_to(f"Versions/Current/{entry}", target_is_directory=entry != NAME)
    code = write(work, "value.c", "int mac_probe_number(void) { return 42; }\n")
    run("xcrun", "--sdk", SDK, "clang", "-target", f"arm64-apple-macos{DEPLOYMENT}",
        "-isysroot", run("xcrun", "--sdk", SDK, "--show-sdk-path").strip(),
        "-dynamiclib", "-install_name", f"@rpath/{NAME}.framework/Versions/A/{NAME}",
        code, "-o", version / NAME)
    output = work / (NAME + ".xcframework")
    run("xcodebuild", "-create-xcframework", "-framework", frame, "-output", output)
    row, = plistlib.loads((output / "Info.plist").read_bytes())["AvailableLibraries"]
    assert row["SupportedPlatform"] == "macos" and row["SupportedArchitectures"] == ["arm64"], row
    assert row["LibraryPath"] == frame.name, row
    slice_root = output / row["LibraryIdentifier"]
    staged = slice_root / frame.name
    assert (staged / "Versions/Current").readlink() == Path("A")
    assert (staged / NAME).resolve() == staged / "Versions/A" / NAME
    return output, slice_root


def check_converter_verifier(artifact, slice_root):
    selected = run(PROBE, "macos-dynamic", artifact, DEPLOYMENT, NAME).strip()
    assert Path(selected) == slice_root / (NAME + ".framework"), selected
    rejected = subprocess.run([str(PROBE), "macos-dynamic", str(artifact), "12.0", NAME],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    assert rejected.returncode and "platform or deployment target" in rejected.stdout, rejected.stdout
    print("PASS: validates a versioned macOS framework and rejects a higher deployment minimum", flush=True)


def verify_link(exe, framework_search):
    linked = run("xcrun", "--sdk", SDK, "otool", "-L", exe)
    expected = f"@rpath/{NAME}.framework/Versions/A/{NAME}"
    assert any(line.strip().split(" ", 1)[0] == expected for line in linked.splitlines()[1:]), linked
    # Provide the search location explicitly. This checks native loading and the
    # C entry point, not distribution, signing, or embedding into an app.
    run(exe, env={**os.environ, "DYLD_FRAMEWORK_PATH": str(framework_search)})


def check_cmake(work, artifact, slice_root):
    source, build = work / "cmake-src", work / "cmake-build"
    write(source, "CMakeLists.txt", f'''cmake_minimum_required(VERSION 4.5)
project(MacDynamicProbe LANGUAGES C)
add_library(Probe::Dynamic SHARED IMPORTED)
set_target_properties(Probe::Dynamic PROPERTIES IMPORTED_LOCATION "{artifact}")
add_library(Wrapper STATIC wrapper.c)
target_link_libraries(Wrapper PRIVATE Probe::Dynamic)
add_executable(CMakeSmoke main.c)
target_link_libraries(CMakeSmoke PRIVATE Wrapper)
''')
    write(source, "wrapper.c", f"#include <{NAME}/{NAME}.h>\n"
          "int wrapper_value(void) { return mac_probe_number(); }\n")
    write(source, "main.c", "int wrapper_value(void);\n"
          "int main(void) { return wrapper_value() == 42 ? 0 : 1; }\n")
    write(build, ".cmake/api/v1/query/codemodel-v2", "")
    run("cmake", "-S", source, "-B", build, "-G", "Ninja", "-DCMAKE_OSX_ARCHITECTURES=arm64",
        f"-DCMAKE_OSX_DEPLOYMENT_TARGET={DEPLOYMENT}", "-DCMAKE_BUILD_TYPE=Release")
    output = run("cmake", "--build", build, "--verbose")
    assert str(slice_root) in output, output
    reply = build / ".cmake/api/v1/reply"
    model = json.loads(next(reply.glob("codemodel-v2-*.json")).read_text())
    config, = model["configurations"]
    entries = {entry["name"]: json.loads((reply / entry["jsonFile"]).read_text())
               for entry in config["targets"]}
    wrapper = entries["Wrapper"]
    edge, = wrapper["linkLibraries"]
    assert "fromDependency" not in edge and "backtrace" in edge, edge
    ref, = [t for t in config["abstractTargets"] if t["id"] == edge["id"]]
    imported = json.loads((reply / ref["jsonFile"]).read_text())
    assert imported["name"] == "Probe::Dynamic" and imported["type"] == "SHARED_LIBRARY", imported
    print(f"macOS dynamic import artifact: {imported.get('artifacts')!r}; "
          f"owner compile groups: {wrapper['compileGroups']!r}", flush=True)
    record, = entries["CMakeSmoke"]["artifacts"]
    verify_link(build / record["path"], slice_root)
    print("PASS: CMake links and runs with a versioned dynamic macOS XCFramework", flush=True)


def check_swiftpm(work, artifact, slice_root):
    write(work, "Package.swift", f'''// swift-tools-version: 6.2
import PackageDescription
let package = Package(
    name: "MacDynamicProbe",
    platforms: [.macOS("{DEPLOYMENT}")],
    targets: [
        .binaryTarget(name: "{NAME}", path: "{artifact.name}"),
        .executableTarget(name: "Smoke", dependencies: ["{NAME}"]),
    ]
)
''')
    write(work, "Sources/Smoke/main.swift", f"import {NAME}\nprecondition(mac_probe_number() == 42)\n")
    for config in ("debug", "release"):
        command = ["swift", "build", "--package-path", work, "-c", config]
        run(*command)
        exe = Path(run(*command, "--show-bin-path").strip()) / "Smoke"
        verify_link(exe, slice_root)
    print("PASS: SwiftPM links and runs with a versioned dynamic macOS XCFramework in Debug and Release",
          flush=True)


def check_generated_package(work, artifact, slice_root):
    source = work / "generated-input"
    source.mkdir()
    shutil.copytree(artifact, source / artifact.name, symlinks=True)
    write(source, "CMakeLists.txt", f'''cmake_minimum_required(VERSION 4.5)
project(MacDynamicConverted LANGUAGES C)
add_library(Probe::Dynamic SHARED IMPORTED)
set_target_properties(Probe::Dynamic PROPERTIES
    IMPORTED_LOCATION "${{CMAKE_CURRENT_SOURCE_DIR}}/{artifact.name}")
add_library(Wrapper STATIC wrapper.c)
target_include_directories(Wrapper PUBLIC include)
target_link_libraries(Wrapper PRIVATE Probe::Dynamic)
''')
    write(source, "include/Wrapper.h", "int wrapper_value(void);\n")
    write(source, "wrapper.c", f"#include <{NAME}/{NAME}.h>\n"
          "int wrapper_value(void) { return mac_probe_number(); }\n")
    flags = [BINARY, source, "Wrapper", "--headers", "include", "--auto-xcframework",
             "-DCMAKE_OSX_ARCHITECTURES=arm64", f"-DCMAKE_OSX_DEPLOYMENT_TARGET={DEPLOYMENT}"]
    cmake_env = {**os.environ, "CMAKE_GENERATOR": "Ninja"}
    stage = work / "generated"
    run(*flags, "--stage-dir", stage, env=cmake_env)
    manifest = (stage / "Package.swift").read_text()
    assert f'.binaryTarget(name: "{NAME}", path: "{artifact.name}")' in manifest, manifest
    assert "-iframework" not in manifest, manifest
    (stage / "CMakeLists.txt").unlink()
    staged_slice = stage / artifact.name / slice_root.name
    staged_frame = staged_slice / (NAME + ".framework")
    original_frame = slice_root / (NAME + ".framework")
    for name in [NAME, "Headers", "Modules", "Resources", "Versions/Current"]:
        assert (staged_frame / name).readlink() == (original_frame / name).readlink()
    assert (staged_frame / NAME).read_bytes() == (original_frame / NAME).read_bytes()
    consumer = work / "generated-consumer"
    write(consumer, "Package.swift", f'''// swift-tools-version: 6.2
import PackageDescription
let package = Package(
    name: "GeneratedMacConsumer",
    platforms: [.macOS("{DEPLOYMENT}")],
    dependencies: [.package(name: "Generated", path: "{stage}")],
    targets: [.executableTarget(name: "Smoke", dependencies: [
        .product(name: "Wrapper", package: "Generated")
    ])]
)
''')
    write(consumer, "Sources/Smoke/main.swift", "import Wrapper\nprecondition(wrapper_value() == 42)\n")
    for configuration in ("debug", "release"):
        command = ["swift", "build", "--package-path", consumer, "-c", configuration]
        run(*command)
        exe = Path(run(*command, "--show-bin-path").strip()) / "Smoke"
        verify_link(exe, staged_slice)
    cmake = source / "CMakeLists.txt"
    original = cmake.read_text()
    unused = work / "unused-macos-framework"
    cmake.write_text(original.replace("target_link_libraries(Wrapper PRIVATE Probe::Dynamic)", ""))
    failure = subprocess.run([str(x) for x in [*flags, "--stage-dir", unused]], env=cmake_env,
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    assert failure.returncode and "must be used by a directly linked imported SHARED target" in failure.stdout, failure.stdout
    assert not unused.exists(), unused
    cmake.write_text(original)
    # The standalone directory is a harmless fixture outside the source tree.
    decoy = work / "AlternateHeaders"
    decoy.mkdir()
    header_link = source / artifact.name / slice_root.name / (NAME + ".framework") / "Headers"
    header_link.unlink()
    header_link.symlink_to(decoy, target_is_directory=True)
    escaped = work / "escaped-macos-framework"
    failure = subprocess.run([str(x) for x in [*flags, "--stage-dir", escaped]], env=cmake_env,
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    assert failure.returncode and "Unexpected public alias" in failure.stdout, failure.stdout
    assert not escaped.exists(), escaped
    print("PASS: automatic macOS XCFramework reuse rejects unused bundles and nonstandard aliases", flush=True)
    print("PASS: generated SwiftPM package runs with a versioned macOS XCFramework in Debug and Release",
          flush=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="cmake2spm-mac-dynamic-xcframework-") as scratch:
        work = Path(scratch).resolve()
        artifact, slice_root = bundle(work)
        check_converter_verifier(artifact, slice_root)
        check_cmake(work, artifact, slice_root)
        check_swiftpm(work, artifact, slice_root)
        check_generated_package(work, artifact, slice_root)
