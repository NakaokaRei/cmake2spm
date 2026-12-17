"""Exercise the Linux artifact bundle command with an independent SwiftPM consumer."""
import json
import os
from pathlib import Path
import platform
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "build" / "cmake2spm"


def invoke(*args, **kwargs):
    return subprocess.run(args, check=True, text=True, **kwargs)


def verify(work):
    output = work / "Number.artifactbundle"
    headers = work / "headers"
    headers.mkdir()
    lic = work / "fixture-license"
    lic.write_text("Synthetic test fixture.\n")
    (headers / "Number.h").write_text("int bundled_number(void);\n")
    (headers / "module.modulemap").write_text('module Number { header "Number.h" export * }\n')
    source = work / "number.c"
    source.write_text("int bundled_number(void) { return 42; }\n")
    obj = work / "number.o"
    archive = work / "libnumber.a"
    triple = json.loads(invoke("swift", "-print-target-info", capture_output=True).stdout)["target"]["triple"]
    supported = ("x86_64-unknown-linux-gnu", "aarch64-unknown-linux-gnu")
    assert triple in supported, triple
    other = next(t for t in supported if t != triple)
    invoke("cc", "-c", source, "-o", obj)
    invoke("ar", "rcs", archive, obj)
    cmd = [TOOL, "artifactbundle", "--create"]
    invoke(*cmd, output, triple, archive, headers, "1.2.3", lic)
    assert (output / "library.a").read_bytes() == archive.read_bytes()
    assert (output / "LICENSE").read_bytes() == lic.read_bytes()
    manifest = json.loads((output / "info.json").read_bytes())
    assert manifest["schemaVersion"] == "1.0"
    artifact = manifest["artifacts"]["Number"]
    assert artifact["type"] == "staticLibrary" and artifact["version"] == "1.2.3"
    assert artifact["variants"][0]["supportedTriples"] == [triple]

    def rejected(destination, target, original, expected):
        result = subprocess.run([*cmd, destination, target, original, headers, "1.2.3"],
                                capture_output=True, text=True)
        assert result.returncode != 0 and expected in result.stderr, result.stdout + result.stderr

    rejected(output, triple, archive, "expected a new bundle path")
    assert (output / "library.a").read_bytes() == archive.read_bytes()
    temp = work / "failed"
    temp.mkdir()
    failed = temp / "Number.artifactbundle"
    rejected(failed, other, archive, "archive member does not match the target architecture")
    assert not list(temp.iterdir())
    thin = work / "thin.a"
    invoke("ar", "rcsT", thin, obj)
    rejected(failed, triple, thin, "not a thin archive")
    assert not list(temp.iterdir())
    unindexed = work / "unindexed.a"
    invoke("ar", "rcS", unindexed, obj)
    rejected(failed, triple, unindexed, "archive is missing a GNU symbol index")
    assert not list(temp.iterdir())
    symlink = headers / "Private.h"
    symlink.symlink_to(headers / "Number.h")
    rejected(failed, triple, archive, "header directory contains a symlink")
    symlink.unlink()
    assert not list(temp.iterdir())

    package = work / "consumer"
    app = package / "Sources" / "App"
    app.mkdir(parents=True)
    output.rename(package / output.name)
    (package / "Package.swift").write_text('''// swift-tools-version: 6.2
import PackageDescription
let package = Package(name: "Consumer", targets: [
    .binaryTarget(name: "Number", path: "Number.artifactbundle"),
    .executableTarget(name: "App", dependencies: ["Number"])
])
''')
    (app / "main.swift").write_text("import Number\nprecondition(bundled_number() == 42)\n")
    blocked = work / "blocked"
    blocked.mkdir()
    shim = blocked / "cmake"
    shim.write_text("#!/bin/sh\necho 'unexpected CMake invocation' >&2\nexit 97\n")
    shim.chmod(0o755)
    env = {**os.environ, "PATH": str(blocked) + os.pathsep + os.environ["PATH"]}
    for config in ("debug", "release"):
        invoke("swift", "run", "--package-path", package, "-c", config, "App", env=env)
    print("PASS: Linux artifact bundle builds and runs in Debug and Release without CMake", flush=True)


if platform.system() == "Linux":
    with tempfile.TemporaryDirectory(prefix="cmake2spm-artifact-test-") as temp:
        verify(Path(temp).resolve())
