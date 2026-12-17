"""Verify resource products coexist with an explicitly mapped static XCFramework."""
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import tempfile
from sdk_binary_fixture import bundle
from verify_sdk_helpers import write, run

ROOT = Path(__file__).resolve().parents[1]


def verify(work):
    source = work / 'Source'
    sliced = bundle(work, source, 'Number', 19)
    write(source, 'CMakeLists.txt', f"""cmake_minimum_required(VERSION 4.2)
project(MappedResource LANGUAGES C)
add_library(Number::Binary STATIC IMPORTED)
set_target_properties(Number::Binary PROPERTIES
  IMPORTED_LOCATION "${{CMAKE_CURRENT_SOURCE_DIR}}/{sliced}/libNumber.a"
  INTERFACE_INCLUDE_DIRECTORIES "${{CMAKE_CURRENT_SOURCE_DIR}}/{sliced}/Headers")
add_library(Reader STATIC reader.c)
target_include_directories(Reader PUBLIC include)
target_link_libraries(Reader PRIVATE Number::Binary)
configure_file(runtime.in runtime/config.txt @ONLY)
""")
    write(source, 'include/API.h', 'int read_value(void);\n')
    write(source, 'reader.c', '#include <Number.h>\nint read_value(void) { return number_value(); }\n')
    write(source, 'runtime.in', 'configured: @VAL@\n')
    data = bytes([0, 93, 128, 255])
    write(source, 'model.onnx', '').write_bytes(data)
    mapped = write(work, 'mapping.json', json.dumps({
        'Number::Binary': {'binaryTarget': {'path': 'Vendor/Number.xcframework'}}
    }))
    cmd = [ROOT / 'build/cmake2spm', source, 'Reader', '--headers', 'include',
           '--resource', 'model.onnx', '--resource-extension', '.onnx',
           '--configured-resource', 'runtime/config.txt', '-DVAL=23']
    if platform.system() != 'Darwin':
        cmd += ['-DCMAKE_OSX_ARCHITECTURES=arm64']
    staged = work / 'Staged'
    extra = ['--package-map', mapped]
    preview = run(*cmd, *extra, '--print-manifest')
    run(*cmd, *extra, '--stage-dir', staged)
    assert (staged / 'Package.swift').read_text() == preview
    assert (staged / 'SwiftPMResources/Data/model.onnx').read_bytes() == data
    spec = json.loads(run('swift', 'package', '--package-path', staged, 'dump-package'))
    assert {p['name'] for p in spec['products']} == {'Reader', 'ReaderResources'}
    targets = {target['name']: target for target in spec['targets']}
    assert targets['Number']['type'] == 'binary'
    assert [d['byName'][0] for d in targets['Reader']['dependencies']] == ['Number']
    assert not targets['ReaderResources']['dependencies']
    assert targets['ReaderResources']['resources'][0]['path'] == 'Data'

    def reject(extra, expected):
        out = work / 'Rejected'
        result = subprocess.run([*cmd, *extra, '--stage-dir', out], text=True, capture_output=True)
        assert result.returncode and expected in result.stderr and not out.exists(), result.stderr

    reject([*extra, '--resource', 'Vendor/Number.xcframework/Info.plist', '--resource-extension', '.plist'],
           'overlaps an XCFramework mapping')
    package = write(work, 'pkg.json', '{"Number::Binary":{"url":"https://example.com/Number.git","version":"1.0.0","product":"Number"}}')
    reject(['--package-map', package], 'not Swift package products')
    write(work, 'verification.zip', '')
    remote = write(work, 'remote.json', json.dumps({
        'Number::Binary': {'binaryTarget': {'path': 'Vendor/Number.xcframework',
            'url': 'https://example.com/Number.zip', 'checksum': '0' * 64,
            'verificationZip': 'verification.zip'}}
    }))
    reject(['--package-map', remote], 'require a local XCFramework binaryTarget mapping')
    build_file = source / 'CMakeLists.txt'
    original = build_file.read_text()
    shutil.copyfile(source / sliced / 'libNumber.a', source / 'Linked.a')
    build_file.write_text(original.replace(f'{sliced}/libNumber.a', 'Linked.a'))
    reject([*extra, '--resource', 'Linked.a', '--resource-extension', '.a'],
           'overlaps a linked binary archive')
    build_file.write_text(original)
    # Case-insensitive collision between the resource product target and a mapped binary.
    old = source / 'Vendor/Number.xcframework'
    shutil.copytree(old, source / 'Vendor/readerresources.xcframework')
    cmake = source / 'CMakeLists.txt'
    original = cmake.read_text()
    cmake.write_text(original.replace('Vendor/Number.xcframework', 'Vendor/readerresources.xcframework'))
    collision = write(work, 'collision.json', mapped.read_text().replace('Vendor/Number.xcframework',
                                                                         'Vendor/readerresources.xcframework'))
    reject(['--package-map', collision], 'collides with a mapped binary target')
    cmake.write_text(original)

    if platform.system() == 'Darwin':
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
precondition(read_value() == 19)
let root = Resources.directory!
let model = try Data(contentsOf: root.appendingPathComponent("model.onnx"))
let cfg = try String(contentsOf: root.appendingPathComponent("runtime/config.txt"), encoding: .utf8)
precondition(Array(model) == [0, 93, 128, 255] && cfg == "configured: 23\\n")
''')
        denied = write(work, 'no-cmake/cmake', '#!/bin/sh\nexit 99\n')
        denied.chmod(0o755)
        env = {**os.environ, 'PATH': str(denied.parent) + os.pathsep + os.environ['PATH']}
        for config in ('debug', 'release'):
            run('swift', 'run', '--package-path', app, '-c', config, 'Smoke', env=env)
    print('PASS: resource and binary products compose' +
          (' through an executed Swift consumer' if platform.system() == 'Darwin' else ' in SwiftPM manifest only'))


with tempfile.TemporaryDirectory(prefix='cmake2spm-resource-binary-') as work:
    verify(Path(work).resolve())
