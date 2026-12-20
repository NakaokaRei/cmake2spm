"""Probe an existing dynamic iOS XCFramework without converting it."""
import json
import shutil
from pathlib import Path
import plistlib
import subprocess
import tempfile


DESTINATIONS = (
    ("iphoneos", "arm64-apple-ios15.0", None),
    ("iphonesimulator", "arm64-apple-ios15.0-simulator", "simulator"),
)
NAME = "CMakeDynamicProbe"
BINARY = Path(__file__).resolve().parents[1] / 'build/cmake2spm'


def run(*args):
    command = [str(arg) for arg in args]
    result = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if result.returncode:
        raise RuntimeError(f"{command}\n{result.stdout}")
    return result.stdout


def write(root, relative, payload):
    path = root / relative
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(payload)
    return path


def linked_dependency(sdk, executable):
    linkage = run("xcrun", "--sdk", sdk, "otool", "-L", executable)
    expected = f"@rpath/{NAME}.framework/{NAME}"
    assert any(line.strip().split(" ", 1)[0] == expected for line in linkage.splitlines()[1:]), linkage


def fixture(work):
    inputs = []
    source = write(work, "probe.c", "int probe_number(void) { return 42; }\n")
    for sdk, triple, _ in DESTINATIONS:
        frame = work / sdk / (NAME + ".framework")
        write(frame, f"Headers/{NAME}.h", "int probe_number(void);\n")
        write(frame, "Modules/module.modulemap", f'framework module {NAME} {{\n'
              f'  umbrella header "{NAME}.h"\n  export *\n}}\n')
        (frame / "Info.plist").write_bytes(plistlib.dumps({
            "CFBundleIdentifier": "org.example.cmake2spm.dynamic-probe",
            "CFBundleName": NAME,
            "CFBundleExecutable": NAME,
            "CFBundlePackageType": "FMWK",
            "CFBundleVersion": "1",
            "CFBundleShortVersionString": "1.0",
            "MinimumOSVersion": "15.0",
        }))
        sysroot = run("xcrun", "--sdk", sdk, "--show-sdk-path").strip()
        run("xcrun", "--sdk", sdk, "clang", "-target", triple, "-isysroot", sysroot,
            "-dynamiclib", "-install_name", f"@rpath/{NAME}.framework/{NAME}",
            source, "-o", frame / NAME)
        inputs += ["-framework", frame]
    bundle = work / (NAME + ".xcframework")
    run("xcodebuild", "-create-xcframework", *inputs, "-output", bundle)
    return bundle


