"""Verify automatic macOS binary reuse through PUBLIC C++ source dependencies."""
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
EXAMPLE = ROOT / "examples/83-public-binary-source-graph"


def run(*args, **kwargs):
    return subprocess.run(args, check=True, text=True, **kwargs)


def verify(work):
    source, stage = work / "input", work / "staged"
    shutil.copytree(EXAMPLE / "SDK", source)
    (source / "Package.swift").unlink()
    shutil.rmtree(source / "SwiftPMHeaders")
    run("python3", EXAMPLE / "prepare.py", source)
    converter = os.environ.get("CMAKE2SPM_BIN", str(ROOT / "build/cmake2spm"))
    command = [converter, source, "Top", "--headers", "top/include",
               "--export-dependency-headers", "--auto-xcframework",
               "--macos-minimum", "13.0", "-DCMAKE_OSX_ARCHITECTURES=arm64"]
    preview = run(*command, "--print-manifest", stdout=subprocess.PIPE).stdout
    run(*command, "--stage-dir", stage)
    assert preview == (stage / "Package.swift").read_text()
    snapshot = EXAMPLE / "SDK"
    for path in [snapshot / "Package.swift", *sorted((snapshot / "SwiftPMHeaders").rglob("*"))]:
        if path.is_file():
            assert path.read_bytes() == (stage / path.relative_to(snapshot)).read_bytes(), path
    assert not (stage / "SwiftPMBinaryArtifacts").exists()
    assert not (source / "Package.swift").exists()
    assert str(work) not in preview
    model = json.loads(run("swift", "package", "--package-path", stage, "dump-package",
                           stdout=subprocess.PIPE).stdout)
    graph = {t["name"]: (t["type"], [d["byName"][0] for d in t["dependencies"]])
             for t in model["targets"]}
    assert graph == {"Core": ("regular", ["Number"]), "Middle": ("regular", ["Core"]),
                     "Top": ("regular", ["Middle"]), "Number": ("binary", [])}, graph
    vendor = source / "Vendor"
    for path in vendor.rglob("*"):
        if path.is_file():
            assert path.read_bytes() == (stage / path.relative_to(source)).read_bytes(), path
    print("PASS: automatic macOS XCFramework reuse preserves a transitive PUBLIC C++ source graph and snapshots", flush=True)

    output = work / "rejected"
    def reject(diagnostic, options=command):
        result = subprocess.run([*options, "--stage-dir", output], capture_output=True, text=True)
        assert result.returncode and not output.exists() and diagnostic in result.stderr, result.stderr

    module_map = next(vendor.rglob("module.modulemap"))
    saved = module_map.read_bytes()
    module_map.unlink()
    reject("requires the selected archive and a regular module map")
    module_map.write_bytes(saved)

    cmake = source / "CMakeLists.txt"
    recipe = cmake.read_text()
    archive = next(vendor.rglob("libNumber.a"))
    shutil.copyfile(archive, source / "libNumber.a")
    cmake.write_text(recipe.replace("${slices}/libNumber.a", "${CMAKE_CURRENT_SOURCE_DIR}/libNumber.a"))
    reject("requires an existing local macOS XCFramework")
    cmake.write_text(recipe.replace("target_link_libraries(Core PUBLIC Number::Binary)",
                                    "target_link_libraries(Core PRIVATE Number::Binary)\n"
                                    'target_include_directories(Core PUBLIC "${slices}/Headers")'))
    reject("XCFramework headers must come from a proven direct CMake link")
    cmake.write_text(recipe)
    lower_minimum = ["11.0" if item == "13.0" else item for item in command]
    reject("Mach-O deployment target exceeds or does not declare the requested minimum", lower_minimum)
    saved_archive = archive.read_bytes()
    archive.unlink()
    wrong_source = work / "wrong.c"
    wrong_object = work / "wrong.o"
    wrong_source.write_text("int number_value(void) { return 40; }\n")
    clang = ["xcrun", "--sdk", "iphoneos", "clang"] if platform.system() == "Darwin" else ["clang"]
    ar = ["xcrun", "ar"] if platform.system() == "Darwin" else ["llvm-ar"]
    run(*clang, "-target", "arm64-apple-ios16.0", "-c", wrong_source, "-o", wrong_object)
    run(*ar, "rcs", archive, wrong_object)
    reject("Mach-O platform")
    archive.write_bytes(saved_archive)
    print("PASS: automatic macOS PUBLIC binary graph rejects missing module maps, bare archives, unproven headers and incompatible Mach-O members", flush=True)

    if platform.system() == "Darwin":
        (stage / "CMakeLists.txt").unlink()
        client = work / "Consumer"
        shutil.copytree(EXAMPLE / "Consumer", client)
        denied = work / "denied"
        denied.mkdir()
        blocked = denied / "cmake"
        blocked.write_text("#!/bin/sh\nexit 121\n")
        blocked.chmod(0o755)
        env = {**os.environ, "PATH": str(denied) + os.pathsep + os.environ["PATH"]}
        for mode in ("debug", "release"):
            assert run("swift", "run", "--package-path", client, "-c", mode, "Smoke",
                       stdout=subprocess.PIPE, env=env, timeout=180).stdout.strip() == "ok"
        print("PASS: independent Swift C++ consumer of automatic macOS PUBLIC binary graph in Debug and Release", flush=True)


