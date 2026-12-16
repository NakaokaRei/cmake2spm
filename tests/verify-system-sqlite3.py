"""Exercise the system SQLite3 import from an independent Swift package."""
import argparse
import os
from pathlib import Path
import shutil
import sqlite3
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def write(root, relative, content):
    path = root / relative
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content, encoding="utf-8")
    return path


def expect_rejection(command, message):
    run = subprocess.run(command, capture_output=True, text=True)
    if run.returncode == 0 or run.stdout or message not in run.stderr:
        raise RuntimeError(f"Expected {message!r} in failed conversion:\n{run.stdout}\n{run.stderr}")


def verify(work, converter, negative_only):
    source = work / "source"
    write(source, "CMakeLists.txt", """cmake_minimum_required(VERSION 4.2)
project(SQLiteQuery LANGUAGES C)
find_package(SQLite3 REQUIRED MODULE)
if(TARGET SQLite3::SQLite3)
  set(sqlite_target SQLite3::SQLite3)
else()
  set(sqlite_target SQLite::SQLite3)
endif()
if(SQLITE_OVERRIDE)
  set_target_properties(${sqlite_target} PROPERTIES IMPORTED_LOCATION "${SQLITE_OVERRIDE}")
endif()
if(SQLITE_CUSTOM_DEFINITION)
  set_target_properties(${sqlite_target} PROPERTIES INTERFACE_COMPILE_DEFINITIONS "SQLITE_CUSTOM=1")
endif()
add_library(SQLiteQuery STATIC query.c)
target_include_directories(SQLiteQuery PUBLIC include)
if(PUBLIC_SQLITE)
  target_link_libraries(SQLiteQuery PUBLIC ${sqlite_target})
else()
  target_link_libraries(SQLiteQuery PRIVATE ${sqlite_target})
endif()
""")
    write(source, "include/SQLiteQuery.h", "#pragma once\nint query_answer(void);\n"
          "int query_answer_from_file(const char *path);\n")
    write(source, "query.c", """#include "SQLiteQuery.h"
#include <sqlite3.h>

static int query(const char *path, int flags, const char *sql) {
    sqlite3 *db = 0;
    sqlite3_stmt *stmt = 0;
    int result = -1;
    if (sqlite3_open_v2(path, &db, flags, 0) == SQLITE_OK &&
        sqlite3_prepare_v2(db, sql, -1, &stmt, 0) == SQLITE_OK &&
        sqlite3_step(stmt) == SQLITE_ROW)
        result = sqlite3_column_int(stmt, 0);
    sqlite3_finalize(stmt);
    sqlite3_close(db);
    return result;
}

int query_answer(void) {
    return query(":memory:", SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, "SELECT 6 * 7");
}

int query_answer_from_file(const char *path) {
    return query(path, SQLITE_OPEN_READONLY, "SELECT value FROM answer");
}
""")
    resource = "data/nested/answer.db"
    database = source / resource
    database.parent.mkdir(parents=True)
    db = sqlite3.connect(database)
    try:
        db.executescript("CREATE TABLE answer(value INTEGER NOT NULL); INSERT INTO answer VALUES (73);")
    finally:
        db.close()
    command = [converter, source, "SQLiteQuery", "--headers", "include"]
    local = source / "custom"
    header = write(local, "include/sqlite3.h", '#define SQLITE_VERSION "3.40.1"\n')
    archive = local / "libsqlite3.a"
    archive.write_bytes(b"!<arch>\n")  # Metadata control; it must never be linked.
    impostor = [f"-DSQLite3_INCLUDE_DIR={header.parent}", f"-DSQLite3_LIBRARY={archive}"]
    expect_rejection([*command, "--print-manifest", *impostor], "Unsupported imported CMake dependency")
    expect_rejection([*command, "--system-sqlite3", "--print-manifest", *impostor],
                     "does not replace a custom SQLite3 installation or static archive")
    expect_rejection([*command, "--system-sqlite3", "--resource", resource, "--print-manifest", *impostor],
                     "does not replace a custom SQLite3 installation or static archive")
    expect_rejection([*command, "--system-sqlite3", "--print-manifest", "-DPUBLIC_SQLITE=ON", *impostor],
                     "requires a direct PRIVATE SQLite3 dependency")
    print("PASS: rejects an unapproved or publicly exposed custom SQLite3 dependency")
    if negative_only:
        return
    shutil.rmtree(local)
    defines = []
    if sys.platform == "darwin":
        sdk = Path(subprocess.check_output(
            ["/usr/bin/xcrun", "--sdk", "macosx", "--show-sdk-path"], text=True).strip())
        defines += [f"-DSQLite3_INCLUDE_DIR={sdk / 'usr/include'}",
                    f"-DSQLite3_LIBRARY={sdk / 'usr/lib/libsqlite3.tbd'}"]
    substituted = write(work, "custom-sqlite/libsqlite3.a", "!<arch>\n")
    expect_rejection([*command, "--system-sqlite3", "--print-manifest", *defines,
                      f"-DSQLITE_OVERRIDE={substituted}"],
                     "does not replace a custom SQLite3 installation or static archive")
    expect_rejection([*command, "--system-sqlite3", "--print-manifest", *defines,
                      "-DSQLITE_CUSTOM_DEFINITION=ON"],
                     "requires the unmodified usage requirements from FindSQLite3")
    staged = work / "SQLitePackage"
    bundle_command = [*command, "--system-sqlite3", "--resource", resource, *defines]
    preview = subprocess.check_output([*bundle_command, "--print-manifest"], text=True)
    subprocess.run([*bundle_command, "--stage-dir", staged], check=True)
    manifest = (staged / "Package.swift").read_text(encoding="utf-8")
    if preview != manifest or '.linkedLibrary("sqlite3")' not in manifest:
        raise RuntimeError("Expected matching manifests that link system SQLite3")
    if ".copy(" not in manifest or '"SQLiteQueryResources"' not in manifest:
        raise RuntimeError("Missing SQLite3 resource module in Package.swift")
    if (staged / "SwiftPMResources/Data" / resource).read_bytes() != database.read_bytes():
        raise RuntimeError("Staged database differs from the selected file")
    database.unlink()
    (staged / resource).unlink(missing_ok=True)  # The SwiftPM resource copy must be sufficient.
    (staged / "CMakeLists.txt").unlink()
    consumer = work / "consumer"
    write(consumer, "Package.swift", """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "CheckSQLite", dependencies: [.package(path: "../SQLitePackage")], targets: [
    .executableTarget(name: "Check", dependencies: [
        .product(name: "SQLiteQuery", package: "SQLitePackage"),
        .product(name: "SQLiteQueryResources", package: "SQLitePackage")
    ])
])
""")
    write(consumer, "Sources/Check/main.swift", """import Foundation
import SQLiteQuery
import SQLiteQueryResources

precondition(query_answer() == 42)
let directory = Resources.directory!.appendingPathComponent("data/nested")
let file = directory.appendingPathComponent("answer.db")
precondition(file.path.withCString { query_answer_from_file($0) } == 73)
let missing = directory.appendingPathComponent("absent.db")
precondition(missing.path.withCString { query_answer_from_file($0) } == -1)
precondition(!FileManager.default.fileExists(atPath: missing.path))
""")
    blocker = write(work, "no-cmake/cmake", "#!/bin/sh\nexit 97\n")
    blocker.chmod(0o755)
    env = dict(os.environ, PATH=f"{blocker.parent}{os.pathsep}{os.environ['PATH']}")
    for mode in ("debug", "release"):
        subprocess.run(["swift", "run", "--package-path", consumer, "-c", mode, "Check"],
                       env=env, cwd=work, check=True)
    print("PASS: independent Swift consumer queries system SQLite3 in Debug and Release")
    print("PASS: SwiftPM resource contains the staged database and SQLite queries it read-only")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--converter", type=Path, default=ROOT / "build/cmake2spm")
    parser.add_argument("--negative-only", action="store_true")
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="cmake2spm-sqlite-") as tmp:
        verify(Path(tmp).resolve(), options.converter.resolve(), options.negative_only)
