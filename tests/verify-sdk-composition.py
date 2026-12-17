"""Verify public source and binary headers with two kinds of private INTERFACE links."""
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import tempfile
from sdk_binary_fixture import bundle


from verify_sdk_helpers import write, run


def verify(work):
    src = work / 'Source'
    number = bundle(work, src, 'Number', 19)
    side = bundle(work, src, 'Side', 20)
    shutil.copyfile(src / side / 'libSide.a', write(src, 'Prebuilt/libSide.a', ''))
    recipe = f"""cmake_minimum_required(VERSION 4.5)
project(SDK LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED YES)
set(CMAKE_CXX_EXTENSIONS NO)
add_library(Number::Binary STATIC IMPORTED)
set_target_properties(Number::Binary PROPERTIES
  IMPORTED_LOCATION "${{CMAKE_CURRENT_SOURCE_DIR}}/{number}/libNumber.a"
  INTERFACE_INCLUDE_DIRECTORIES "${{CMAKE_CURRENT_SOURCE_DIR}}/{number}/Headers")
find_library(SIDE NAMES Side PATHS "${{CMAKE_CURRENT_SOURCE_DIR}}/Prebuilt" NO_DEFAULT_PATH REQUIRED)
add_library(BinWrapper INTERFACE)
target_link_libraries(BinWrapper INTERFACE "${{SIDE}}")
target_include_directories(BinWrapper INTERFACE "{side}/Headers")
add_library(Detail INTERFACE)
target_include_directories(Detail INTERFACE detail)
add_library(Low STATIC low/low.cpp)
target_include_directories(Low PUBLIC low/include)
if(DISABLE_PUBLIC)
  target_link_libraries(Low PRIVATE Number::Binary)
  target_include_directories(Low PUBLIC "{number}/Headers")
else()
  target_link_libraries(Low PUBLIC Number::Binary)
endif()
add_library(Top STATIC top/top.cpp)
target_include_directories(Top PUBLIC top/include)
target_link_libraries(Top PUBLIC Low)
target_link_libraries(Top PRIVATE BinWrapper Detail)
if(MANUAL_BINARY_INCLUDE)
  target_include_directories(Top BEFORE PRIVATE "{side}/Headers")
endif()
"""
    write(src, 'CMakeLists.txt', recipe)
    write(src, 'low/include/low/Value.hpp', '#pragma once\n#include <Number.h>\nint low_value();\n')
    write(src, 'low/low.cpp', '#include <low/Value.hpp>\nint low_value() { return number_value(); }\n')
    write(src, 'detail/Detail.hpp', '#pragma once\ninline constexpr int detail = 3;\n')
    write(src, 'top/include/Top.h',
          '#pragma once\n#ifdef __cplusplus\n#include <low/Value.hpp>\nextern "C" {\n#endif\n'
          'int top_value(void);\n#ifdef __cplusplus\n}\n#endif\n')
    write(src, 'top/top.cpp', '#include <Top.h>\n#include <Detail.hpp>\n#include <Side.h>\n'
                             'int top_value() { return low_value() + side_value() + detail; }\n')
    mapping = write(work, 'map.json', json.dumps({
        'Number::Binary': {'binaryTarget': {'path': 'Vendor/Number.xcframework'}},
        'file:Prebuilt/libSide.a': {'binaryTarget': {'path': 'Vendor/Side.xcframework'}},
    }))
    bin = Path(__file__).resolve().parents[1] / 'build/cmake2spm'
    cmd = [bin, src, 'Top', '--headers', 'top/include', '--package-map', mapping,
           '--export-dependency-headers', '--private-interfaces', '--forward-private-interfaces']
    if platform.system() != 'Darwin':
        cmd += ['-DCMAKE_OSX_ARCHITECTURES=arm64']
    staged = work / 'Staged'
    preview = run(*cmd, '--print-manifest')
    run(*cmd, '--stage-dir', staged)
    assert (staged / 'Package.swift').read_text() == preview
    assert str(work) not in preview
    assert (staged / 'SwiftPMHeaders/Low/low/Value.hpp').is_file()
    model = json.loads(run('swift', 'package', '--package-path', staged, 'dump-package'))
    graph = {target['name']: sorted(edge['byName'][0] for edge in target['dependencies'])
             for target in model['targets']}
    assert graph == {'Top': ['Low', 'Side'], 'Low': ['Number'], 'Number': [], 'Side': []}, graph

    neg = work / 'Rejected'
    for flag, diagnostic in [
        ('-DDISABLE_PUBLIC=ON', 'XCFramework headers must come from a proven direct CMake link'),
        ('-DMANUAL_BINARY_INCLUDE=ON', 'Forwarded XCFramework headers must come from the proven PRIVATE INTERFACE link'),
    ]:
        result = subprocess.run([*cmd, flag, '--stage-dir', neg], capture_output=True, text=True)
        assert result.returncode and not neg.exists() and diagnostic in result.stderr, result.stderr
    with (src / 'Prebuilt/libSide.a').open('ab') as f:
        f.write(b'wrong archive')
    result = subprocess.run([*cmd, '--stage-dir', neg], capture_output=True, text=True)
    assert result.returncode and not neg.exists() and 'raw archive differs' in result.stderr, result.stderr

    if platform.system() == 'Darwin':
        (staged / 'CMakeLists.txt').unlink()
        app = work / 'App'
        write(app, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(name: "Fixture", path: "../Staged")],
    targets: [.executableTarget(name: "Smoke", dependencies: [.product(name: "Top", package: "Fixture")],
                               swiftSettings: [.interoperabilityMode(.Cxx)])],
    cxxLanguageStandard: .cxx20)
""")
        write(app, 'Sources/Smoke/main.swift', 'import Top\nprecondition(top_value() == 42)\nprint("ok")\n')
        denied = write(work, 'deny/cmake', '#!/bin/sh\nexit 121\n')
        denied.chmod(0o755)
        env = {**os.environ, 'PATH': str(denied.parent) + os.pathsep + os.environ['PATH']}
        for mode in ('debug', 'release'):
            assert run('swift', 'run', '--package-path', app, '-c', mode, 'Smoke', env=env).strip() == 'ok'
    print('PASS: combined SDK conversion and SwiftPM manifest' +
          (' with native execution' if platform.system() == 'Darwin' else ' (macOS binaries not executed)'))


with tempfile.TemporaryDirectory(prefix='cmake2spm-sdk-composed-') as d:
    verify(Path(d).resolve())