def verify_mixed(work):
    source, stage = work / "input", work / "staged"
    shutil.copytree(EXAMPLE / "SDK", source)
    (source / "Package.swift").unlink()
    shutil.rmtree(source / "SwiftPMHeaders")
    run("python3", EXAMPLE / "prepare.py", source, "--mixed-private")
    converter = os.environ.get("CMAKE2SPM_BIN", str(ROOT / "build/cmake2spm"))
    command = [converter, source, "Top", "--headers", "top/include",
               "--export-dependency-headers", "--forward-private-interfaces", "--auto-xcframework",
               "--macos-minimum", "13.0", "-DCMAKE_OSX_ARCHITECTURES=arm64",
               "-DSAMPLE_MIXED_PRIVATE=ON"]
    preview = run(*command, "--print-manifest", stdout=subprocess.PIPE).stdout
    run(*command, "--stage-dir", stage)
    snapshot = EXAMPLE / "variants/mixed-private"
    assert preview == (stage / "Package.swift").read_text()
    for path in [snapshot / "Package.swift", *sorted((snapshot / "SwiftPMHeaders").rglob("*"))]:
        if path.is_file():
            assert path.read_bytes() == (stage / path.relative_to(snapshot)).read_bytes(), path
    assert not (stage / "SwiftPMBinaryArtifacts").exists()
    model = json.loads(run("swift", "package", "--package-path", stage, "dump-package",
                           stdout=subprocess.PIPE).stdout)
    graph = {t["name"]: (t["type"], [d["byName"][0] for d in t["dependencies"]])
             for t in model["targets"]}
    assert graph == {"Core": ("regular", ["Number"]), "Middle": ("regular", ["Core"]),
                     "Offset": ("regular", []), "Top": ("regular", ["Middle", "Side", "Offset"]),
                     "Number": ("binary", []), "Side": ("binary", [])}, graph
    for path in (source / "Vendor").rglob("*"):
        if path.is_file():
            assert path.read_bytes() == (stage / path.relative_to(source)).read_bytes()
    mapping = work / "map.json"
    mapping.write_text(json.dumps({name + "::Binary": {"binaryTarget": {"path": f"Vendor/{name}.xcframework"}}
                                   for name in ("Number", "Side")}))
    explicit = [arg for arg in command if arg != "--auto-xcframework"] + ["--package-map", mapping]
    assert run(*explicit, "--print-manifest", stdout=subprocess.PIPE).stdout == preview
    print("PASS: combined PUBLIC source graph and nested PRIVATE INTERFACE reuse match explicit binary map and snapshots", flush=True)

    cmake = source / "CMakeLists.txt"
    original = cmake.read_text()
    for recipe, diagnostic in (
        (original.replace("Inner INTERFACE Side::Binary Offset", "Inner INTERFACE Number::Binary Offset"),
         "Conflicting automatic macOS XCFramework imports"),
        (original.replace("Top PRIVATE Implementation", "Top PUBLIC Implementation"),
         "Unsupported PRIVATE INTERFACE static forwarding"),
        (original + '\ntarget_include_directories(Inner INTERFACE top/include)\n',
         "Unsupported PRIVATE INTERFACE static forwarding"),
    ):
        cmake.write_text(recipe)
        rejected = work / "rejected"
        result = subprocess.run([*command, "--stage-dir", rejected], capture_output=True, text=True)
        assert result.returncode and not rejected.exists() and diagnostic in result.stderr, result.stderr
    cmake.write_text(original)
    print("PASS: combined automatic PUBLIC and PRIVATE binary discovery rejects conflicting imports and unsafe wrappers", flush=True)
    if platform.system() == "Darwin":
        (stage / "CMakeLists.txt").unlink()
        client = work / "Consumer"
        shutil.copytree(EXAMPLE / "Consumer", client)
        main = client / "Sources/Smoke/main.swift"
        main.write_text(main.read_text().replace("== 42", "== 64"))
        denied = work / "denied"
        denied.mkdir()
        blocked = denied / "cmake"
        blocked.write_text("#!/bin/sh\nexit 121\n")
        blocked.chmod(0o755)
        env = {**os.environ, "PATH": str(denied) + os.pathsep + os.environ["PATH"]}
        for mode in ("debug", "release"):
            assert run("swift", "run", "--package-path", client, "-c", mode, "Smoke",
                       stdout=subprocess.PIPE, env=env, timeout=180).stdout.strip() == "ok"
        print("PASS: independent Swift C++ consumer of combined automatic PUBLIC and PRIVATE binary graph in Debug and Release", flush=True)


