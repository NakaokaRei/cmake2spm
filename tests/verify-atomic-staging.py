#!/usr/bin/env python3
"""Standalone audit regression for a disposable, atomically published staged package."""
import argparse
import os
from pathlib import Path
import signal
import subprocess
import tempfile
import time

parser = argparse.ArgumentParser()
parser.add_argument("converter", type=Path, nargs="?",
                    default=Path(__file__).resolve().parents[1] / "build/cmake2spm")
args = parser.parse_args()
converter = args.converter.resolve()
assert converter.is_file()

def await_configure(process, marker):
    deadline = time.monotonic() + 30
    while time.monotonic() < deadline:
        if marker.exists():
            return
        if process.poll() is not None:
            raise RuntimeError("converter exited before configure barrier")
        time.sleep(0.05)
    raise TimeoutError("configure barrier")

def stop(process):
    if process.poll() is None:
        os.killpg(process.pid, signal.SIGTERM)
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait(timeout=5)

def snapshot(path):
    return sorted(str(p.relative_to(path)) for p in path.rglob("*")) if path.exists() else []

with tempfile.TemporaryDirectory(prefix="atomic-audit-") as tmp:
    root = Path(tmp)
    src = root / "fixture"
    (src / "include").mkdir(parents=True)
    (src / "include" / "audit.h").write_text("int audit(void);\n")
    (src / "audit.c").write_text("int audit(void) { return 7; }\n")
    (src / "CMakeLists.txt").write_text("""
cmake_minimum_required(VERSION 3.20)
project(AtomicAudit LANGUAGES C)
if(DEFINED AUDIT_MARKER)
  file(WRITE "${AUDIT_MARKER}" "configured")
  while(NOT EXISTS "${AUDIT_MARKER}.continue")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.1)
  endwhile()
endif()
if(AUDIT_LEAK)
  string(REPEAT "x" 65533 padding)
  file(WRITE "${CMAKE_CURRENT_SOURCE_DIR}/include/generated.h"
       "${padding}${CMAKE_CURRENT_SOURCE_DIR}")
endif()
if(DEFINED AUDIT_EXTERNAL)
  file(CREATE_LINK "${AUDIT_EXTERNAL}" "${CMAKE_CURRENT_SOURCE_DIR}/external-link" SYMBOLIC)
endif()
if(AUDIT_FAIL)
  message(FATAL_ERROR "intentional failure")
endif()
add_library(AtomicAudit STATIC audit.c)
target_include_directories(AtomicAudit PUBLIC include)
""")
    def cmd(output, *defines):
        return [str(converter),str(src),"AtomicAudit","--headers","include","--stage-dir",str(output),*defines]
    failures = []
    # Ordinary failure should never publish. Pre-existing destination must remain untouched.
    out = root / "failure"
    process = subprocess.run(cmd(out, "-DAUDIT_FAIL=ON"), capture_output=True, timeout=60)
    if not(process.returncode and not os.path.lexists(out)):
        failures.append("ordinary configure failure published output")
    out = root / "existing"
    out.mkdir()
    marker = out / "keep.txt"
    marker.write_text("preserve")
    process = subprocess.run(cmd(out),capture_output=True,timeout=60)
    if not(process.returncode and snapshot(out)==["keep.txt"] and marker.read_text()=="preserve"):
        failures.append("existing destination was modified")
    out = root / "existing-link"
    out.symlink_to(root / "existing", target_is_directory=True)
    process = subprocess.run(cmd(out),capture_output=True,timeout=60)
    if not(process.returncode and out.is_symlink() and marker.read_text()=="preserve"):
        failures.append("existing symlink destination was modified")
    # A configure-generated path crossing the stream read boundary must fail
    # closed rather than publish a dangling temporary path.
    out = root / "leak"
    process = subprocess.run(cmd(out,"-DAUDIT_LEAK=ON"),capture_output=True,text=True,timeout=60)
    if not(process.returncode and not os.path.lexists(out) and
           "Staged package contains a temporary path: include/generated.h" in process.stderr):
        failures.append("configure-generated temporary path was not rejected")
    # Configure-created links must not escape the relocatable package.
    out = root / "leak-link"
    process = subprocess.run(cmd(out,f"-DAUDIT_EXTERNAL={marker}"),capture_output=True,text=True,timeout=60)
    if not(process.returncode and not os.path.lexists(out) and
           "Staged package contains a nonportable symlink: external-link" in process.stderr):
        failures.append("configure-generated external symlink was not rejected")
    # During actual configure, requested final output must not exist,
    # even if the process is forcibly terminated (no C++ cleanup).
    for sig in (signal.SIGTERM, signal.SIGKILL):
        out = root / f"cancel-{sig.name}"
        barrier = root / f"cancel-{sig.name}-ready"
        with (root / f"cancel-{sig.name}.log").open("wb") as log:
            process = subprocess.Popen(cmd(out,f"-DAUDIT_MARKER={barrier}"),
                                       stdout=log,stderr=log,start_new_session=True)
            try:
                await_configure(process,barrier)
                if os.path.lexists(out):
                    failures.append("incomplete output was visible before successful conversion")
                os.killpg(process.pid,sig)
                process.wait(timeout=5)
            finally:
                stop(process)
        if process.returncode != -sig or os.path.lexists(out):
            failures.append(f"{sig.name} conversion published partial output")

    # A competing writer can create a directory, file or symlink after
    # configure has begun. In every case the competing object wins.
    for kind in ("directory", "file", "link"):
        out = root / f"race-{kind}"
        barrier = root / f"race-{kind}-ready"
        with (root / f"race-{kind}.log").open("wb") as log:
            process = subprocess.Popen(cmd(out,f"-DAUDIT_MARKER={barrier}"),
                                       stdout=log,stderr=log,start_new_session=True)
            try:
                await_configure(process,barrier)
                if os.path.lexists(out):
                    failures.append("cannot test exclusive publication: destination already visible")
                    continue
                if kind == "directory":
                    out.mkdir()
                    (out / "keep.txt").write_text("competing writer")
                elif kind == "file":
                    out.write_text("competing writer")
                else:
                    out.symlink_to(marker)
                Path(str(barrier)+".continue").write_text("release")
                process.wait(timeout=30)
                if kind == "directory":
                    preserved = (out.is_dir() and snapshot(out)==["keep.txt"] and
                                 (out / "keep.txt").read_text()=="competing writer")
                elif kind == "file":
                    preserved = out.is_file() and out.read_text()=="competing writer"
                else:
                    preserved = out.is_symlink() and out.readlink()==marker and marker.read_text()=="preserve"
                if not(process.returncode and preserved):
                    failures.append(f"conversion overwrote competing {kind}")
            finally:
                stop(process)
    out = root / "success"
    process = subprocess.run(cmd(out),capture_output=True,timeout=60)
    if process.returncode or not(out/"Package.swift").is_file():
        failures.append("successful conversion did not publish full package")
    if failures:
        for failure in failures:
            print("FAIL:",failure)
        raise SystemExit(1)
    print("PASS: staged conversion publishes atomically without replacing existing output")
