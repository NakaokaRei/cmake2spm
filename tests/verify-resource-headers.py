"""A snapshot resource and a configure output compose with two local header workflows."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def write(root, path, value):
    result = root / path
    result.parent.mkdir(parents=True, exist_ok=True)
    result.write_text(value)
    return result


def run(*cmd, **kw):
    result = subprocess.run(cmd, text=True, capture_output=True, **kw)
    if result.returncode:
        raise RuntimeError(result.stdout + result.stderr)
    return result.stdout


def verify(work):
    source = work / 'source'
    staged = work / 'Staged'
    write(source, 'CMakeLists.txt', """cmake_minimum_required(VERSION 4.2)
project(ResourceHeaders LANGUAGES C)
add_custom_target(make-definitions ALL
  COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_CURRENT_SOURCE_DIR}/utility-ran")
add_library(Reader STATIC reader.c)
target_include_directories(Reader PUBLIC include PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_dependencies(Reader make-definitions)
configure_file(config.in generated/config.h @ONLY)
configure_file(output.in runtime/output.txt @ONLY)
file(WRITE "${CMAKE_CURRENT_SOURCE_DIR}/base.txt" "changed during configure")
""")
    write(source, 'include/API.h', 'int read_value(void);\n')
    write(source, 'include/detail/definition.h', '#define PREBUILT 20\n')
    write(source, 'config.in', '#define CONFIGURED @VAL@\n')
    write(source, 'output.in', 'configured: @VAL@\n')
    write(source, 'base.txt', 'original\n')
    write(source, 'reader.c', '#include <detail/definition.h>\n#include <config.h>\n'
                              'int read_value(void) { return PREBUILT + CONFIGURED; }\n')
    cmd = [ROOT / 'build/cmake2spm', source, 'Reader', '--headers', 'include',
           '--resource', 'base.txt', '--configured-resource', 'runtime/output.txt',
           '--prebuilt-header', 'make-definitions=include/detail/definition.h',
           '--generated-header', 'generated/config.h', '-DVAL=22']
    preview = run(*cmd, '--print-manifest')
    run(*cmd, '--stage-dir', staged)
    assert (staged / 'Package.swift').read_text() == preview
    assert (source / 'base.txt').read_bytes() == b'original\n'
    assert (staged / 'SwiftPMResources/Data/base.txt').read_bytes() == b'original\n'
    assert (staged / 'SwiftPMResources/Data/runtime/output.txt').read_bytes() == b'configured: 22\n'
    assert not (staged / 'utility-ran').exists() and not (source / 'utility-ran').exists()
    for incorrect, expected in [
        (['--generated-header', 'generated/missing.h'], 'Missing generated header'),
        (['--prebuilt-header', 'make-definitions=missing.h'], 'must already exist'),
        (['--generated-source', 'generated/missing.c'], 'without external dependencies or generated C/C++ sources'),
    ]:
        result = subprocess.run([*cmd, *incorrect, '--stage-dir', work / 'Rejected'], text=True, capture_output=True)
        assert result.returncode and expected in result.stderr and not (work / 'Rejected').exists(), result.stderr
    (staged / 'CMakeLists.txt').unlink()
    app = work / 'App'
    write(app, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../Staged")],
  targets: [.executableTarget(name: "Smoke", dependencies: [
    .product(name: "Reader", package: "Staged"), .product(name: "ReaderResources", package: "Staged")
  ])])
""")
    write(app, 'Sources/Smoke/main.swift', '''import Foundation
import Reader
import ReaderResources
precondition(read_value() == 42)
let base = Resources.directory!
let a = try String(contentsOf: base.appendingPathComponent("base.txt"), encoding: .utf8)
let b = try String(contentsOf: base.appendingPathComponent("runtime/output.txt"), encoding: .utf8)
precondition(a == "original\\n" && b == "configured: 22\\n")
''')
    denied = write(work, 'no-cmake/cmake', '#!/bin/sh\nexit 99\n')
    denied.chmod(0o755)
    env = {**os.environ, 'PATH': str(denied.parent) + os.pathsep + os.environ['PATH']}
    for config in ('debug', 'release'):
        run('swift', 'run', '--package-path', app, '-c', config, 'Smoke', env=env)
    print('PASS: explicit and configure-time resources with local configure-generated and prebuilt headers')


with tempfile.TemporaryDirectory(prefix='cmake2spm-resource-headers-') as scratch:
    verify(Path(scratch).resolve())