def verify_resources(work, *, prebuilt=False, configured=False, automatic=False):
    source, stage = work / "input", work / "staged"
    shutil.copytree(EXAMPLE / "SDK", source)
    (source / "Package.swift").unlink()
    shutil.rmtree(source / "SwiftPMHeaders")
    run("python3", EXAMPLE / "prepare.py", source, "--mixed-private")
    converter = os.environ.get("CMAKE2SPM_BIN", str(ROOT / "build/cmake2spm"))
    command = [converter, source, "Top", "--headers", "top/include",
               "--export-dependency-headers", "--forward-private-interfaces", "--auto-xcframework",
               "--macos-minimum", "13.0", "-DCMAKE_OSX_ARCHITECTURES=arm64",
               "-DSAMPLE_MIXED_PRIVATE=ON", "-DSAMPLE_RESOURCES=ON",
               "--resource-dir", "assets", "--configured-resource", "configured/settings.txt"]
    if prebuilt:
        command += ["-DSAMPLE_PREBUILT_HEADER=ON", "--prebuilt-header",
                    "core-definitions=core/definitions/version.h"]
    if configured:
        assert not prebuilt
        command += ["-DSAMPLE_CONFIGURED_HEADER=ON", "--generated-header", "generated/version.h",
                    "--prebuilt-header", "core-definitions=generated/version.h"]
    if automatic:
        assert not prebuilt and not configured
        command += ["-DSAMPLE_AUTO_CONFIGURED_HEADER=ON"]
    preview = run(*command, "--print-manifest", stdout=subprocess.PIPE).stdout
    run(*command, "--stage-dir", stage)
    snapshot = EXAMPLE / ("variants/mixed-auto-configured-header-resources" if automatic else
                          "variants/mixed-configured-header-resources" if configured else
                          "variants/mixed-prebuilt-resources" if prebuilt else "variants/mixed-resources")
    assert preview == (stage / "Package.swift").read_text()
    for path in sorted(snapshot.rglob("*")):
        if path.is_file():
            assert path.read_bytes() == (stage / path.relative_to(snapshot)).read_bytes(), path
    assert not (source / "SwiftPMResources").exists()
    model = json.loads(run("swift", "package", "--package-path", stage, "dump-package",
                           stdout=subprocess.PIPE).stdout)
    assert {p["name"] for p in model["products"]} == {"Top", "TopResources"}
    resource = next(t for t in model["targets"] if t["name"] == "TopResources")
    assert resource["dependencies"] == []
    assert resource["resources"] == [{"path": "Data", "rule": {"copy": {}}}], resource
    for path in (source / "Vendor").rglob("*"):
        if path.is_file():
            assert path.read_bytes() == (stage / path.relative_to(source)).read_bytes(), path
    # The PUBLIC-only path also composes with resources, independently of
    # PRIVATE wrapper discovery.
    public_command = [arg for arg in command if arg not in
                      ("--forward-private-interfaces", "-DSAMPLE_MIXED_PRIVATE=ON")]
    public_stage = work / "public-resources"
    run(*public_command, "--stage-dir", public_stage)
    assert (public_stage / "SwiftPMResources/Data/configured/settings.txt").read_text() == "64\n"
    public_manifest = (public_stage / "Package.swift").read_text()
    assert 'name: "TopResources"' in public_manifest and 'name: "Side"' not in public_manifest
    if configured or automatic:
        core = next(t for t in model["targets"] if t["name"] == "Core")
        assert "generated" in str(core["settings"]) and "core/definitions" not in str(core["settings"])
        assert "core-definitions" not in preview
        assert not (source / "generated").exists()
        assert (stage / "generated/version.h").read_text() == "#define CORE_VERSION 7\n"
        assert (public_stage / "generated/version.h").read_text() == "#define CORE_VERSION 7\n"
        if automatic:
            assert run(*command, "--generated-header", "generated/version.h", "--print-manifest",
                       stdout=subprocess.PIPE).stdout == preview
            print("PASS: automatic macOS binary graph stages the listed private configured header without generated-header options and preserves snapshots", flush=True)
        else:
            print("PASS: automatic mixed and PUBLIC macOS binary graph stages a configured utility header and resources with exact snapshots", flush=True)
    elif prebuilt:
        core = next(t for t in model["targets"] if t["name"] == "Core")
        assert "core/definitions" in str(core["settings"])
        assert "core-definitions" not in preview
        assert (stage / "core/definitions/version.h").read_bytes() == (source / "core/definitions/version.h").read_bytes()
        assert (public_stage / "core/definitions/version.h").is_file()
        print("PASS: automatic mixed and PUBLIC macOS binary graph preserves a dependent library's prebuilt utility header and resources", flush=True)
    else:
        print("PASS: automatic PUBLIC and PRIVATE macOS binary graph bundles checked-in and configured resources with exact snapshots", flush=True)

    def reject(options, diagnostic):
        output = work / "rejected"
        result = subprocess.run([*options, "--stage-dir", output], capture_output=True, text=True)
        assert result.returncode and not output.exists() and diagnostic in result.stderr, result.stderr

    for binary in ("Number", "Side"):
        marker = source / "Vendor" / (binary + ".xcframework") / "invalid.txt"
        marker.write_text("binary metadata is not a resource\n")
        reject([*command, "--resource", marker.relative_to(source)],
               "Runtime resource overlaps an XCFramework mapping")
        marker.unlink()
    reject([*command, "--resource-extension", ".cpp", "--resource", "core/core.cpp"],
           "Runtime resource overlaps a compiled source")
    reject(["configured/missing.txt" if arg == "configured/settings.txt" else arg for arg in command],
           "Configured resource was not produced as a regular file by CMake configure")
    if automatic:
        cmake = source / "CMakeLists.txt"
        original = cmake.read_text()
        declaration = 'target_sources(Core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h")'
        for modified in (
            original.replace(declaration, 'file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h" "#define CORE_VERSION 7")'),
            original.replace(declaration, declaration + '\nadd_custom_target(auto-definitions COMMAND false)\nadd_dependencies(Core auto-definitions)'),
            original.replace(declaration, declaration + '\ntarget_sources(Middle PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h")'),
            original.replace(declaration, declaration + '\nfile(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/unlisted.h" "/* unlisted */")'),
            original.replace(declaration, declaration + '\ntarget_include_directories(Offset PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")'),
            original.replace('target_include_directories(Core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")',
                             'target_include_directories(Core PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/generated")'),
        ):
            cmake.write_text(modified)
            output = work / "rejected"
            result = subprocess.run([*command, "--stage-dir", output], capture_output=True, text=True)
            assert result.returncode and not output.exists(), result.stderr
        cmake.write_text(original)
        print("PASS: automatic macOS configured headers reject unproven unlisted, utility-owned, shared, extra, foreign-owner and public build headers", flush=True)
    elif configured:
        index = command.index("--generated-header")
        inferred_command = command[:index] + command[index + 2:]
        inferred_stage = work / "inferred-configured"
        assert run(*inferred_command, "--print-manifest", stdout=subprocess.PIPE).stdout == preview
        run(*inferred_command, "--stage-dir", inferred_stage)
        for path in sorted(snapshot.rglob("*")):
            if path.is_file():
                assert path.read_bytes() == (inferred_stage / path.relative_to(snapshot)).read_bytes(), path
        inferred_public = [arg for arg in inferred_command if arg not in
                           ("--forward-private-interfaces", "-DSAMPLE_MIXED_PRIVATE=ON")]
        assert run(*inferred_public, "--print-manifest", stdout=subprocess.PIPE).stdout == public_manifest
        print("PASS: declared macOS utility header infers configure output without a duplicate generated-header argument", flush=True)
        cmake = source / "CMakeLists.txt"
        original = cmake.read_text()
        declaration = 'configure_file(core/version.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h" @ONLY)'
        assert declaration in original
        for modified in (
            original.replace(declaration, 'file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h" "#define CORE_VERSION 7")'),
            original.replace(declaration, declaration + '\n    ' + declaration),
            original.replace("add_custom_target(core-definitions COMMAND false)",
                             'add_custom_target(core-definitions COMMAND false BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h")'),
            original + '\ntarget_include_directories(Middle PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")\n',
            original + '\nfile(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/extra.h" "unproven")\n',
            original.replace('target_include_directories(Core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")',
                             'target_include_directories(Core PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/generated")'),
            original.replace("add_dependencies(Core core-definitions)", ""),
        ):
            cmake.write_text(modified)
            rejected = work / "rejected"
            result = subprocess.run([*inferred_command, "--stage-dir", rejected], capture_output=True, text=True)
            assert result.returncode and not rejected.exists(), result.stderr
        cmake.write_text(original)
        print("PASS: inferred macOS utility header rejects opaque or duplicate outputs, build byproducts, unowned, shared, public and extra inputs", flush=True)
        # Link the automatically staged variant in the independent client.
        shutil.rmtree(stage)
        inferred_stage.rename(stage)
        index = command.index("--prebuilt-header")
        reject(command[:index] + command[index + 2:], "Unsupported non-link build dependency:")
        reject(["missing/version.h" if arg == "generated/version.h" else
                "core-definitions=missing/version.h" if arg == "core-definitions=generated/version.h" else arg
                for arg in command], "Missing generated header inside the configure directory:")
        reject(["generated/version.h=alias/version.h" if arg == "generated/version.h" else
                "core-definitions=alias/version.h" if arg == "core-definitions=generated/version.h" else arg
                for arg in command], "Prebuilt header must remain in an evaluated include directory")
        for binary in ("Number", "Side"):
            bundle = source / "Vendor" / (binary + ".xcframework")
            slice_path, = [p for p in bundle.iterdir() if p.is_dir()]
            # configure in disposable build tree; no binary destination can be overwritten.
            header = (slice_path / "Headers" / (binary + ".h")).relative_to(source)
            cmake = source / "CMakeLists.txt"
            original = cmake.read_text()
            cmake.write_text(original + f'\nconfigure_file(core/version.h.in "${{CMAKE_CURRENT_BINARY_DIR}}/{header}" @ONLY)\n')
            reject([*command, "--generated-header", str(header)], "Generated header overlaps an existing XCFramework")
            cmake.write_text(original)
        print("PASS: automatic macOS binary graph rejects missing configured utility headers, undeclared utility, unproven generated aliases and binary-header replacement", flush=True)
    elif prebuilt:
        prebuilt_spec = "core-definitions=core/definitions/version.h"
        index = command.index("--prebuilt-header")
        reject(command[:index] + command[index + 2:], "Unsupported non-link build dependency:")
        decoy = source / "decoy.h"
        decoy.write_bytes((source / "core/definitions/version.h").read_bytes())
        reject(["core-definitions=decoy.h" if arg == prebuilt_spec else arg for arg in command],
               "Prebuilt header must remain in an evaluated include directory")
        reject([*command, "--resource-extension", ".h", "--resource", "core/definitions/version.h"],
               "Runtime resource must not be a header or module map")
        print("PASS: automatic macOS binary graph rejects undeclared utility, unproven prebuilt header and header-resource overlap", flush=True)
    else:
        print("PASS: automatic mixed macOS resources reject both binary bundle overlaps, compile sources and missing configured data", flush=True)

    if platform.system() == "Darwin":
        (stage / "CMakeLists.txt").unlink()
        client = work / "Consumer"
        shutil.copytree(EXAMPLE / "ResourceConsumer", client)
        if prebuilt or configured or automatic:
            main = client / "Sources/Smoke/main.swift"
            main.write_text(main.read_text().replace("value == 64", "value == 71" if configured or automatic else "value == 69"))
        denied = work / "denied"
        denied.mkdir()
        blocked = denied / "cmake"
        blocked.write_text("#!/bin/sh\nexit 121\n")
        blocked.chmod(0o755)
        env = {**os.environ, "PATH": str(denied) + os.pathsep + os.environ["PATH"]}
        for mode in ("debug", "release"):
            assert run("swift", "run", "--package-path", client, "-c", mode, "Smoke",
                       stdout=subprocess.PIPE, env=env, timeout=180).stdout.strip() == "ok"
        if automatic:
            print("PASS: independent Swift C++ macOS mixed binary consumer uses automatically inferred configured header and resources in Debug and Release", flush=True)
        elif configured:
            print("PASS: independent Swift C++ macOS mixed binary consumer uses configured utility header and runtime resources in Debug and Release", flush=True)
        elif prebuilt:
            print("PASS: independent Swift C++ macOS mixed binary consumer uses prebuilt utility header and runtime resources in Debug and Release", flush=True)
        else:
            print("PASS: independent Swift C++ macOS mixed binary consumer reads both runtime resources in Debug and Release", flush=True)



