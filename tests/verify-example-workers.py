#!/usr/bin/env python3
"""Exercise bounded example selection and failed worker handling through the CLI."""
from pathlib import Path
import subprocess
import sys
import tempfile


VERIFY = Path(__file__).resolve().with_name("verify-examples.py")


def invoke(*args):
    return subprocess.run([sys.executable, VERIFY, *args], text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=180)


def main():
    with tempfile.TemporaryDirectory(prefix="cmake2spm-example-workers-") as temp:
        root = Path(temp)
        selected = root / "selected"
        result = invoke("--workers", "2", "--build-jobs", "2", "--manifest-only",
                        "--case", "c-adder", "--case", "c-adder", "--case", "modular-cpp",
                        "--output", selected)
        for case in ("c-adder", "modular-cpp"):
            marker = f"PASS: {case} generated a readable SwiftPM manifest"
            if result.returncode or result.stdout.count(marker) != 1:
                raise RuntimeError(result.stdout)
            if marker not in (selected / case / "verification.log").read_text():
                raise RuntimeError(f"Missing isolated log for {case}")
        if {path.name for path in selected.iterdir()} != {"c-adder", "modular-cpp"}:
            raise RuntimeError("Duplicate or missing selected case")
        if not (selected / "c-adder" / "CAdder" / "Package.swift").is_file() or not (
                selected / "modular-cpp" / "staged" / "Package.swift").is_file():
            raise RuntimeError("Selected package manifests were not generated")
        if result.stdout.index("PASS: c-adder generated a readable") > result.stdout.index(
                "PASS: modular-cpp generated a readable"):
            raise RuntimeError("Case logs were not replayed in selection order")
        result = invoke("--workers", "2", "--case", "c-adder")
        if result.returncode != 2 or "requires --build-jobs" not in result.stdout:
            raise RuntimeError(result.stdout)
        result = invoke("--workers", "0", "--case", "c-adder")
        if result.returncode != 2 or "expected a positive integer" not in result.stdout:
            raise RuntimeError(result.stdout)
        artifacts = root / "artifacts"
        result = invoke("--workers", "2", "--build-jobs", "2", "--check-snapshots",
                        "--case", "c-adder", "--case", "modular-cpp",
                        "--converter", root / "missing-converter", "--artifacts", artifacts)
        if not result.returncode or artifacts.exists() or "FileNotFoundError" not in result.stdout or (
                "PASS: archived verified generated example files" in result.stdout):
            raise RuntimeError(result.stdout)
    print("PASS: bounded example workers preserve selection, ordered logs and fail closed", flush=True)


if __name__ == "__main__":
    main()