def probe_cmake(work, bundle, sdk, variant):
    project = work / "cmake-src"
    write(project, "CMakeLists.txt", f'''cmake_minimum_required(VERSION 4.5)
project(Probe LANGUAGES C)
add_library(Probe::Dynamic SHARED IMPORTED)
set_target_properties(Probe::Dynamic PROPERTIES IMPORTED_LOCATION "{bundle}")
add_library(CMakeWrapper STATIC wrapper.c)
target_link_libraries(CMakeWrapper PRIVATE Probe::Dynamic)
target_include_directories(CMakeWrapper PUBLIC include)
add_executable(CMakeSmoke main.c)
set_target_properties(CMakeSmoke PROPERTIES MACOSX_BUNDLE FALSE)
target_link_libraries(CMakeSmoke PRIVATE CMakeWrapper)
''')
    write(project, 'include/CMakeWrapper.h', 'int checked_probe_number(void);\n')
    write(project, 'wrapper.c', f'#include <{NAME}/{NAME}.h>\n'
          'int checked_probe_number(void) { return probe_number(); }\n')
    write(project, 'main.c', 'int checked_probe_number(void);\n'
          'int main(void) { return checked_probe_number() == 42 ? 0 : 1; }\n')
    out = work / ("cmake-" + sdk)
    write(out, ".cmake/api/v1/query/codemodel-v2", "")
    run("cmake", "-S", project, "-B", out, "-G", "Ninja",
        "-DCMAKE_SYSTEM_NAME=iOS", f"-DCMAKE_OSX_SYSROOT={sdk}",
        "-DCMAKE_OSX_ARCHITECTURES=arm64", "-DCMAKE_OSX_DEPLOYMENT_TARGET=15.0",
        "-DCMAKE_BUILD_TYPE=Release")
    output = run("cmake", "--build", out, "--verbose")
    reply = out / ".cmake/api/v1/reply"
    target = json.loads(next(reply.glob("target-CMakeSmoke-*.json")).read_text())
    model = json.loads(next(reply.glob("codemodel-v2-*.json")).read_text())
    configuration, = model["configurations"]
    wrapper_ref, = [entry for entry in configuration["targets"] if entry["name"] == "CMakeWrapper"]
    wrapper = json.loads((reply / wrapper_ref["jsonFile"]).read_text())
    edge, = wrapper["linkLibraries"]
    assert "fromDependency" not in edge and "backtrace" in edge, edge
    reference, = [entry for entry in configuration["abstractTargets"] if entry["id"] == edge["id"]]
    imported = json.loads((reply / reference["jsonFile"]).read_text())
    assert imported["name"] == "Probe::Dynamic" and imported["imported"], imported
    assert imported["type"] == "SHARED_LIBRARY", imported
    print(f"Static owner dynamic import metadata ({sdk}): artifacts={imported.get('artifacts')!r}; "
          f"owner include paths={wrapper['compileGroups'][0].get('includes', [])!r}; "
          f"owner flags={wrapper['compileGroups'][0].get('compileCommandFragments', [])!r}", flush=True)
    print(f"PASS: CMake exposes the directly linked dynamic import of a static owner for {sdk}", flush=True)
    print(f"CMake File API link fragments ({sdk}): {target['link']['commandFragments']}", flush=True)
    artifact, = target["artifacts"]
    executable = (out / artifact["path"]).resolve()
    assert executable.is_relative_to(out) and executable.is_file(), (target["artifacts"], output)
    linked_dependency(sdk, executable)
    libraries = plistlib.loads((bundle / "Info.plist").read_bytes())["AvailableLibraries"]
    selected, = [row for row in libraries if row["SupportedPlatform"] == "ios"
                 and row.get("SupportedPlatformVariant") == variant
                 and row["SupportedArchitectures"] == ["arm64"]]
    selected_root = bundle / selected["LibraryIdentifier"]
    assert str(selected_root) in output, output
    assert selected["LibraryPath"] == NAME + ".framework", selected
    print(f"PASS: CMake links selected dynamic XCFramework slice for {sdk}", flush=True)
    return project


def probe_swiftpm(work, bundle, sdk, triple):
    write(work, "Package.swift", f'''// swift-tools-version: 6.2
import PackageDescription
let package = Package(
    name: "DynamicProbe",
    platforms: [.iOS(.v15)],
    targets: [
        .binaryTarget(name: "{NAME}", path: "{bundle.name}"),
        .executableTarget(name: "Smoke", dependencies: ["{NAME}"]),
    ]
)
''')
    write(work, "Sources/Smoke/main.swift", f"import {NAME}\nprecondition(probe_number() == 42)\n")
    sysroot = run("xcrun", "--sdk", sdk, "--show-sdk-path").strip()
    for config in ("debug", "release"):
        command = ["swift", "build", "--package-path", work, "--scratch-path",
                   work / (".build-" + sdk), "--sdk", sysroot, "--triple", triple, "-c", config]
        run(*command)
        executable = Path(run(*command, "--show-bin-path").strip()) / "Smoke"
        linked_dependency(sdk, executable)
    print(f"PASS: SwiftPM links dynamic XCFramework for {sdk} in Debug and Release", flush=True)