def verify_forwarded_configured_headers(work, *, unlisted=False, utility=False):
    assert not (unlisted and utility)
    source, stage = work / "input", work / "staged"
    shutil.copytree(EXAMPLE / "SDK", source)
    (source / "Package.swift").unlink()
    shutil.rmtree(source / "SwiftPMHeaders")
    run("python3", EXAMPLE / "prepare.py", source, "--mixed-private")
    converter = os.environ.get("CMAKE2SPM_BIN", str(ROOT / "build/cmake2spm"))
    command = [converter, source, "Top", "--headers", "top/include",
               "--export-dependency-headers", "--auto-xcframework", "--forward-private-interfaces",
               "--macos-minimum", "13.0", "-DCMAKE_OSX_ARCHITECTURES=arm64",
               "-DSAMPLE_MIXED_PRIVATE=ON", "-DSAMPLE_RESOURCES=ON",
               "-DSAMPLE_AUTO_CONFIGURED_HEADER=ON", "-DSAMPLE_FORWARDED_CONFIGURED_HEADER=ON",
               "--resource-dir", "assets", "--configured-resource", "configured/settings.txt"]
    if unlisted:
        command += ["-DSAMPLE_UNLISTED_CONFIGURED_HEADERS=ON"]
    if utility:
        command[command.index("-DSAMPLE_AUTO_CONFIGURED_HEADER=ON")] = "-DSAMPLE_CONFIGURED_HEADER=ON"
        command += ["-DSAMPLE_FORWARDED_CONFIGURED_UTILITY=ON", "--prebuilt-header",
                    "core-definitions=generated/version.h", "--prebuilt-header",
                    "offset-definitions=offset-generated/offset_config.h"]
    preview = run(*command, "--print-manifest", stdout=subprocess.PIPE).stdout
    run(*command, "--stage-dir", stage)
    assert preview == (stage / "Package.swift").read_text()
    snapshot = EXAMPLE / ("variants/mixed-traced-configured-header-owners" if unlisted else
                          "variants/mixed-auto-configured-header-owners")
    for path in sorted(snapshot.rglob("*")):
        if path.is_file():
            assert path.read_bytes() == (stage / path.relative_to(snapshot)).read_bytes(), path
    assert not (source / "generated").exists() and not (source / "offset-generated").exists()
    if not utility:
        assert run(*command, "--generated-header", "generated/version.h",
                   "--generated-header", "offset-generated/offset_config.h",
                   "--print-manifest", stdout=subprocess.PIPE).stdout == preview
    model = json.loads(run("swift", "package", "--package-path", stage, "dump-package",
                           stdout=subprocess.PIPE).stdout)
    targets = {target["name"]: target for target in model["targets"]}
    def search_paths(target):
        return {setting["kind"]["headerSearchPath"]["_0"] for setting in target["settings"]
                if "headerSearchPath" in setting["kind"]}
    for name, directory in (("Core", "generated"), ("Offset", "offset-generated")):
        assert directory in search_paths(targets[name])
        for other, target in targets.items():
            if other != name:
                assert directory not in search_paths(target), other
    for path in (source / "Vendor").rglob("*"):
        if path.is_file():
            assert path.read_bytes() == (stage / path.relative_to(source)).read_bytes(), path
    if utility:
        print("PASS: mapped macOS utility headers on PUBLIC and forwarded PRIVATE source owners match configured snapshots", flush=True)
    elif unlisted:
        print("PASS: automatic macOS binary graph infers unlisted root configure_file outputs for both private source owners", flush=True)
    else:
        print("PASS: automatic macOS binary graph infers distinct private configured headers on PUBLIC and forwarded PRIVATE source owners", flush=True)

    cmake = source / "CMakeLists.txt"
    original = cmake.read_text()
    # The direct PRIVATE source edge is equally valid: keep the binary
    # forwarded separately, so the graph still proves both archive links.
    cmake.write_text(original.replace("target_link_libraries(Inner INTERFACE Side::Binary Offset)",
                                     "target_link_libraries(Inner INTERFACE Side::Binary)")
                     .replace("target_link_libraries(Top PRIVATE Implementation)",
                              "target_link_libraries(Top PRIVATE Implementation Offset)"))
    direct = run(*command, "--print-manifest", stdout=subprocess.PIPE).stdout
    assert 'headerSearchPath("offset-generated")' in direct
    cmake.write_text(original)
    mutations = [
        original.replace('target_sources(Offset PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/offset-generated/offset_config.h")',
                         'file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/offset-generated/offset_config.h" "#define OFFSET_VALUE 5")')
        if not unlisted else original + '\nfile(WRITE "${CMAKE_CURRENT_BINARY_DIR}/offset-generated/offset_config.h" "#define OFFSET_VALUE 5")\n',
        original + '\ntarget_sources(Core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/offset-generated/offset_config.h")\n',
        original + '\ntarget_include_directories(Core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/offset-generated")\n',
        original.replace('target_include_directories(Offset PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/offset-generated")',
                         'target_include_directories(Offset PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/offset-generated")'),
        original + '\nadd_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/offset-generated/offset_config.h" COMMAND "${CMAKE_COMMAND}" -E echo build-generated)\n',
        original + '\nfile(WRITE "${CMAKE_CURRENT_BINARY_DIR}/offset-generated/extra.h" "unlisted")\n',
    ]
    if utility:
        mutations += [original + '\nadd_custom_target(other COMMAND false)\nadd_dependencies(Offset other)\n',
                      original + '\nadd_dependencies(Top offset-definitions)\n',
                      original + '\ntarget_link_libraries(Offset PRIVATE Core)\n',
                      original + '\ntarget_compile_options(Offset INTERFACE -Wextra)\n']
        # The unselected target_sources branch is not a mutation in this mode.
        mutations = mutations[1:]
        for index in (command.index("--prebuilt-header"), len(command) - 2):
            output = work / "rejected"
            result = subprocess.run([*command[:index], *command[index + 2:], "--stage-dir", output],
                                    capture_output=True, text=True)
            assert result.returncode and not output.exists(), result.stderr
    if unlisted:
        mutations += [
            original + '\nadd_library(Unselected STATIC offset/offset.cpp)\ntarget_include_directories(Unselected PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/offset-generated")\n',
            original + '\nadd_library(Unselected INTERFACE)\ntarget_include_directories(Unselected INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/offset-generated")\n',
            original + '\nconfigure_file(offset/offset_config.h.in "${CMAKE_CURRENT_BINARY_DIR}/offset-generated/offset_config.h" @ONLY)\n',
        ]
    for modified in mutations:
        cmake.write_text(modified)
        output = work / "rejected"
        result = subprocess.run([*command, "--stage-dir", output], capture_output=True, text=True)
        assert result.returncode and not output.exists(), result.stderr
    cmake.write_text(original)
    if utility:
        print("PASS: mapped macOS forwarded utility headers reject undeclared utilities, shared owners and extra links", flush=True)
    elif unlisted:
        print("PASS: automatic macOS traced headers reject unproven writes, duplicate producers, foreign owners and build rules", flush=True)
    else:
        print("PASS: automatic macOS configured source owners reject unproven unlisted, shared, foreign, public, build-generated and extra forwarded headers", flush=True)

    if platform.system() == "Darwin":
        (stage / "CMakeLists.txt").unlink()
        client = work / "Consumer"
        shutil.copytree(EXAMPLE / "ResourceConsumer", client)
        main = client / "Sources/Smoke/main.swift"
        main.write_text(main.read_text().replace("value == 64", "value == 74"))
        denied = work / "denied"
        denied.mkdir()
        blocked = denied / "cmake"
        blocked.write_text("#!/bin/sh\nexit 121\n")
        blocked.chmod(0o755)
        env = {**os.environ, "PATH": str(denied) + os.pathsep + os.environ["PATH"]}
        for mode in ("debug", "release"):
            assert run("swift", "run", "--package-path", client, "-c", mode, "Smoke",
                       stdout=subprocess.PIPE, env=env, timeout=180).stdout.strip() == "ok"
        if utility:
            print("PASS: independent Swift C++ macOS consumer uses both mapped utility headers and resources in Debug and Release", flush=True)
        elif unlisted:
            print("PASS: independent Swift C++ macOS consumer uses both traced unlisted configured headers and resources in Debug and Release", flush=True)
        else:
            print("PASS: independent Swift C++ macOS consumer uses both inferred private configured headers and resources in Debug and Release", flush=True)

if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="cmake2spm-auto-public-binary-") as scratch:
        verify(Path(scratch).resolve() / "public")
        verify_mixed(Path(scratch).resolve() / "mixed")
        verify_resources(Path(scratch).resolve() / "resources")
        verify_resources(Path(scratch).resolve() / "prebuilt-resources", prebuilt=True)
        verify_resources(Path(scratch).resolve() / "configured-header-resources", configured=True)
        verify_resources(Path(scratch).resolve() / "auto-configured-header-resources", automatic=True)
        verify_forwarded_configured_headers(Path(scratch).resolve() / "forwarded-configured-headers")
        verify_forwarded_configured_headers(Path(scratch).resolve() / "traced-configured-headers", unlisted=True)
        verify_forwarded_configured_headers(Path(scratch).resolve() / "utility-configured-headers", utility=True)
