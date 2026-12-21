"""Build a separate Swift/C++ client for a generated public/private source graph."""
from pathlib import Path
import os
import subprocess
import tempfile
from verify_sdk_helpers import write, run


def verify(work):
    src = work / 'Source'
    write(src, 'CMakeLists.txt', """cmake_minimum_required(VERSION 4.5)
project(SDK LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED YES)
set(CMAKE_CXX_EXTENSIONS NO)
add_library(Public STATIC public/public.cpp)
target_include_directories(Public PUBLIC public/include)
add_library(Side STATIC side/side.cpp)
target_include_directories(Side PUBLIC side/include)
add_library(Forward INTERFACE)
target_link_libraries(Forward INTERFACE Side)
add_library(Detail INTERFACE)
target_include_directories(Detail INTERFACE detail)
add_library(Top STATIC top/top.cpp)
target_include_directories(Top PUBLIC top/include)
target_link_libraries(Top PUBLIC Public PRIVATE Forward Detail)
""")
    write(src, 'public/include/api/Types.hpp', '#pragma once\nstruct Input { int value; };\nint public_value(Input);\n')
    write(src, 'public/public.cpp', '#include <api/Types.hpp>\nint public_value(Input in) { return in.value; }\n')
    write(src, 'side/include/PrivateSide.hpp', '#pragma once\nint side();\n')
    write(src, 'side/side.cpp', '#include <PrivateSide.hpp>\nint side() { return 11; }\n')
    write(src, 'detail/Detail.hpp', '#pragma once\ninline constexpr int detail = 2;\n')
    write(src, 'top/include/Top.h',
          '#pragma once\n#ifdef __cplusplus\n#include <api/Types.hpp>\nextern "C" {\n#endif\n'
          'int answer(void);\n#ifdef __cplusplus\n}\n#endif\n')
    write(src, 'top/top.cpp', '#include <Top.h>\n#include <PrivateSide.hpp>\n#include <Detail.hpp>\n'
                             'int answer() { return public_value({29}) + side() + detail; }\n')
    bin = Path(__file__).resolve().parents[1] / 'build/cmake2spm'
    cmd = [bin, src, 'Top', '--headers', 'top/include', '--export-dependency-headers',
           '--private-interfaces', '--forward-private-interfaces']
    staged = work / 'Staged'
    preview = run(*cmd, '--print-manifest')
    run(*cmd, '--stage-dir', staged)
    assert (staged / 'Package.swift').read_text() == preview
    assert (staged / 'SwiftPMHeaders/Public/api/Types.hpp').is_file()
    assert not list((staged / 'SwiftPMHeaders').rglob('PrivateSide.hpp'))
    assert not list((staged / 'SwiftPMHeaders').rglob('Detail.hpp'))
    (staged / 'CMakeLists.txt').unlink()
    app = work / 'App'
    write(app, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(name: "Fixture", path: "../Staged")],
    targets: [.executableTarget(name: "Smoke", dependencies: [.product(name: "Top", package: "Fixture")],
                                swiftSettings: [.interoperabilityMode(.Cxx)]),
              .executableTarget(name: "Native", dependencies: [.product(name: "Top", package: "Fixture")])],
    cxxLanguageStandard: .cxx20)
""")
    write(app, 'Sources/Smoke/main.swift', 'import Top\nprecondition(answer() == 42)\nprint("ok")\n')
    write(app, 'Sources/Native/main.cpp', '#include <Top.h>\n'
          '#if __has_include(<PrivateSide.hpp>) || __has_include(<Detail.hpp>)\n'
          '#error PRIVATE include leaked\n#endif\n'
          'int main() { Input in{42}; return answer() == in.value ? 0 : 1; }\n')
    denied = write(work, 'deny/cmake', '#!/bin/sh\nexit 121\n')
    denied.chmod(0o755)
    env = {**os.environ, 'PATH': str(denied.parent) + os.pathsep + os.environ['PATH']}
    for mode in ('debug', 'release'):
        assert run('swift', 'run', '--package-path', app, '-c', mode, 'Smoke', env=env).strip() == 'ok'
        run('swift', 'run', '--package-path', app, '-c', mode, 'Native', env=env)
    print('PASS: generated Swift and C++ consumers use public source headers without private include leakage')


def verify_direct_public_source(work):
    src = work / 'DirectPublic'
    write(src, 'CMakeLists.txt', """cmake_minimum_required(VERSION 4.5)
project(DirectPublic LANGUAGES C)
add_library(Child STATIC child/src/child.c)
target_include_directories(Child PUBLIC child/include)
add_library(Root STATIC root/src/root.c)
target_include_directories(Root PUBLIC root/include)
target_link_libraries(Root PUBLIC Child)
""")
    write(src, 'child/include/child/Types.h',
          '#pragma once\ntypedef struct { int value; } ChildInput;\nint child_value(ChildInput input);\n')
    write(src, 'child/src/child.c', '#include <child/Types.h>\nint child_value(ChildInput i) { return i.value; }\n')
    write(src, 'root/include/Root.h', '#pragma once\n#include <child/Types.h>\nint root_value(ChildInput input);\n')
    write(src, 'root/src/root.c', '#include <Root.h>\nint root_value(ChildInput i) { return child_value(i) + 1; }\n')
    command = [Path(__file__).resolve().parents[1] / 'build/cmake2spm', src, 'Root',
               '--headers', 'root/include', '--export-dependency-headers']
    staged = work / 'DirectPublicStaged'
    manifest = run(*command, '--print-manifest')
    run(*command, '--stage-dir', staged)
    assert (staged / 'Package.swift').read_text() == manifest
    assert '.library(name: "Root"' in manifest and '.library(name: "Child"' not in manifest, manifest
    assert (staged / 'SwiftPMHeaders/Child/child/Types.h').read_bytes() == (
        src / 'child/include/child/Types.h').read_bytes()
    (staged / 'CMakeLists.txt').unlink()
    app = work / 'DirectPublicApp'
    write(app, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "DirectPublicApp", dependencies: [.package(name: "SDK", path: "../DirectPublicStaged")],
    targets: [.executableTarget(name: "Smoke", dependencies: [.product(name: "Root", package: "SDK")])])
""")
    write(app, 'Sources/Smoke/main.swift', 'import Root\nprecondition(root_value(ChildInput(value: 41)) == 42)\n')
    for mode in ('debug', 'release'):
        run('swift', 'run', '--package-path', app, '-c', mode, 'Smoke')

    rejected = work / 'DirectPublicNarrowRejected'
    result = subprocess.run([*command, '--narrow-target-path', '--stage-dir', rejected],
                            text=True, capture_output=True)
    assert result.returncode != 0 and '--narrow-target-path requires' in result.stderr, result.stderr
    assert not rejected.exists() and not (src / 'Package.swift').exists()
    print('PASS: Swift imports a public C dependency type; narrow composition is rejected without output')


with tempfile.TemporaryDirectory(prefix='cmake2spm-sdk-source-') as d:
    verify(Path(d).resolve())
    verify_direct_public_source(Path(d).resolve())
