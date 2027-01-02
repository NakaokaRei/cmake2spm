"""Check that the CLI refuses altered File API metadata, not that CMake is sandboxed."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
CONVERTER = Path(os.environ.get("CMAKE2SPM_BIN", ROOT / "build/cmake2spm"))

SHIM = r'''#!/usr/bin/env python3
import json
import os
from pathlib import Path
import subprocess
import sys

args = sys.argv[1:]
result = subprocess.run([os.environ["REAL_CMAKE"], *args])
if result.returncode or "-B" not in args:
    sys.exit(result.returncode)
build = Path(args[args.index("-B") + 1])
reply = build / ".cmake/api/v1/reply"
index = next(reply.glob("index-*.json"))
mode = os.environ["ALTER_REPLY"]
if mode == "index":
    outside = build / "controlled-index.json"
    index.rename(outside)
    index.symlink_to(outside)
elif mode == "directory":
    outside = build / "controlled-reply"
    reply.rename(outside)
    reply.symlink_to(outside, target_is_directory=True)
elif mode == "leaf":
    data = json.loads(index.read_text())
    leaf = reply / data["reply"]["codemodel-v2"]["jsonFile"]
    outside = build / "controlled-model.json"
    leaf.rename(outside)
    leaf.symlink_to(outside)
elif mode == "nul":
    data = json.loads(index.read_text())
    leaf = reply / data["reply"]["codemodel-v2"]["jsonFile"]
    leaf.rename(reply / "controlled-model")
    data["reply"]["codemodel-v2"]["jsonFile"] = "controlled-model\0.json"
    index.write_text(json.dumps(data))
else:
    raise RuntimeError("Unrecognized fixture mode")
'''


def verify(work):
    source = work / "Source"
    (source / "include").mkdir(parents=True)
    (source / "include" / "Reader.h").write_text("int answer(void);\n")
    (source / "reader.c").write_text("int answer(void) { return 42; }\n")
    (source / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 4.2)\n"
        "project(Reader LANGUAGES C)\n"
        "add_library(Reader STATIC reader.c)\n"
        "target_include_directories(Reader PUBLIC include)\n"
    )
    real = shutil.which("cmake")
    assert real, "CMake is required"
    shim = work / "bin"
    shim.mkdir()
    wrapper = shim / "cmake"
    wrapper.write_text(SHIM)
    wrapper.chmod(0o755)
    positive = subprocess.run([CONVERTER, source, "Reader", "--print-manifest"],
                              capture_output=True, text=True, timeout=60)
    assert positive.returncode == 0 and 'name: "Reader"' in positive.stdout, positive.stderr
    for mode, message in [
        ("index", "without symlinks"),
        ("directory", "without symlinks"),
        ("leaf", "without symlinks"),
        ("nul", "Invalid File API reply filename"),
    ]:
        env = {**os.environ, "PATH": str(shim) + os.pathsep + os.environ["PATH"],
               "REAL_CMAKE": real, "ALTER_REPLY": mode}
        output = work / ("output-" + mode)
        # Verify both discovery and staged conversion read regular metadata only.
        for options in [("--list-targets",), ("Reader", "--stage-dir", output)]:
            result = subprocess.run([CONVERTER, source, *options], env=env,
                                    capture_output=True, text=True, timeout=60)
            assert result.returncode and message in result.stderr, result.stdout + result.stderr
            assert not output.exists() and not (source / "Package.swift").exists()
    print("PASS: CLI refuses symlinked and malformed File API replies without publishing output", flush=True)


with tempfile.TemporaryDirectory(prefix="cmake2spm-file-api-reader-") as scratch:
    verify(Path(scratch).resolve())
