"""Location and fixture-copy helpers for example-local generated manifests."""
import json
from pathlib import Path
import shutil

EXAMPLES = Path(__file__).resolve().parents[1] / "examples"
INDEX_PATH = EXAMPLES / "snapshots.json"


def read_snapshot_index():
    index = json.loads(INDEX_PATH.read_text(encoding="utf-8"))
    claimed = set()
    for case, entry in index.items():
        directory = Path(entry["directory"])
        if (directory.is_absolute() or not directory.parts or ".." in directory.parts
                or not directory.parts[0][0].isdigit() or not (EXAMPLES / directory.parts[0] / "README.md").is_file()):
            raise RuntimeError(f"Invalid example-local snapshot directory for {case}")
        if not entry["files"]:
            raise RuntimeError(f"Missing generated snapshot files for {case}")
        if entry.get("directBuild", False) and not (EXAMPLES / directory / "CMakeLists.txt").is_file():
            raise RuntimeError(f"Direct example must place its manifest beside CMakeLists.txt: {case}")
        for value in entry["files"]:
            name = Path(value)
            if name.is_absolute() or not name.parts or ".." in name.parts:
                raise RuntimeError(f"Invalid snapshot file for {case}: {value}")
            key = (directory / name).as_posix().casefold()
            if key in claimed:
                raise RuntimeError(f"Duplicate generated snapshot path: {directory / name}")
            claimed.add(key)
    return index


def snapshot_directory(case, index=None):
    if index is None:
        index = read_snapshot_index()
    return EXAMPLES / index[case]["directory"]


def copy_example_source(source, destination):
    """Copy original CMake inputs, excluding only inventoried generated outputs."""
    source = source.resolve()
    shutil.copytree(source, destination, ignore=shutil.ignore_patterns(".build", ".swiftpm"))
    for entry in read_snapshot_index().values():
        directory = EXAMPLES / entry["directory"]
        for name in entry["files"]:
            original = directory / name
            if not original.is_relative_to(source):
                continue
            copied = destination / original.relative_to(source)
            if not copied.is_file() or copied.is_symlink():
                raise RuntimeError(f"Expected a regular generated snapshot: {original}")
            copied.unlink()
            parent = copied.parent
            while parent != destination and parent.is_dir() and not any(parent.iterdir()):
                parent.rmdir()
                parent = parent.parent