def probe_generated_package(work, bundle, project, sdk, triple):
    # CMake source and its vendored framework are staged together.
    source = work / ("source-" + sdk)
    shutil.copytree(project, source)
    shutil.copytree(bundle, source / bundle.name)
    cmake = source / "CMakeLists.txt"
    cmake.write_text(cmake.read_text().replace(str(bundle), '${CMAKE_CURRENT_SOURCE_DIR}/' + bundle.name))
    stage = work / ("staged-" + sdk)
    flags = ["env", "CMAKE_GENERATOR=Ninja", BINARY, source, "CMakeWrapper", "--headers", "include", "--auto-xcframework",
             "-DCMAKE_SYSTEM_NAME=iOS", f"-DCMAKE_OSX_SYSROOT={sdk}",
             "-DCMAKE_OSX_ARCHITECTURES=arm64", "-DCMAKE_OSX_DEPLOYMENT_TARGET=15.0"]
    run(*flags, "--stage-dir", stage)
    manifest = (stage / "Package.swift").read_text()
    assert f'.binaryTarget(name: "{NAME}", path: "{bundle.name}")' in manifest, manifest
    assert "-iframework" not in manifest, manifest
    assert (stage / bundle.name / "Info.plist").read_bytes() == (bundle / "Info.plist").read_bytes()
    consumer = work / ("consumer-" + sdk)
    write(consumer, "Package.swift", f'''// swift-tools-version: 6.2
import PackageDescription
let package = Package(
    name: "GeneratedDynamicConsumer", platforms: [.iOS(.v15)],
    dependencies: [.package(name: "Generated", path: "{stage}")],
    targets: [.executableTarget(name: "Smoke", dependencies: [
        .product(name: "CMakeWrapper", package: "Generated")
    ])]
)
''')
    write(consumer, "Sources/Smoke/main.swift", "import CMakeWrapper\nprecondition(checked_probe_number() == 42)\n")
    (stage / "CMakeLists.txt").unlink()
    sysroot = run("xcrun", "--sdk", sdk, "--show-sdk-path").strip()
    for config in ("debug", "release"):
        command = ["swift", "build", "--package-path", consumer, "--sdk", sysroot,
                   "--triple", triple, "-c", config]
        run(*command)
        executable = Path(run(*command, "--show-bin-path").strip()) / "Smoke"
        linked_dependency(sdk, executable)
    print(f"PASS: generated package reuses a private dynamic iOS XCFramework for {sdk} in Debug and Release",
          flush=True)
    if sdk == "iphoneos":
        wrong = work / "wrong-dynamic-slice"
        lib = source / bundle.name
        simulator = lib / "ios-arm64-simulator" / (NAME + ".framework") / NAME
        device = lib / "ios-arm64" / (NAME + ".framework") / NAME
        shutil.copyfile(simulator, device)
        result = subprocess.run([str(x) for x in [*flags, "--stage-dir", wrong]],
                                text=True, capture_output=True)
        assert result.returncode and "platform or deployment target" in result.stderr, result.stderr
        assert not wrong.exists(), wrong
        print("PASS: inferred dynamic iOS XCFramework rejects the wrong Mach-O platform", flush=True)
        shutil.copyfile(bundle / "ios-arm64" / (NAME + ".framework") / NAME, device)
        original = cmake.read_text()

        def reject_mode(label, expected, modified):
            cmake.write_text(modified)
            destination = work / ("rejected-dynamic-" + label)
            result = subprocess.run([str(x) for x in [*flags, "--stage-dir", destination]],
                                    text=True, capture_output=True)
            assert result.returncode and expected in result.stderr, result.stdout + result.stderr
            assert not destination.exists(), destination
            cmake.write_text(original)

        reject_mode("public", "requires one direct PRIVATE iOS framework import",
                    original.replace("CMakeWrapper PRIVATE Probe::Dynamic", "CMakeWrapper PUBLIC Probe::Dynamic"))
        decoy = source / "AlternateFrameworks"
        decoy.mkdir()
        reject_mode("extra-search-path", "Unexpected alternate compiler framework path",
                    original + f'\ntarget_compile_options(CMakeWrapper PRIVATE "-F{decoy}")\n')
        print("PASS: auto dynamic iOS XCFramework rejects PUBLIC imports and alternate framework searches",
              flush=True)



if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="cmake2spm-dynamic-xcframework-") as scratch:
        work = Path(scratch).resolve()
        bundle = fixture(work)
        for sdk, triple, variant in DESTINATIONS:
            project = probe_cmake(work, bundle, sdk, variant)
            probe_swiftpm(work, bundle, sdk, triple)
            probe_generated_package(work, bundle, project, sdk, triple)
