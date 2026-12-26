"""Build a separate Swift/C++ client for a generated public/private source graph."""
from pathlib import Path
import json
import os
import shutil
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

    narrowed = work / 'DirectPublicNarrow'
    narrow_command = [*command, '--narrow-target-path']
    narrow_manifest = run(*narrow_command, '--print-manifest')
    run(*narrow_command, '--stage-dir', narrowed)
    assert (narrowed / 'Package.swift').read_text() == narrow_manifest
    assert '.library(name: "Root"' in narrow_manifest and '.library(name: "Child"' not in narrow_manifest, narrow_manifest
    for base, name, header in [('root', 'Root', 'Root.h'), ('child', 'Child', 'child/Types.h')]:
        assert f'path: "{base}"' in narrow_manifest, narrow_manifest
        assert f'publicHeadersPath: "SwiftPMHeaders/{name}"' in narrow_manifest, narrow_manifest
        assert (narrowed / base / 'SwiftPMHeaders' / name / header).read_bytes() == (
            src / base / 'include' / header).read_bytes()
        # The consumers must use copied public headers, not the original layout.
        shutil.rmtree(narrowed / base / 'include')
    assert '.headerSearchPath(' not in narrow_manifest and not (narrowed / 'SwiftPMHeaders').exists()
    (narrowed / 'CMakeLists.txt').unlink()
    narrow_app = work / 'DirectPublicNarrowApp'
    write(narrow_app, 'Package.swift', (app / 'Package.swift').read_text().replace(
        '../DirectPublicStaged', '../DirectPublicNarrow').replace(
        '.executableTarget(name: "Smoke", dependencies: [.product(name: "Root", package: "SDK")])',
        '.executableTarget(name: "Smoke", dependencies: [.product(name: "Root", package: "SDK")]), '
        '.executableTarget(name: "CSmoke", dependencies: [.product(name: "Root", package: "SDK")])'))
    write(narrow_app, 'Sources/Smoke/main.swift', (app / 'Sources/Smoke/main.swift').read_text())
    write(narrow_app, 'Sources/CSmoke/main.c', '#include <Root.h>\nint main(void) { return root_value((ChildInput){41}) != 42; }\n')
    for mode in ('debug', 'release'):
        for executable in ('Smoke', 'CSmoke'):
            run('swift', 'run', '--package-path', narrow_app, '-c', mode, executable)

    def reject_narrow(reason):
        rejected = work / 'DirectPublicNarrowRejected'
        result = subprocess.run([*narrow_command, '--stage-dir', rejected], text=True, capture_output=True)
        assert result.returncode != 0 and reason in result.stderr, result.stderr
        assert not rejected.exists() and not (src / 'Package.swift').exists()

    write(src, 'child/swiftpmheaders/Existing.h', '/* keep this file */\n')
    reject_narrow('Narrow PUBLIC dependency header directory already exists')
    assert (src / 'child/swiftpmheaders/Existing.h').is_file()
    shutil.rmtree(src / 'child/swiftpmheaders')
    cmake = (src / 'CMakeLists.txt').read_text()
    write(src, 'CMakeLists.txt', cmake.replace('Root PUBLIC Child', 'Root PRIVATE Child'))
    reject_narrow('No direct PUBLIC CMake link')
    write(src, 'CMakeLists.txt', cmake + 'target_include_directories(Root BEFORE PRIVATE child/include)\n')
    reject_narrow('PUBLIC includes from the proven direct CMake link')
    print('PASS: one direct PUBLIC static C dependency can use narrowed paths in Swift and C')




def verify_public_diamond_probe(work):
    """Measure CMake and SwiftPM behavior before broadening conversion."""
    src = work / 'PublicDiamond'
    links = {'Leaf': (), 'Left': ('Leaf',), 'Right': ('Leaf',), 'Root': ('Left', 'Right')}
    cmake = ['cmake_minimum_required(VERSION 4.5)', 'project(PublicDiamond LANGUAGES C)']
    for name, children in links.items():
        prefix = name.lower()
        cmake.extend([f'add_library({name} STATIC {prefix}/src/{prefix}.c)',
                      f'target_include_directories({name} PUBLIC {prefix}/include)'])
        for child in children:
            cmake.append(f'target_link_libraries({name} PUBLIC {child})')
    write(src, 'CMakeLists.txt', '\n'.join(cmake) + '\n')
    headers = {
        'Leaf': '#pragma once\ntypedef struct { int value; } PublicInput;\nint leaf_value(PublicInput input);\n',
        'Left': '#pragma once\n#include <leaf/Leaf.h>\nint left_value(PublicInput input);\n',
        'Right': '#pragma once\n#include <leaf/Leaf.h>\nint right_value(PublicInput input);\n',
        'Root': '#pragma once\n#include <left/Left.h>\n#include <right/Right.h>\nint root_value(PublicInput input);\n',
    }
    expressions = {
        'Leaf': 'input.value', 'Left': 'leaf_value(input) + 1',
        'Right': 'leaf_value(input) + 2', 'Root': 'left_value(input) + right_value(input)',
    }
    for name in links:
        prefix = name.lower()
        write(src, f'{prefix}/include/{prefix}/{name}.h', headers[name])
        write(src, f'{prefix}/src/{prefix}.c',
              f'#include <{prefix}/{name}.h>\nint {prefix}_value(PublicInput input) {{ return {expressions[name]}; }}\n')
    write(src, 'native.c',
          '#include <root/Root.h>\nint main(void) { return root_value((PublicInput){20}) != 43; }\n')
    write(src, 'CMakeLists.txt', '\n'.join(cmake) + '\nadd_executable(Native native.c)\n'
          'target_link_libraries(Native PRIVATE Root)\n')
    build = work / 'PublicDiamondBuild'
    write(build, '.cmake/api/v1/query/codemodel-v2', '')
    run('cmake', '-S', src, '-B', build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release')
    run('cmake', '--build', build, '--target', 'Native')
    run(build / 'Native')
    reply = build / '.cmake/api/v1/reply'
    (index_path,) = reply.glob('index-*.json')
    index = json.loads(index_path.read_text())
    codemodel = json.loads((reply / index['reply']['codemodel-v2']['jsonFile']).read_text())
    (configuration,) = codemodel['configurations']
    targets = {ref['name']: json.loads((reply / ref['jsonFile']).read_text()) for ref in configuration['targets']}
    id_to_name = {target['id']: name for name, target in targets.items()}
    expected = {
        'Leaf': ['leaf/include'],
        'Left': ['left/include', 'leaf/include'],
        'Right': ['right/include', 'leaf/include'],
        'Root': ['root/include', 'left/include', 'leaf/include', 'right/include'],
    }
    for name, target in sorted(targets.items()):
        if name not in links:
            continue
        (group,) = target['compileGroups']
        assert group['language'] == 'C'
        graph = target['backtraceGraph']
        includes = []
        for include in group['includes']:
            assert not include.get('isSystem') and 'languages' not in include, include
            relative = Path(include['path']).relative_to(src).as_posix()
            node = graph['nodes'][include['backtrace']] if 'backtrace' in include else {}
            command = graph['commands'][node['command']] if 'command' in node else None
            includes.append((relative, command, node.get('line')))
        # Do not treat CMake's duplicate-path suppression as proof of a unique edge.
        assert sorted(x[0] for x in includes) == sorted(expected[name]), (name, includes)
        print(f'PUBLIC source diamond {name} includes: {includes}')
        for key in ('linkLibraries', 'interfaceLinkLibraries', 'compileDependencies', 'interfaceCompileDependencies'):
            edges = []
            for edge in target.get(key, []):
                node = graph['nodes'][edge['backtrace']] if 'backtrace' in edge else {}
                id_label = id_to_name.get(edge.get('id'), '<other>')
                edges.append((id_label, 'fromDependency' in edge, node.get('line')))
            print(f'PUBLIC source diamond {name} {key}: {edges}')

    # This is a hand-written reference manifest, not converter output. Prove
    # SwiftPM can carry the type to consumers without access to the CMake tree.
    package = work / 'HandwrittenPublicDiamond'
    targets_text = []
    for name, children in links.items():
        prefix = name.lower()
        header_path = f'SwiftPMHeaders/{name}'
        write(package, f'{prefix}/{header_path}/{prefix}/{name}.h', headers[name])
        exports = f'\n  header "Public.h"\n  export *' if name == 'Root' else ''
        write(package, f'{prefix}/{header_path}/module.modulemap',
              f'module {name} {{\n  textual header "{prefix}/{name}.h"{exports}\n}}\n')
        if name == 'Root':
            write(package, f'{prefix}/{header_path}/Public.h', '#include "root/Root.h"\n')
        write(package, f'{prefix}/src/{prefix}.c', (src / f'{prefix}/src/{prefix}.c').read_text())
        targets_text.append(
            f'.target(name: "{name}", dependencies: {json.dumps(children)}, path: "{prefix}", '
            f'sources: ["src/{prefix}.c"], publicHeadersPath: "{header_path}")')
    write(package, 'Package.swift', '''// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "HandwrittenPublicDiamond", products: [.library(name: "Root", targets: ["Root"])],
    targets: [''' + ',\n'.join(targets_text) + '])\n')
    app = work / 'PublicDiamondApp'
    write(app, 'Package.swift', '''// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "PublicDiamondApp",
    dependencies: [.package(name: "SDK", path: "../HandwrittenPublicDiamond")],
    targets: [
        .executableTarget(name: "Smoke", dependencies: [.product(name: "Root", package: "SDK")]),
        .executableTarget(name: "CSmoke", dependencies: [.product(name: "Root", package: "SDK")]),
    ])
''')
    write(app, 'Sources/Smoke/main.swift', 'import Root\nprecondition(root_value(PublicInput(value: 20)) == 43)\n')
    write(app, 'Sources/CSmoke/main.c',
          '#include <root/Root.h>\nint main(void) { return root_value((PublicInput){20}) != 43; }\n')
    for mode in ('debug', 'release'):
        for exe in ('Smoke', 'CSmoke'):
            run('swift', 'run', '--package-path', app, '-c', mode, exe)
    print('PASS: SwiftPM consumes a handwritten PUBLIC static C diamond in Swift and C')

    staged = work / 'GeneratedPublicDiamond'
    generator = [Path(__file__).resolve().parents[1] / 'build/cmake2spm', src, 'Root',
                 '--headers', 'root/include', '--export-dependency-headers', '--narrow-target-path']
    manifest = run(*generator, '--print-manifest')
    run(*generator, '--stage-dir', staged)
    assert (staged / 'Package.swift').read_text() == manifest
    assert manifest.count('.library(name:') == 1 and '.library(name: "Root"' in manifest, manifest
    assert '.headerSearchPath(' not in manifest and not (staged / 'SwiftPMHeaders').exists()
    manifest_targets = manifest.split('    targets: [\n', 1)[1]
    for name in links:
        prefix = name.lower()
        assert manifest_targets.count(f'            name: "{name}",\n') == 1, manifest
        assert f'path: "{prefix}"' in manifest, manifest
        exported = staged / prefix / 'SwiftPMHeaders' / name / prefix / f'{name}.h'
        assert exported.read_text() == headers[name]
        shutil.rmtree(staged / prefix / 'include')
    (staged / 'CMakeLists.txt').unlink()
    generated_app = work / 'GeneratedPublicDiamondApp'
    for relative in ('Package.swift', 'Sources/Smoke/main.swift', 'Sources/CSmoke/main.c'):
        write(generated_app, relative, (app / relative).read_text().replace(
            '../HandwrittenPublicDiamond', '../GeneratedPublicDiamond'))
    for mode in ('debug', 'release'):
        for exe in ('Smoke', 'CSmoke'):
            run('swift', 'run', '--package-path', generated_app, '-c', mode, exe)
    # A private edge must not cause another path's shared root to make its
    # otherwise private public headers visible to external consumers.
    cmake_path = src / 'CMakeLists.txt'
    original = cmake_path.read_text()
    cmake_path.write_text(original.replace('Root PUBLIC Right', 'Root PRIVATE Right'))
    rejected = work / 'PrivateDiamondRejected'
    result = subprocess.run([*generator, '--stage-dir', rejected], text=True, capture_output=True)
    assert result.returncode != 0 and 'graph of local PUBLIC C source dependencies' in result.stderr, result.stderr
    assert not rejected.exists() and not (src / 'Package.swift').exists()
    cmake_path.write_text(original)
    write(src, 'right/include/leaf/Leaf.h', '/* conflicting public header */\n')
    result = subprocess.run([*generator, '--stage-dir', rejected], text=True, capture_output=True)
    assert result.returncode != 0 and 'Conflicting public header path' in result.stderr, result.stderr
    assert not rejected.exists() and not (src / 'Package.swift').exists()
    print('PASS: cmake2spm narrows a PUBLIC static C diamond without duplicating its shared dependency')



def verify_public_private_boundaries(work):
    """Observe the compile and link boundary without changing conversion support."""
    source = work / 'MixedVisibility'
    cmake = """cmake_minimum_required(VERSION 4.5)
project(MixedVisibility LANGUAGES C)
add_library(Detail STATIC detail/src/Detail.c)
target_include_directories(Detail PUBLIC detail/include)
add_library(Mid STATIC mid/src/Mid.c)
target_include_directories(Mid PUBLIC mid/include)
target_link_libraries(Mid PRIVATE Detail)
add_library(Root STATIC root/src/Root.c)
target_include_directories(Root PUBLIC root/include)
target_link_libraries(Root PUBLIC Mid)
add_executable(Native Native.c)
target_link_libraries(Native PRIVATE Root)
"""
    root_h = '#pragma once\n#include <mid/Mid.h>\nint root_value(PublicInput input);\n'
    mid_h = '#pragma once\ntypedef struct { int value; } PublicInput;\nint mid_value(PublicInput input);\n'
    detail_h = '#pragma once\nint hidden_value(void);\n'
    hidden_guard = '#if __has_include(<detail/Hidden.h>)\n#error PRIVATE detail header leaked\n#endif\n'
    root_c = '#include <root/Root.h>\n' + hidden_guard + 'int root_value(PublicInput input) { return mid_value(input); }\n'
    mid_c = '#include <mid/Mid.h>\n#include <detail/Hidden.h>\nint mid_value(PublicInput input) { return input.value + hidden_value(); }\n'
    detail_c = '#include <detail/Hidden.h>\nint hidden_value(void) { return 2; }\n'
    consumer_c = '#include <root/Root.h>\n' + hidden_guard + 'int main(void) { return root_value((PublicInput){40}) != 42; }\n'
    for path, content in {
        'CMakeLists.txt': cmake, 'Native.c': consumer_c,
        'root/include/root/Root.h': root_h, 'root/src/Root.c': root_c,
        'mid/include/mid/Mid.h': mid_h, 'mid/src/Mid.c': mid_c,
        'detail/include/detail/Hidden.h': detail_h, 'detail/src/Detail.c': detail_c,
    }.items():
        write(source, path, content)

    build = work / 'MixedVisibilityBuild'
    write(build, '.cmake/api/v1/query/codemodel-v2', '')
    run('cmake', '-S', source, '-B', build, '-G', 'Ninja')
    run('cmake', '--build', build, '--target', 'Native')
    run(build / 'Native')
    reply = build / '.cmake/api/v1/reply'
    (index_path,) = reply.glob('index-*.json')
    index = json.loads(index_path.read_text())
    codemodel = json.loads((reply / index['reply']['codemodel-v2']['jsonFile']).read_text())
    (configuration,) = codemodel['configurations']
    targets = {ref['name']: json.loads((reply / ref['jsonFile']).read_text()) for ref in configuration['targets']}
    expected_includes = {
        'Root': {'root/include', 'mid/include'},
        'Mid': {'mid/include', 'detail/include'},
        'Detail': {'detail/include'},
        'Native': {'root/include', 'mid/include'},
    }
    for name, expected in expected_includes.items():
        (group,) = targets[name]['compileGroups']
        evaluated = {Path(inc['path']).relative_to(source).as_posix() for inc in group['includes']}
        assert evaluated == expected, (name, evaluated)
    # Native's command line must link all three archives even if Detail's headers
    # were invisible to Native and Root at compile time.
    fragments = [x['fragment'] for x in targets['Native']['link']['commandFragments']]
    for archive in ('libRoot.a', 'libMid.a', 'libDetail.a'):
        assert any(archive in item for item in fragments), fragments

    staged = work / 'MixedVisibilityStaged'
    files = {
        'root/public/root/Root.h': root_h, 'root/src/Root.c': root_c,
        'mid/public/mid/Mid.h': mid_h, 'mid/src/Mid.c': mid_c,
        'mid/private/detail/Hidden.h': detail_h,
        'detail/private/detail/Hidden.h': detail_h, 'detail/src/Detail.c': detail_c,
        'root/public/module.modulemap': 'module Root { header "root/Root.h" export * }\n',
        'mid/public/module.modulemap': 'module Mid { textual header "mid/Mid.h" }\n',
        'detail/public/module.modulemap': 'module Detail {}\n',
    }
    for path, content in files.items():
        write(staged, path, content)
    write(staged, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "VisibilityFixture", products: [
    .library(name: "Root", targets: ["Root"])
], targets: [
    .target(name: "Root", dependencies: ["Mid"], path: "root",
            sources: ["src/Root.c"], publicHeadersPath: "public"),
    .target(name: "Mid", dependencies: ["Detail"], path: "mid",
            sources: ["src/Mid.c"], publicHeadersPath: "public",
            cSettings: [.headerSearchPath("private")]),
    .target(name: "Detail", path: "detail", sources: ["src/Detail.c"],
            publicHeadersPath: "public", cSettings: [.headerSearchPath("private")])
])
""")
    app = work / 'MixedVisibilityConsumer'
    write(app, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "App",
    dependencies: [.package(name: "Fixture", path: "../MixedVisibilityStaged")],
    targets: [
        .executableTarget(name: "SwiftSmoke", dependencies: [.product(name: "Root", package: "Fixture")]),
        .executableTarget(name: "CSmoke", dependencies: [.product(name: "Root", package: "Fixture")])
    ])
""")
    write(app, 'Sources/SwiftSmoke/main.swift',
          'import Root\nprecondition(root_value(PublicInput(value: 40)) == 42)\n')
    write(app, 'Sources/CSmoke/main.c', consumer_c)
    for mode in ('debug', 'release'):
        for executable in ('SwiftSmoke', 'CSmoke'):
            run('swift', 'run', '--package-path', app, '-c', mode, executable)
    command = [Path(__file__).resolve().parents[1] / 'build/cmake2spm',
               source, 'Root', '--headers', 'root/include',
               '--export-dependency-headers', '--narrow-target-path']
    generated = work / 'MixedVisibilityGenerated'
    preview = subprocess.check_output([*command, '--print-manifest'], text=True)
    run(*command, '--stage-dir', generated)
    manifest = (generated / 'Package.swift').read_text()
    assert manifest == preview and manifest.count('.library(name:') == 1, manifest
    assert '.library(name: "Root"' in manifest
    assert 'path: "."' not in manifest and '.headerSearchPath("../' not in manifest
    assert manifest.count('.headerSearchPath("SwiftPMPrivateHeaders/Detail")') == 2, manifest
    for owner in ('mid', 'detail'):
        assert (generated / owner / 'SwiftPMPrivateHeaders/Detail/detail/Hidden.h').read_text() == detail_h
    assert (generated / 'detail/SwiftPMHeaders/Detail/module.modulemap').read_text() == 'module Detail {}\n'
    assert not (generated / 'root/SwiftPMPrivateHeaders').exists()
    for owner in ('root', 'mid', 'detail'):
        shutil.rmtree(generated / owner / 'include')
    (generated / 'CMakeLists.txt').unlink()
    generated_app = work / 'MixedVisibilityGeneratedConsumer'
    write(generated_app, 'Package.swift',
          (app / 'Package.swift').read_text().replace('MixedVisibilityStaged', 'MixedVisibilityGenerated'))
    write(generated_app, 'Sources/SwiftSmoke/main.swift',
          (app / 'Sources/SwiftSmoke/main.swift').read_text())
    write(generated_app, 'Sources/CSmoke/main.c', consumer_c)
    for mode in ('debug', 'release'):
        for executable in ('SwiftSmoke', 'CSmoke'):
            run('swift', 'run', '--package-path', generated_app, '-c', mode, executable)
    for addition, reason in (
        ('target_link_libraries(Root PUBLIC Detail)', 'only proven direct PUBLIC links'),
        ('target_include_directories(Root PRIVATE detail/include)', 'PUBLIC includes from the proven direct CMake link'),
    ):
        write(source, 'CMakeLists.txt', cmake + addition + '\n')
        rejected = work / 'MixedVisibilityRejected'
        result = subprocess.run([*command, '--stage-dir', rejected], text=True, capture_output=True)
        assert result.returncode != 0 and reason in result.stderr, result.stderr
        assert not rejected.exists() and not (source / 'Package.swift').exists()
    print('PASS: cmake2spm stages scoped PRIVATE C leaves without exposing their headers')


def verify_two_private_c_owners(work):
    src = work / 'TwoPrivateOwners'
    cmake = ['cmake_minimum_required(VERSION 4.5)', 'project(Owners LANGUAGES C)']
    def library(target, directory, filename):
        cmake.extend([f'add_library({target} STATIC {directory}/src/{filename})',
                      f'target_include_directories({target} PUBLIC {directory}/include)'])

    def invisible(*roots):
        return ''.join(f'#if __has_include(<{root}/Hidden.h>)\n'
                       f'#error {root} must not be visible\n#endif\n' for root in roots)

    library('Root', 'root', 'Root.c')
    write(src, 'root/include/root/Root.h',
          '#pragma once\n#include <left/Left.h>\n#include <right/Right.h>\n'
          'int root_value(LeftInput left, RightInput right);\n')
    neither = invisible('left-detail', 'right-detail')
    write(src, 'root/src/Root.c', '#include <root/Root.h>\n' + neither +
          'int root_value(LeftInput left, RightInput right) { return left_value(left) + right_value(right); }\n')
    c_client = ('#include <root/Root.h>\n' + neither +
                'int main(void) { return root_value((LeftInput){10}, (RightInput){20}) != 42; }\n')
    write(src, 'Native.c', c_client)
    for name, other, offset in (('Left', 'right', 5), ('Right', 'left', 7)):
        side = name.lower()
        library(name, side, f'{name}.c')
        library(f'{name}Detail', f'{side}-detail', 'Detail.c')
        cmake.extend([f'target_link_libraries({name} PRIVATE {name}Detail)',
                      f'target_link_libraries(Root PUBLIC {name})'])
        write(src, f'{side}/include/{side}/{name}.h',
              f'#pragma once\ntypedef struct {{ int value; }} {name}Input;\n'
              f'int {side}_value({name}Input input);\n')
        write(src, f'{side}/src/{name}.c',
              f'#include <{side}/{name}.h>\n#include <{side}-detail/Hidden.h>\n' +
              invisible(f'{other}-detail') +
              f'int {side}_value({name}Input input) {{ return input.value + {side}_offset(); }}\n')
        write(src, f'{side}-detail/include/{side}-detail/Hidden.h',
              f'#pragma once\nint {side}_offset(void);\n')
        write(src, f'{side}-detail/src/Detail.c',
              f'#include <{side}-detail/Hidden.h>\n' + invisible(f'{other}-detail') +
              f'int {side}_offset(void) {{ return {offset}; }}\n')
    cmake.extend(['add_executable(Native Native.c)', 'target_link_libraries(Native PRIVATE Root)'])
    write(src, 'CMakeLists.txt', '\n'.join(cmake) + '\n')

    build = work / 'TwoPrivateOwnersBuild'
    run('cmake', '-S', src, '-B', build, '-G', 'Ninja')
    run('cmake', '--build', build, '--target', 'Native')
    run(build / 'Native')

    staged = work / 'TwoPrivateOwnersStaged'
    converter = Path(__file__).resolve().parents[1] / 'build/cmake2spm'
    command = [converter, src, 'Root', '--headers', 'root/include',
               '--export-dependency-headers', '--narrow-target-path']
    preview = run(*command, '--print-manifest')
    run(*command, '--stage-dir', staged)
    manifest = (staged / 'Package.swift').read_text()
    assert manifest == preview and manifest.count('.library(name:') == 1, manifest
    assert '.library(name: "Root"' in manifest
    assert not (staged / 'root/SwiftPMPrivateHeaders').exists()
    for name, other in (('Left', 'Right'), ('Right', 'Left')):
        side, detail = name.lower(), f'{name}Detail'
        assert manifest.count(f'.headerSearchPath("SwiftPMPrivateHeaders/{detail}")') == 2, manifest
        for destination in (side, f'{side}-detail'):
            private = staged / destination / 'SwiftPMPrivateHeaders'
            assert (private / f'{detail}/{side}-detail/Hidden.h').is_file()
            assert not (private / f'{other}Detail').exists()
        module_map = staged / f'{side}-detail/SwiftPMHeaders/{detail}/module.modulemap'
        assert module_map.read_text() == f'module {detail} {{}}\n'
    for directory in ('root', 'left', 'right', 'left-detail', 'right-detail'):
        shutil.rmtree(staged / directory / 'include')
    (staged / 'CMakeLists.txt').unlink()

    app = work / 'TwoPrivateOwnersConsumer'
    write(app, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "App",
    dependencies: [.package(name: "Fixture", path: "../TwoPrivateOwnersStaged")],
    targets: [
        .executableTarget(name: "SwiftSmoke", dependencies: [.product(name: "Root", package: "Fixture")]),
        .executableTarget(name: "CSmoke", dependencies: [.product(name: "Root", package: "Fixture")])
    ])
""")
    write(app, 'Sources/SwiftSmoke/main.swift',
          'import Root\nprecondition(root_value(LeftInput(value: 10), RightInput(value: 20)) == 42)\n')
    write(app, 'Sources/CSmoke/main.c', c_client)
    denied = write(work, 'two-private-owners-deny/cmake', '#!/bin/sh\nexit 121\n')
    denied.chmod(0o755)
    environment = {**os.environ, 'PATH': str(denied.parent) + os.pathsep + os.environ['PATH']}
    for mode in ('debug', 'release'):
        for executable in ('SwiftSmoke', 'CSmoke'):
            run('swift', 'run', '--package-path', app, '-c', mode, executable, env=environment)
    print('PASS: generated C package isolates two PRIVATE leaves owned by different PUBLIC targets')


def verify_cpp20_private_leaf_reference(work):
    source = work / 'Cpp20PrivateSource'
    staged = work / 'Cpp20PrivateReference'
    guard = '#if __has_include(<detail/Detail.hpp>)\n#error PRIVATE C++ header escaped\n#endif\n'
    files = {
        'root/src/Root.cpp': '#include <root/Root.hpp>\n' + guard +
                            'int root_answer() { int xs[]{40}; return mid_sum(xs); }\n',
        'mid/src/Mid.cpp': '#include <mid/Mid.hpp>\n#include <detail/Detail.hpp>\n'
                          'int mid_sum(std::span<const int> xs) { return xs.front() + detail_offset(); }\n',
        'detail/src/Detail.cpp': '#include <detail/Detail.hpp>\nint detail_offset() { return 2; }\n',
    }
    exports = {
        'root': ('Root', 'root/Root.hpp',
                 '#pragma once\n#include <mid/Mid.hpp>\nint root_answer();\n'),
        'mid': ('Mid', 'mid/Mid.hpp',
                '#pragma once\n#include <span>\nint mid_sum(std::span<const int> xs);\n'),
    }
    hidden = '#pragma once\nint detail_offset();\n'
    client = ('#include <root/Root.hpp>\n' + guard +
              'int main() { int xs[]{40}; return root_answer() == 42 && mid_sum(xs) == 42 ? 0 : 1; }\n')
    for path, body in files.items():
        write(source, path, body)
        write(staged, path, body)
    for directory, (module, header, contents) in exports.items():
        write(source, f'{directory}/include/{header}', contents)
        write(staged, f'{directory}/public/{header}', contents)
        write(staged, f'{directory}/public/module.modulemap',
              f'module {module} {{ requires cplusplus\nheader "{header}"\nexport *\n}}\n')
    write(source, 'detail/include/detail/Detail.hpp', hidden)
    write(source, 'Native.cpp', client)
    write(source, 'CMakeLists.txt', """cmake_minimum_required(VERSION 4.5)
project(Cpp20Private LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_library(Root STATIC root/src/Root.cpp)
target_include_directories(Root PUBLIC root/include)
add_library(Mid STATIC mid/src/Mid.cpp)
target_include_directories(Mid PUBLIC mid/include)
add_library(Detail STATIC detail/src/Detail.cpp)
target_include_directories(Detail PUBLIC detail/include)
target_link_libraries(Root PUBLIC Mid)
target_link_libraries(Mid PRIVATE Detail)
add_executable(Native Native.cpp)
target_link_libraries(Native PRIVATE Root)
""")
    native = work / 'Cpp20PrivateNative'
    run('cmake', '-S', source, '-B', native, '-G', 'Ninja')
    run('cmake', '--build', native, '--target', 'Native')
    run(native / 'Native')
    converter = Path(__file__).resolve().parents[1] / 'build/cmake2spm'
    write(staged, 'mid/private/detail/Detail.hpp', hidden)
    write(staged, 'detail/private/detail/Detail.hpp', hidden)
    write(staged, 'detail/public/module.modulemap', 'module Detail {}\n')
    write(staged, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Cpp20PrivateReference",
    products: [.library(name: "Root", targets: ["Root"])],
    targets: [
        .target(name: "Root", dependencies: ["Mid"], path: "root",
                sources: ["src/Root.cpp"], publicHeadersPath: "public"),
        .target(name: "Mid", dependencies: ["Detail"], path: "mid",
                sources: ["src/Mid.cpp"], publicHeadersPath: "public", cxxSettings: [.headerSearchPath("private")]),
        .target(name: "Detail", path: "detail",
                sources: ["src/Detail.cpp"], publicHeadersPath: "public", cxxSettings: [.headerSearchPath("private")])
    ],
    cxxLanguageStandard: .cxx20
)
""")
    app = work / 'Cpp20PrivateConsumer'
    write(app, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "App",
    dependencies: [.package(name: "Fixture", path: "../Cpp20PrivateReference")],
    targets: [
        .executableTarget(name: "SwiftSmoke", dependencies: [.product(name: "Root", package: "Fixture")],
                          swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppSmoke", dependencies: [.product(name: "Root", package: "Fixture")])
    ],
    cxxLanguageStandard: .cxx20
)
""")
    write(app, 'Sources/SwiftSmoke/main.swift', 'import Root\nprecondition(root_answer() == 42)\n')
    write(app, 'Sources/CppSmoke/main.cpp', client)
    denied = write(work, 'cpp20-private-deny/cmake', '#!/bin/sh\nexit 121\n')
    denied.chmod(0o755)
    env = {**os.environ, 'PATH': str(denied.parent) + os.pathsep + os.environ['PATH']}
    for mode in ('debug', 'release'):
        for executable in ('SwiftSmoke', 'CppSmoke'):
            run('swift', 'run', '--package-path', app, '-c', mode, executable, env=env)
    print('PASS: C++20 PRIVATE leaf works with scoped headers in a reference package')
    command = [converter, source, 'Root', '--headers', 'root/include',
               '--export-dependency-headers', '--narrow-target-path']
    generated = work / 'Cpp20PrivateGenerated'
    preview = run(*command, '--print-manifest')
    run(*command, '--stage-dir', generated)
    manifest = (generated / 'Package.swift').read_text()
    assert preview == manifest and manifest.count('.library(name:') == 1, manifest
    assert '.library(name: "Root"' in manifest and 'cxxLanguageStandard: .cxx20' in manifest, manifest
    assert manifest.count('.headerSearchPath("SwiftPMPrivateHeaders/Detail")') == 2, manifest
    assert 'cSettings:' not in manifest and 'cxxSettings:' in manifest, manifest
    assert not (generated / 'root/SwiftPMPrivateHeaders').exists()
    for owner in ('mid', 'detail'):
        assert (generated / owner / 'SwiftPMPrivateHeaders/Detail/detail/Detail.hpp').read_text() == hidden
    assert (generated / 'detail/SwiftPMHeaders/Detail/module.modulemap').read_text() == 'module Detail {}\n'
    for owner in ('root', 'mid', 'detail'):
        shutil.rmtree(generated / owner / 'include')
    (generated / 'CMakeLists.txt').unlink()
    generated_consumer = work / 'Cpp20PrivateGeneratedConsumer'
    write(generated_consumer, 'Package.swift',
          (app / 'Package.swift').read_text().replace('Cpp20PrivateReference', 'Cpp20PrivateGenerated'))
    for path in ('Sources/SwiftSmoke/main.swift', 'Sources/CppSmoke/main.cpp'):
        write(generated_consumer, path, (app / path).read_text())
    for mode in ('debug', 'release'):
        for executable in ('SwiftSmoke', 'CppSmoke'):
            run('swift', 'run', '--package-path', generated_consumer, '-c', mode, executable, env=env)

    cmake = (source / 'CMakeLists.txt').read_text()
    # Root and Mid now share Detail. Only implementations may see its headers.
    write(source, 'CMakeLists.txt', cmake + 'target_link_libraries(Root PRIVATE Detail)\n')
    write(source, 'root/src/Root.cpp', '#include <root/Root.hpp>\n#include <detail/Detail.hpp>\n'
          'int root_answer() { int xs[]{40}; return mid_sum(xs) + detail_offset() - 2; }\n')
    run('cmake', '--build', native, '--target', 'Native')
    run(native / 'Native')
    shared = work / 'Cpp20SharedPrivateGenerated'
    preview = run(*command, '--print-manifest')
    run(*command, '--stage-dir', shared)
    manifest = (shared / 'Package.swift').read_text()
    assert preview == manifest and manifest.count('.library(name:') == 1, manifest
    assert manifest.count('name: "Detail"') == 1 and 'cxxLanguageStandard: .cxx20' in manifest, manifest
    assert manifest.count('.headerSearchPath("SwiftPMPrivateHeaders/Detail")') == 3, manifest
    assert 'cSettings:' not in manifest and 'cxxSettings:' in manifest, manifest
    for owner in ('root', 'mid', 'detail'):
        assert (shared / owner / 'SwiftPMPrivateHeaders/Detail/detail/Detail.hpp').read_text() == hidden
        shutil.rmtree(shared / owner / 'include')
    assert (shared / 'detail/SwiftPMHeaders/Detail/module.modulemap').read_text() == 'module Detail {}\n'
    (shared / 'CMakeLists.txt').unlink()
    shared_consumer = work / 'Cpp20SharedPrivateConsumer'
    write(shared_consumer, 'Package.swift',
          (app / 'Package.swift').read_text().replace('Cpp20PrivateReference', 'Cpp20SharedPrivateGenerated'))
    for path in ('Sources/SwiftSmoke/main.swift', 'Sources/CppSmoke/main.cpp'):
        write(shared_consumer, path, (app / path).read_text())
    for mode in ('debug', 'release'):
        for executable in ('SwiftSmoke', 'CppSmoke'):
            run('swift', 'run', '--package-path', shared_consumer, '-c', mode, executable, env=env)
    print('PASS: generated C++20 package isolates shared PRIVATE leaf headers from consumers')

    write(source, 'root/src/Root.cpp', files['root/src/Root.cpp'])
    for extra, diagnostic in (
        ('target_link_libraries(Root PUBLIC Detail)', 'only proven direct PUBLIC links'),
        ('target_include_directories(Root PRIVATE detail/include)', 'PUBLIC includes from the proven direct CMake link'),
        ('target_compile_definitions(Detail PRIVATE INTERNAL_DETAIL=1)', 'PUBLIC C++ definitions or flags'),
    ):
        write(source, 'CMakeLists.txt', cmake + extra + '\n')
        rejected = work / 'Cpp20PrivateRejected'
        result = subprocess.run([*command, '--stage-dir', rejected], text=True, capture_output=True)
        assert result.returncode != 0 and diagnostic in result.stderr, result.stderr
        assert not rejected.exists() and not (source / 'Package.swift').exists()
    print('PASS: generated C++20 package hides PRIVATE leaf headers from Swift and C++ consumers')


def verify_shared_private_c_leaf_reference(work):
    """Prove a shared PRIVATE leaf can link once without exposing its headers."""
    source = work / 'SharedPrivateLeaf'
    cmake = """cmake_minimum_required(VERSION 4.5)
project(SharedPrivateLeaf LANGUAGES C)
add_library(Detail STATIC detail/src/Detail.c)
target_include_directories(Detail PUBLIC detail/include)
add_library(Left STATIC left/src/Left.c)
target_include_directories(Left PUBLIC left/include)
target_link_libraries(Left PRIVATE Detail)
add_library(Right STATIC right/src/Right.c)
target_include_directories(Right PUBLIC right/include)
target_link_libraries(Right PRIVATE Detail)
add_library(Root STATIC root/src/Root.c)
target_include_directories(Root PUBLIC root/include)
target_link_libraries(Root PUBLIC Left Right)
add_executable(Native Native.c)
target_link_libraries(Native PRIVATE Root)
"""
    hidden = '#pragma once\nint hidden_offset(void);\n'
    guard = '#if __has_include(<detail/Hidden.h>)\n#error PRIVATE detail header leaked\n#endif\n'
    root_h = ('#pragma once\n#include <left/Left.h>\n#include <right/Right.h>\n'
              'int root_value(LeftInput left, RightInput right);\n')
    root_c = ('#include <root/Root.h>\n' + guard +
              'int root_value(LeftInput left, RightInput right) { return left_value(left) + right_value(right); }\n')
    client = ('#include <root/Root.h>\n' + guard +
              'int main(void) { return root_value((LeftInput){10}, (RightInput){20}) != 42; }\n')
    files = {'CMakeLists.txt': cmake, 'Native.c': client,
             'root/include/root/Root.h': root_h, 'root/src/Root.c': root_c,
             'detail/include/detail/Hidden.h': hidden,
             'detail/src/Detail.c': '#include <detail/Hidden.h>\nint hidden_offset(void) { return 6; }\n'}
    for name in ('Left', 'Right'):
        side = name.lower()
        files[f'{side}/include/{side}/{name}.h'] = (
            f'#pragma once\ntypedef struct {{ int value; }} {name}Input;\n'
            f'int {side}_value({name}Input input);\n')
        files[f'{side}/src/{name}.c'] = (
            f'#include <{side}/{name}.h>\n#include <detail/Hidden.h>\n'
            f'int {side}_value({name}Input input) {{ return input.value + hidden_offset(); }}\n')
    for path, content in files.items():
        write(source, path, content)

    build = work / 'SharedPrivateLeafBuild'
    write(build, '.cmake/api/v1/query/codemodel-v2', '')
    run('cmake', '-S', source, '-B', build, '-G', 'Ninja')
    run('cmake', '--build', build, '--target', 'Native')
    run(build / 'Native')
    reply = build / '.cmake/api/v1/reply'
    (index_path,) = reply.glob('index-*.json')
    index = json.loads(index_path.read_text())
    codemodel = json.loads((reply / index['reply']['codemodel-v2']['jsonFile']).read_text())
    (configuration,) = codemodel['configurations']
    targets = {ref['name']: json.loads((reply / ref['jsonFile']).read_text()) for ref in configuration['targets']}
    expected = {
        'Root': {'root/include', 'left/include', 'right/include'},
        'Native': {'root/include', 'left/include', 'right/include'},
        'Left': {'left/include', 'detail/include'},
        'Right': {'right/include', 'detail/include'},
        'Detail': {'detail/include'},
    }
    for name, paths in expected.items():
        (group,) = targets[name]['compileGroups']
        includes = {Path(inc['path']).relative_to(source).as_posix() for inc in group['includes']}
        assert includes == paths, (name, includes)

    staged = work / 'SharedPrivateLeafReference'
    for name in ('Root', 'Left', 'Right', 'Detail'):
        side = name.lower()
        write(staged, f'{side}/src/{name}.c', files[f'{side}/src/{name}.c'])
        if name != 'Detail':
            write(staged, f'{side}/public/{side}/{name}.h', files[f'{side}/include/{side}/{name}.h'])
        if name == 'Root':
            module_map = 'module Root { header "root/Root.h" export * }\n'
        elif name == 'Detail':
            module_map = 'module Detail {}\n'
        else:
            module_map = f'module {name} {{ textual header "{side}/{name}.h" }}\n'
        write(staged, f'{side}/public/module.modulemap', module_map)
        if name != 'Root':
            write(staged, f'{side}/private/detail/Hidden.h', hidden)
    write(staged, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "SharedPrivateLeaf", products: [
    .library(name: "Root", targets: ["Root"])
], targets: [
    .target(name: "Root", dependencies: ["Left", "Right"], path: "root",
            sources: ["src/Root.c"], publicHeadersPath: "public"),
    .target(name: "Left", dependencies: ["Detail"], path: "left",
            sources: ["src/Left.c"], publicHeadersPath: "public",
            cSettings: [.headerSearchPath("private")]),
    .target(name: "Right", dependencies: ["Detail"], path: "right",
            sources: ["src/Right.c"], publicHeadersPath: "public",
            cSettings: [.headerSearchPath("private")]),
    .target(name: "Detail", path: "detail", sources: ["src/Detail.c"],
            publicHeadersPath: "public", cSettings: [.headerSearchPath("private")])
])
""")
    app = work / 'SharedPrivateLeafConsumer'
    write(app, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "App",
    dependencies: [.package(name: "Fixture", path: "../SharedPrivateLeafReference")],
    targets: [
        .executableTarget(name: "SwiftSmoke", dependencies: [.product(name: "Root", package: "Fixture")]),
        .executableTarget(name: "CSmoke", dependencies: [.product(name: "Root", package: "Fixture")])
    ])
""")
    write(app, 'Sources/SwiftSmoke/main.swift',
          'import Root\nprecondition(root_value(LeftInput(value: 10), RightInput(value: 20)) == 42)\n')
    write(app, 'Sources/CSmoke/main.c', client)
    denied = write(work, 'shared-private-leaf-deny/cmake', '#!/bin/sh\nexit 121\n')
    denied.chmod(0o755)
    env = {**os.environ, 'PATH': str(denied.parent) + os.pathsep + os.environ['PATH']}
    for mode in ('debug', 'release'):
        for executable in ('SwiftSmoke', 'CSmoke'):
            run('swift', 'run', '--package-path', app, '-c', mode, executable, env=env)
    print('PASS: shared PRIVATE C leaf works with scoped headers in a reference package')

    converter = Path(__file__).resolve().parents[1] / 'build/cmake2spm'
    command = [converter, source, 'Root', '--headers', 'root/include',
               '--export-dependency-headers', '--narrow-target-path']
    generated = work / 'SharedPrivateLeafGenerated'
    preview = run(*command, '--print-manifest')
    run(*command, '--stage-dir', generated)
    manifest = (generated / 'Package.swift').read_text()
    assert preview == manifest and manifest.count('.library(name:') == 1, manifest
    assert '.library(name: "Root"' in manifest
    assert manifest.count('            name: "Detail",\n') == 1, manifest
    assert manifest.count('.headerSearchPath("SwiftPMPrivateHeaders/Detail")') == 3, manifest
    assert not (generated / 'root/SwiftPMPrivateHeaders').exists()
    for owner in ('left', 'right', 'detail'):
        assert (generated / owner / 'SwiftPMPrivateHeaders/Detail/detail/Hidden.h').read_text() == hidden
    assert (generated / 'detail/SwiftPMHeaders/Detail/module.modulemap').read_text() == 'module Detail {}\n'
    for name in ('Root', 'Left', 'Right', 'Detail'):
        side = name.lower()
        path = f'{side}/src/{name}.c'
        assert (generated / path).read_text() == files[path]
        shutil.rmtree(generated / side / 'include')
    (generated / 'CMakeLists.txt').unlink()
    generated_app = work / 'SharedPrivateLeafGeneratedConsumer'
    write(generated_app, 'Package.swift',
          (app / 'Package.swift').read_text().replace('SharedPrivateLeafReference', 'SharedPrivateLeafGenerated'))
    for path in ('Sources/SwiftSmoke/main.swift', 'Sources/CSmoke/main.c'):
        write(generated_app, path, (app / path).read_text())
    for mode in ('debug', 'release'):
        for executable in ('SwiftSmoke', 'CSmoke'):
            run('swift', 'run', '--package-path', generated_app, '-c', mode, executable, env=env)
    for path, content in files.items():
        assert (source / path).read_text() == content, path

    # A PRIVATE dependency must not be declared PUBLIC by another owner, or
    # leak into the root using a bare include path without a verified link.
    for addition, reason in (
        ('target_link_libraries(Root PUBLIC Detail)', 'only proven direct PUBLIC links'),
        ('target_include_directories(Root PRIVATE detail/include)', 'PUBLIC includes from the proven direct CMake link'),
    ):
        write(source, 'CMakeLists.txt', cmake + addition + '\n')
        rejected = work / 'SharedPrivateLeafRejected'
        result = subprocess.run([*command, '--stage-dir', rejected], text=True, capture_output=True)
        assert result.returncode != 0 and reason in result.stderr, result.stderr
        assert not rejected.exists() and not (source / 'Package.swift').exists()
    print('PASS: generated C package isolates shared PRIVATE leaf headers for Swift and C consumers')


def verify_nested_private_c_reference(work):
    """A private implementation can use another private target without forwarding its headers."""
    source = work / 'NestedPrivateSource'
    reference = work / 'NestedPrivateReference'
    cmake = """cmake_minimum_required(VERSION 4.5)
project(NestedPrivate LANGUAGES C)
add_library(Helper STATIC helper/src/Helper.c)
target_include_directories(Helper PUBLIC helper/include)
add_library(Detail STATIC detail/src/Detail.c)
target_include_directories(Detail PUBLIC detail/include)
target_link_libraries(Detail PRIVATE Helper)
add_library(Mid STATIC mid/src/Mid.c)
target_include_directories(Mid PUBLIC mid/include)
target_link_libraries(Mid PRIVATE Detail)
add_library(Root STATIC root/src/Root.c)
target_include_directories(Root PUBLIC root/include)
target_link_libraries(Root PUBLIC Mid)
add_executable(Native Native.c)
target_link_libraries(Native PRIVATE Root)
"""
    def guard(*paths):
        return ''.join(f'#if __has_include(<{path}>)\n#error PRIVATE header escaped: {path}\n#endif\n'
                       for path in paths)

    headers = {
        'root': ('root/Root.h', '#pragma once\n#include <mid/Mid.h>\nint root_value(MidInput input);\n'),
        'mid': ('mid/Mid.h', '#pragma once\ntypedef struct { int value; } MidInput;\nint mid_value(MidInput input);\n'),
        'detail': ('detail/Detail.h', '#pragma once\nint detail_offset(void);\n'),
        'helper': ('helper/Helper.h', '#pragma once\nint helper_offset(void);\n'),
    }
    detail, helper = 'detail/Detail.h', 'helper/Helper.h'
    files = {
        'root/src/Root.c': '#include <root/Root.h>\n' + guard(detail, helper) +
                           'int root_value(MidInput input) { return mid_value(input); }\n',
        'mid/src/Mid.c': '#include <mid/Mid.h>\n#include <detail/Detail.h>\n' + guard(helper) +
                         'int mid_value(MidInput input) { return input.value + detail_offset(); }\n',
        'detail/src/Detail.c': '#include <detail/Detail.h>\n#include <helper/Helper.h>\n' +
                               'int detail_offset(void) { return helper_offset() + 1; }\n',
        'helper/src/Helper.c': '#include <helper/Helper.h>\n' + guard(detail) +
                               'int helper_offset(void) { return 1; }\n',
    }
    client = ('#include <root/Root.h>\n' + guard(detail, helper) +
              'int main(void) { return root_value((MidInput){40}) != 42; }\n')
    write(source, 'CMakeLists.txt', cmake)
    write(source, 'Native.c', client)
    for path, contents in files.items():
        write(source, path, contents)
        write(reference, path, contents)
    for directory, (path, contents) in headers.items():
        write(source, f'{directory}/include/{path}', contents)
        if directory == 'root':
            write(reference, f'{directory}/public/{path}', contents)
            write(reference, f'{directory}/public/module.modulemap', 'module Root { header "root/Root.h" export * }\n')
        elif directory == 'mid':
            write(reference, f'{directory}/public/{path}', contents)
            write(reference, f'{directory}/public/module.modulemap', 'module Mid { textual header "mid/Mid.h" }\n')
        else:
            write(reference, f'{directory}/public/module.modulemap', f'module {directory.title()} {{}}\n')
    for owner, dependency in (('mid', 'detail'), ('detail', 'detail'), ('detail', 'helper'), ('helper', 'helper')):
        path, contents = headers[dependency]
        write(reference, f'{owner}/private/{path}', contents)

    build = work / 'NestedPrivateBuild'
    write(build, '.cmake/api/v1/query/codemodel-v2', '')
    run('cmake', '-S', source, '-B', build, '-G', 'Ninja')
    run('cmake', '--build', build, '--target', 'Native')
    run(build / 'Native')
    reply = build / '.cmake/api/v1/reply'
    (index_path,) = reply.glob('index-*.json')
    index = json.loads(index_path.read_text())
    codemodel = json.loads((reply / index['reply']['codemodel-v2']['jsonFile']).read_text())
    (configuration,) = codemodel['configurations']
    targets = {ref['name']: json.loads((reply / ref['jsonFile']).read_text()) for ref in configuration['targets']}
    expected = {
        'Root': {'root/include', 'mid/include'},
        'Native': {'root/include', 'mid/include'},
        'Mid': {'mid/include', 'detail/include'},
        'Detail': {'detail/include', 'helper/include'},
        'Helper': {'helper/include'},
    }
    for name, paths in expected.items():
        (group,) = targets[name]['compileGroups']
        includes = {Path(inc['path']).relative_to(source).as_posix() for inc in group['includes']}
        assert includes == paths, (name, includes)
    fragments = [link['fragment'] for link in targets['Native']['link']['commandFragments']]
    for archive in ('libRoot.a', 'libMid.a', 'libDetail.a', 'libHelper.a'):
        assert any(archive in part for part in fragments), fragments

    write(reference, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "NestedPrivate", products: [
    .library(name: "Root", targets: ["Root"])
], targets: [
    .target(name: "Root", dependencies: ["Mid"], path: "root",
            sources: ["src/Root.c"], publicHeadersPath: "public"),
    .target(name: "Mid", dependencies: ["Detail"], path: "mid",
            sources: ["src/Mid.c"], publicHeadersPath: "public",
            cSettings: [.headerSearchPath("private")]),
    .target(name: "Detail", dependencies: ["Helper"], path: "detail",
            sources: ["src/Detail.c"], publicHeadersPath: "public",
            cSettings: [.headerSearchPath("private")]),
    .target(name: "Helper", path: "helper", sources: ["src/Helper.c"],
            publicHeadersPath: "public", cSettings: [.headerSearchPath("private")])
])
""")
    consumer = work / 'NestedPrivateConsumer'
    write(consumer, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "App",
    dependencies: [.package(name: "Fixture", path: "../NestedPrivateReference")],
    targets: [
        .executableTarget(name: "SwiftSmoke", dependencies: [.product(name: "Root", package: "Fixture")]),
        .executableTarget(name: "CSmoke", dependencies: [.product(name: "Root", package: "Fixture")])
    ])
""")
    write(consumer, 'Sources/SwiftSmoke/main.swift',
          'import Root\nprecondition(root_value(MidInput(value: 40)) == 42)\n')
    write(consumer, 'Sources/CSmoke/main.c', client)
    denied = write(work, 'nested-private-deny/cmake', '#!/bin/sh\nexit 121\n')
    denied.chmod(0o755)
    env = {**os.environ, 'PATH': str(denied.parent) + os.pathsep + os.environ['PATH']}
    for mode in ('debug', 'release'):
        for executable in ('SwiftSmoke', 'CSmoke'):
            run('swift', 'run', '--package-path', consumer, '-c', mode, executable, env=env)
    print('PASS: nested PRIVATE C dependencies work with target-local headers in a reference package')

    converter = Path(__file__).resolve().parents[1] / 'build/cmake2spm'
    command = [converter, source, 'Root', '--headers', 'root/include',
               '--export-dependency-headers', '--narrow-target-path']
    generated = work / 'NestedPrivateGenerated'
    preview = run(*command, '--print-manifest')
    run(*command, '--stage-dir', generated)
    manifest = (generated / 'Package.swift').read_text()
    assert preview == manifest and manifest.count('.library(name:') == 1, manifest
    assert '.library(name: "Root"' in manifest
    for name in ('Root', 'Mid', 'Detail', 'Helper'):
        assert manifest.count(f'            name: "{name}",\n') == 1, manifest
    assert manifest.count('.headerSearchPath("SwiftPMPrivateHeaders/Detail")') == 2, manifest
    assert manifest.count('.headerSearchPath("SwiftPMPrivateHeaders/Helper")') == 2, manifest
    assert not (generated / 'root/SwiftPMPrivateHeaders').exists()
    for owner, expected_roots in (('mid', {'Detail'}), ('detail', {'Detail', 'Helper'}),
                                  ('helper', {'Helper'})):
        scoped = generated / owner / 'SwiftPMPrivateHeaders'
        assert {path.name for path in scoped.iterdir()} == expected_roots
        for name in expected_roots:
            path, contents = headers[name.lower()]
            assert (scoped / name / path).read_text() == contents
    for name in ('Detail', 'Helper'):
        module_map = generated / name.lower() / 'SwiftPMHeaders' / name / 'module.modulemap'
        assert module_map.read_text() == f'module {name} {{}}\n'
    for path, contents in files.items():
        assert (source / path).read_text() == contents
        assert (generated / path).read_text() == contents
    for directory, (path, contents) in headers.items():
        assert (source / directory / 'include' / path).read_text() == contents
        shutil.rmtree(generated / directory / 'include')
    (generated / 'CMakeLists.txt').unlink()
    assert not (source / 'Package.swift').exists()
    generated_consumer = work / 'NestedPrivateGeneratedConsumer'
    write(generated_consumer, 'Package.swift',
          (consumer / 'Package.swift').read_text().replace('NestedPrivateReference', 'NestedPrivateGenerated'))
    for path in ('Sources/SwiftSmoke/main.swift', 'Sources/CSmoke/main.c'):
        write(generated_consumer, path, (consumer / path).read_text())
    for mode in ('debug', 'release'):
        for executable in ('SwiftSmoke', 'CSmoke'):
            run('swift', 'run', '--package-path', generated_consumer, '-c', mode, executable, env=env)
    for variant, reason in (
        (cmake + 'target_include_directories(Mid PRIVATE helper/include)\n',
         'PUBLIC includes from the proven direct CMake link'),
        (cmake.replace('target_link_libraries(Detail PRIVATE Helper)',
                       'target_link_libraries(Detail PUBLIC Helper)'),
         'with only proven, separately scoped PRIVATE dependencies'),
    ):
        write(source, 'CMakeLists.txt', variant)
        rejected = work / 'NestedPrivateRejected'
        result = subprocess.run([*command, '--stage-dir', rejected], text=True, capture_output=True)
        assert result.returncode != 0 and reason in result.stderr, result.stderr
        assert not rejected.exists() and not (source / 'Package.swift').exists()
    print('PASS: generated C package isolates nested PRIVATE headers from Swift and C consumers')


def verify_shared_dependency_as_product(work, reference, consumer, env):
    """An already shared PUBLIC dependency may also become an importable product."""
    exported = work / 'MultiPublicIncludingShared'
    shutil.copytree(reference, exported, ignore=shutil.ignore_patterns('.build', '.swiftpm', 'Package.resolved'))
    manifest = (exported / 'Package.swift').read_text()
    assert manifest.count('.library(name: "RootB", targets: ["RootB"])') == 1
    manifest = manifest.replace('.library(name: "RootB", targets: ["RootB"])',
        '.library(name: "RootB", targets: ["RootB"]),\n    .library(name: "Shared", targets: ["Shared"])')
    write(exported, 'Package.swift', manifest)
    # Reuse exactly one public header and one module, rather than copying
    # SharedInput into every root and creating distinct Clang types.
    write(exported, 'shared/public/_cmake2spm_umbrella.h', '#pragma once\n#include "shared/Input.h"\n')
    write(exported, 'shared/public/module.modulemap',
          'module Shared {\n  textual header "shared/Input.h"\n  header "_cmake2spm_umbrella.h"\n  export *\n}\n')
    app = work / 'MultiPublicIncludingSharedConsumer'
    write(app, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke",
    dependencies: [.package(name: "Fixture", path: "../MultiPublicIncludingShared")],
    targets: [
        .executableTarget(name: "SwiftSmoke", dependencies: [
            .product(name: "RootA", package: "Fixture"), .product(name: "RootB", package: "Fixture"),
            .product(name: "Shared", package: "Fixture")]),
        .executableTarget(name: "SwiftSharedOnly", dependencies: [.product(name: "Shared", package: "Fixture")]),
        .executableTarget(name: "SwiftRootOnly", dependencies: [.product(name: "RootA", package: "Fixture")]),
        .executableTarget(name: "CSmoke", dependencies: [
            .product(name: "RootA", package: "Fixture"), .product(name: "RootB", package: "Fixture"),
            .product(name: "Shared", package: "Fixture")])
    ])
""")
    write(app, 'Sources/SwiftSmoke/main.swift',
          'import Shared\nimport RootA\nimport RootB\nlet input = SharedInput(value: 40)\n'
          'precondition(shared_value(input) == 42 && a_value(input) == 42 && b_value(input) == 43)\n')
    write(app, 'Sources/SwiftSharedOnly/main.swift',
          'import Shared\nprecondition(shared_value(SharedInput(value: 40)) == 42)\n')
    write(app, 'Sources/SwiftRootOnly/main.swift',
          'import RootA\nprecondition(a_value(SharedInput(value: 40)) == 42)\n')
    native = (consumer / 'Sources/CSmoke/main.c').read_text()
    assert 'int main(void)' in native and 'shared_value(input)' not in native
    native = '#include <shared/Input.h>\n' + native.replace(
        'return a_value(input)', 'return shared_value(input) != 42 || a_value(input)')
    write(app, 'Sources/CSmoke/main.c', native)
    package = json.loads(run('swift', 'package', '--package-path', exported, 'dump-package', env=env))
    graph = {node['name']: [dep['byName'][0] for dep in node['dependencies']] for node in package['targets']}
    assert graph == {'RootA': ['Shared'], 'RootB': ['Shared'], 'Shared': ['Hidden'], 'Hidden': []}, graph
    assert [(product['name'], product['targets']) for product in package['products']] == [
        ('RootA', ['RootA']), ('RootB', ['RootB']), ('Shared', ['Shared'])], package['products']
    assert not (exported / 'roota/private').exists() and not (exported / 'rootb/private').exists()
    assert (exported / 'hidden/public/module.modulemap').read_text() == 'module Hidden {}\n'
    for mode in ('debug', 'release'):
        for executable in ('SwiftSmoke', 'SwiftSharedOnly', 'SwiftRootOnly', 'CSmoke'):
            run('swift', 'run', '--package-path', app, '-c', mode, executable, env=env)
    print('PASS: a shared PUBLIC C dependency is also importable as a separate product in a reference package')


def verify_private_dependency_as_separate_product(work, reference, env):
    """Probe one implementation target and a separate public facade for a PRIVATE dependency."""
    package = work / 'MultiPublicIncludingPrivate'
    shutil.copytree(reference, package, ignore=shutil.ignore_patterns('.build', '.swiftpm', 'Package.resolved'))
    manifest = (package / 'Package.swift').read_text()
    assert manifest.count('.library(name: "RootB", targets: ["RootB"])') == 1
    manifest = manifest.replace('.library(name: "RootB", targets: ["RootB"])',
        '.library(name: "RootB", targets: ["RootB"]),\n    .library(name: "Hidden", targets: ["Hidden"])')
    assert manifest.count('dependencies: ["Hidden"]') == 1
    manifest = manifest.replace('dependencies: ["Hidden"]', 'dependencies: ["HiddenImpl"]')
    assert manifest.count('.target(name: "Hidden", path: "hidden"') == 1
    manifest = manifest.replace('.target(name: "Hidden", path: "hidden"',
                                '.target(name: "HiddenImpl", path: "hidden"')
    anchor = 'publicHeadersPath: "public", cSettings: [.headerSearchPath("private")])\n])'
    assert manifest.count(anchor) == 1
    manifest = manifest.replace(anchor, anchor[:-3] + ',\n'
        '    .target(name: "Hidden", dependencies: ["HiddenImpl"], path: "hidden-export",\n'
        '            sources: ["shim.c"], publicHeadersPath: "include")\n])')
    write(package, 'Package.swift', manifest)
    write(package, 'hidden/public/module.modulemap', 'module HiddenImpl {}\n')
    original = (package / 'hidden/private/hidden/Hidden.h').read_text()
    write(package, 'hidden-export/include/hidden/Hidden.h', original)
    write(package, 'hidden-export/include/module.modulemap', 'module Hidden { header "hidden/Hidden.h" export * }\n')
    # No second compilation of Hidden.c and no second public definition of its symbols.
    write(package, 'hidden-export/shim.c', 'typedef int cmake2spm_hidden_export_translation_unit;\n')
    graph = json.loads(run('swift', 'package', '--package-path', package, 'dump-package', env=env))
    assert {n['name']: [d['byName'][0] for d in n['dependencies']] for n in graph['targets']} == {
        'RootA': ['Shared'], 'RootB': ['Shared'], 'Shared': ['HiddenImpl'],
        'HiddenImpl': [], 'Hidden': ['HiddenImpl']}
    assert [(p['name'], p['targets']) for p in graph['products']] == [
        ('RootA', ['RootA']), ('RootB', ['RootB']), ('Hidden', ['Hidden'])]
    assert not (package / 'roota/private').exists() and not (package / 'rootb/private').exists()
    assert (package / 'hidden/src/Hidden.c').read_text() == (reference / 'hidden/src/Hidden.c').read_text()
    assert (package / 'hidden/public/module.modulemap').read_text() == 'module HiddenImpl {}\n'
    verify_private_product_consumers(work, package, env, "Reference")
    print('PASS: a PRIVATE implementation is exposed only through an independently selected product in a reference package')


def verify_private_product_consumers(work, package, env, label, root_only=False):
    cases = {
        'root-only': (['RootA'],
            'import RootA\n#if canImport(Hidden)\n#error("Unselected private product became importable")\n#endif\n'
            'precondition(a_value(SharedInput(value: 40)) == 42)\n',
            '#include <roota/RootA.h>\n#if __has_include(<hidden/Hidden.h>)\n#error PRIVATE header escaped\n#endif\n'
            'int main(void) { return a_value((SharedInput){40}) != 42; }\n'),
        'hidden-only': (['Hidden'],
            'import Hidden\nprecondition(hidden_offset() == 2)\n',
            '#include <hidden/Hidden.h>\nint main(void) { return hidden_offset() != 2; }\n'),
        'combined': (['RootA', 'RootB', 'Hidden'],
            'import RootA\nimport RootB\nimport Hidden\n'
            'let input = SharedInput(value: 40)\n'
            'precondition(a_value(input) == 42 && b_value(input) == 43 && hidden_offset() == 2)\n',
            '#include <roota/RootA.h>\n#include <rootb/RootB.h>\n#include <hidden/Hidden.h>\n'
            'int main(void) { SharedInput in = {40}; return a_value(in) != 42 || b_value(in) != 43 || hidden_offset() != 2; }\n'),
    }
    for name, (products, swift_text, native_text) in cases.items():
        if root_only and name != 'root-only':
            continue
        app = work / ('MultiPublicPrivateConsumer-' + label + '-' + name)
        deps = ', '.join('.product(name: "' + p + '", package: "Fixture")' for p in products)
        write(app, 'Package.swift', '// swift-tools-version: 5.9\nimport PackageDescription\n'
            'let package = Package(name: "Smoke", dependencies: [.package(name: "Fixture", path: "../' + package.name + '")],\n'
            'targets: [.executableTarget(name: "SwiftSmoke", dependencies: [' + deps + ']), '
            '.executableTarget(name: "CSmoke", dependencies: [' + deps + '])])\n')
        write(app, 'Sources/SwiftSmoke/main.swift', swift_text)
        write(app, 'Sources/CSmoke/main.c', native_text)
        for mode in ('debug', 'release'):
            for executable in ('SwiftSmoke', 'CSmoke'):
                run('swift', 'run', '--package-path', app, '-c', mode, executable, env=env)


def verify_generated_private_products(work, source, converter, options, headers, env):
    # Exercise both explicit and automatic selection with the actual converter.
    cmake = (source / 'CMakeLists.txt').read_text()
    hidden_name = 'Hidden_cmake2spm_impl'
    for label, selected in (('Explicit', ['RootA', 'RootB', 'Hidden']), ('Automatic', [])):
        if not selected:
            write(source, 'CMakeLists.txt', cmake[:cmake.index('add_executable(Native ')])
        package = work / ('GeneratedPrivateProducts' + label)
        command = [converter, source, *selected, *options]
        preview = run(*command, '--print-manifest')
        if selected:
            assert preview == run(converter, source, *reversed(selected), *options, '--print-manifest')
        run(*command, '--stage-dir', package)
        assert (package / 'Package.swift').read_text() == preview
        graph = json.loads(run('swift', 'package', '--package-path', package, 'dump-package', env=env))
        assert {node['name']: [dep['byName'][0] for dep in node['dependencies']] for node in graph['targets']} == {
            'RootA': ['Shared'], 'RootB': ['Shared'], 'Shared': [hidden_name],
            hidden_name: [], 'Hidden': [hidden_name]}
        names = {'RootA', 'RootB', 'Hidden'} | ({'Shared'} if not selected else set())
        assert {item['name']: item['targets'] for item in graph['products']} == {name: [name] for name in names}
        by_name = {node['name']: node for node in graph['targets']}
        assert by_name[hidden_name]['sources'] == ['src/Hidden.c'], by_name[hidden_name]
        assert by_name['Hidden']['sources'] == ['shim.c'], by_name['Hidden']
        assert (package / 'hidden/SwiftPMHeaders/Hidden/module.modulemap').read_text() == f'module {hidden_name} {{}}\n'
        facade = package / 'SwiftPMPrivateProducts/Hidden/include'
        assert (facade / 'hidden/Hidden.h').read_text() == headers['hidden'][2]
        assert 'module Hidden {' in (facade / 'module.modulemap').read_text()
        # Staging keeps the original source tree; prove privacy both with
        # those headers present and after removing them. Independent client
        # directories avoid reusing a previous SwiftPM build cache.
        verify_private_product_consumers(work, package, env, label + '-OriginalTree', root_only=True)
        for directory in ('roota', 'rootb', 'shared', 'hidden'):
            shutil.rmtree(package / directory / 'include')
        (package / 'CMakeLists.txt').unlink()
        verify_private_product_consumers(work, package, env, label)
        write(source, 'CMakeLists.txt', cmake)
    collision = source / 'swiftpmprivateproducts'
    write(collision, 'keep.txt', 'existing directory\n')
    rejected = work / 'RejectedPrivateProductFacade'
    result = subprocess.run([converter, source, 'RootA', 'RootB', 'Hidden', *options, '--stage-dir', rejected],
                            capture_output=True, text=True)
    assert result.returncode != 0 and 'Private product facade directory already exists' in result.stderr, result.stderr
    assert not rejected.exists() and not (source / 'Package.swift').exists()
    shutil.rmtree(collision)
    # A CMake target may already own the deterministic implementation name.
    write(source, 'collision/src/Collision.c', 'int collision_value(void) { return 1; }\n')
    write(source, 'collision/include/collision/Collision.h', 'int collision_value(void);\n')
    write(source, 'CMakeLists.txt', cmake +
          'add_library(Hidden_cmake2spm_impl STATIC collision/src/Collision.c)\n'
          'target_include_directories(Hidden_cmake2spm_impl PUBLIC collision/include)\n')
    result = subprocess.run([converter, source, 'RootA', 'RootB', 'Hidden', hidden_name,
                             *options, '--stage-dir', rejected], capture_output=True, text=True)
    assert result.returncode != 0 and 'Private implementation module name collides' in result.stderr, result.stderr
    assert not rejected.exists() and not (source / 'Package.swift').exists()
    write(source, 'CMakeLists.txt', cmake)
    shutil.rmtree(source / 'collision')
    print('PASS: explicit and automatic conversion expose a selected PRIVATE C leaf without leaking headers')


def verify_generated_shared_product(work, source, converter, options, headers, env, cxx=False):
    """Generate three products while compiling their shared implementation once."""
    suffix = 'Cpp20' if cxx else 'C'
    package = work / ('GeneratedSharedProduct' + suffix)
    extension = 'hpp' if cxx else 'h'
    shared_header = source / 'shared/include' / headers['shared'][1]
    original_shared = shared_header.read_text()
    if cxx:
        # A standalone Swift import need not construct a C++ aggregate directly.
        shared_header.write_text(original_shared + '\ninline SharedInput make_shared_input() { return {40}; }\n')
    command = [converter, source, 'RootA', 'RootB', 'Shared', *options]
    try:
        preview = run(*command, '--print-manifest')
        assert preview == run(converter, source, 'Shared', 'RootB', 'RootA', *options, '--print-manifest')
        run(*command, '--stage-dir', package)
        manifest = (package / 'Package.swift').read_text()
        assert manifest == preview and manifest.count('.library(name:') == 3, manifest
        assert manifest.count('name: "Shared"') == 2, manifest  # one product and one target
        assert manifest.count('.headerSearchPath("SwiftPMPrivateHeaders/Hidden")') == 2, manifest
        for directory, (name, path, contents) in headers.items():
            if directory == 'hidden':
                for owner in ('shared', 'hidden'):
                    assert (package / owner / 'SwiftPMPrivateHeaders/Hidden' / path).read_text() == contents
                assert (package / 'hidden/SwiftPMHeaders/Hidden/module.modulemap').read_text() == 'module Hidden {}\n'
            else:
                staged = package / directory / 'SwiftPMHeaders' / name
                assert (staged / path).read_bytes() == (source / directory / 'include' / path).read_bytes()
                module = (staged / 'module.modulemap').read_text()
                assert f'textual header "{path}"' in module and 'header "_cmake2spm_umbrella.h"' in module, module
                assert ('requires cplusplus' in module) == cxx, module
                assert f'#include "{path}"' in (staged / '_cmake2spm_umbrella.h').read_text()
            shutil.rmtree(package / directory / 'include')
        assert not (package / 'roota/SwiftPMPrivateHeaders').exists()
        assert not (package / 'rootb/SwiftPMPrivateHeaders').exists()
        (package / 'CMakeLists.txt').unlink()
        config = json.loads(run('swift', 'package', '--package-path', package, 'dump-package', env=env))
        graph = {node['name']: [dep['byName'][0] for dep in node['dependencies']] for node in config['targets']}
        assert graph == {'RootA': ['Shared'], 'RootB': ['Shared'], 'Shared': ['Hidden'], 'Hidden': []}, graph
        assert [(product['name'], product['targets']) for product in config['products']] == [
            ('RootA', ['RootA']), ('RootB', ['RootB']), ('Shared', ['Shared'])], config['products']
        if cxx:
            assert 'cxxLanguageStandard: .cxx20' in manifest
        # Build separately rather than letting other product imports leak across clients.
        input_expr = 'make_shared_input()' if cxx else 'SharedInput(value: 40)'
        cases = {
            'all': (['RootA', 'RootB', 'Shared'], 'import RootA\nimport RootB\nimport Shared\n'
                f'let input = {input_expr}\nprecondition(a_value(input) == 42 && b_value(input) == 43 && shared_value(input) == 42)\n'),
            'shared': (['Shared'], 'import Shared\n'
                f'precondition(shared_value({input_expr}) == 42)\n'),
            'root': (['RootA'], 'import RootA\n'
                f'precondition(a_value({"make_input()" if cxx else input_expr}) == 42)\n'),
        }
        for name, (products, swift) in cases.items():
            app = work / ('GeneratedSharedProductConsumer' + suffix + name)
            deps = ', '.join(f'.product(name: "{p}", package: "Fixture")' for p in products)
            setting = ', swiftSettings: [.interoperabilityMode(.Cxx)]' if cxx else ''
            standard = ', cxxLanguageStandard: .cxx20' if cxx else ''
            write(app, 'Package.swift', '// swift-tools-version: 5.9\nimport PackageDescription\n'
                f'let package = Package(name: "Smoke", dependencies: [.package(name: "Fixture", path: "../{package.name}")],\n'
                f'targets: [.executableTarget(name: "SwiftSmoke", dependencies: [{deps}]{setting}), '
                f'.executableTarget(name: "NativeSmoke", dependencies: [{deps}])]{standard})\n')
            write(app, 'Sources/SwiftSmoke/main.swift', swift)
            if name == 'all':
                includes = f'#include <roota/RootA.{extension}>\n#include <rootb/RootB.{extension}>\n#include <shared/Input.{extension}>\n'
                expr = 'SharedInput input = {40}; return a_value(input) != 42 || b_value(input) != 43 || shared_value(input) != 42;'
            elif name == 'shared':
                includes = f'#include <shared/Input.{extension}>\n'
                expr = 'SharedInput input = {40}; return shared_value(input) != 42;'
            else:
                includes = f'#include <roota/RootA.{extension}>\n'
                expr = 'SharedInput input = {40}; return a_value(input) != 42;'
            native = includes + f'#if __has_include(<hidden/Hidden.{extension}>)\n#error PRIVATE header escaped\n#endif\n' + (
                'int main() { ' if cxx else 'int main(void) { ') + expr + ' }\n'
            write(app, 'Sources/NativeSmoke/main.' + ('cpp' if cxx else 'c'), native)
            for mode in ('debug', 'release'):
                for exe in ('SwiftSmoke', 'NativeSmoke'):
                    run('swift', 'run', '--package-path', app, '-c', mode, exe, env=env)
        print(f'PASS: generated {suffix} shared PUBLIC dependency is independently usable as a third product')
    finally:
        shared_header.write_text(original_shared)


def verify_automatic_public_c_products(work, source, converter, options, env):
    """Discover all static products, including a standalone library."""
    project = work / 'AutomaticPublicCSource'
    shutil.copytree(source, project)
    cmake = (project / 'CMakeLists.txt').read_text()
    cmake = cmake[:cmake.index('add_executable(Native ')]
    cmake = cmake.replace('add_library(Hidden STATIC hidden/src/Hidden.c)\n'
                          'target_include_directories(Hidden PUBLIC hidden/include)\n', '')
    cmake = cmake.replace('target_link_libraries(Shared PRIVATE Hidden)\n', '')
    cmake += 'add_library(Side STATIC side/src/Side.c)\ntarget_include_directories(Side PUBLIC side/include)\n'
    write(project, 'CMakeLists.txt', cmake)
    shutil.rmtree(project / 'hidden')
    write(project, 'shared/src/Shared.c',
          '#include <shared/Input.h>\nint shared_value(SharedInput input) { return input.value + 2; }\n')
    write(project, 'side/include/side/Side.h', '#pragma once\nint side_value(void);\n')
    write(project, 'side/src/Side.c', '#include <side/Side.h>\nint side_value(void) { return 7; }\n')
    stage = work / 'AutomaticPublicCStage'
    command = [converter, project, *options]
    preview = run(*command, '--print-manifest')
    assert preview == run(converter, project, 'Side', 'RootB', 'Shared', 'RootA', *options, '--print-manifest')
    run(*command, '--stage-dir', stage)
    manifest = (stage / 'Package.swift').read_text()
    assert manifest == preview and manifest.count('.library(name:') == 4, manifest
    for directory, target in (('roota', 'RootA'), ('rootb', 'RootB'), ('shared', 'Shared'), ('side', 'Side')):
        assert (stage / directory / 'SwiftPMHeaders' / target / '_cmake2spm_umbrella.h').is_file()
        shutil.rmtree(stage / directory / 'include')
    (stage / 'CMakeLists.txt').unlink()
    graph = json.loads(run('swift', 'package', '--package-path', stage, 'dump-package', env=env))
    assert {n['name']: [d['byName'][0] for d in n['dependencies']] for n in graph['targets']} == {
        'RootA': ['Shared'], 'RootB': ['Shared'], 'Shared': [], 'Side': []}
    assert {p['name'] for p in graph['products']} == {'RootA', 'RootB', 'Shared', 'Side'}
    app = work / 'AutomaticPublicCConsumer'
    dependencies = ', '.join('.product(name: "' + name + '", package: "Fixture")'
                             for name in ('RootA', 'RootB', 'Shared', 'Side'))
    write(app, 'Package.swift', '// swift-tools-version: 5.9\nimport PackageDescription\n'
          'let package = Package(name: "Smoke", dependencies: [.package(name: "Fixture", path: "../AutomaticPublicCStage")],\n'
          f'targets: [.executableTarget(name: "SwiftSmoke", dependencies: [{dependencies}]), '
          f'.executableTarget(name: "CSmoke", dependencies: [{dependencies}])])\n')
    write(app, 'Sources/SwiftSmoke/main.swift', 'import Shared\nimport RootA\nimport RootB\nimport Side\n'
          'let input = SharedInput(value: 40)\n'
          'precondition(a_value(input) == 42 && b_value(input) == 43 && shared_value(input) == 42 && side_value() == 7)\n')
    write(app, 'Sources/CSmoke/main.c', '#include <roota/RootA.h>\n#include <rootb/RootB.h>\n'
          '#include <shared/Input.h>\n#include <side/Side.h>\n'
          'int main(void) { SharedInput input = {40}; return a_value(input) != 42 || b_value(input) != 43 '
          '|| shared_value(input) != 42 || side_value() != 7; }\n')
    for mode in ('debug', 'release'):
        for exe in ('SwiftSmoke', 'CSmoke'):
            run('swift', 'run', '--package-path', app, '-c', mode, exe, env=env)
    print('PASS: automatically selected C products include a shared PUBLIC dependency and an independent library')


def verify_multiple_public_products_reference(work):
    """Two public products share one dependency with implementation-only headers."""
    source = work / 'MultiPublicSource'
    reference = work / 'MultiPublicReference'
    cmake = """cmake_minimum_required(VERSION 4.5)
project(MultiPublic LANGUAGES C)
add_library(Hidden STATIC hidden/src/Hidden.c)
target_include_directories(Hidden PUBLIC hidden/include)
add_library(Shared STATIC shared/src/Shared.c)
target_include_directories(Shared PUBLIC shared/include)
target_link_libraries(Shared PRIVATE Hidden)
add_library(RootA STATIC roota/src/RootA.c)
target_include_directories(RootA PUBLIC roota/include)
target_link_libraries(RootA PUBLIC Shared)
add_library(RootB STATIC rootb/src/RootB.c)
target_include_directories(RootB PUBLIC rootb/include)
target_link_libraries(RootB PUBLIC Shared)
add_executable(Native Native.c)
target_link_libraries(Native PRIVATE RootA RootB)
"""
    hidden = 'hidden/Hidden.h'
    guard = '#if __has_include(<hidden/Hidden.h>)\n#error PRIVATE header escaped\n#endif\n'
    headers = {
        'roota': ('RootA', 'roota/RootA.h', '#pragma once\n#include <shared/Input.h>\nint a_value(SharedInput input);\n'),
        'rootb': ('RootB', 'rootb/RootB.h', '#pragma once\n#include <shared/Input.h>\nint b_value(SharedInput input);\n'),
        'shared': ('Shared', 'shared/Input.h', '#pragma once\ntypedef struct SharedInput { int value; } SharedInput;\nint shared_value(SharedInput input);\n'),
        'hidden': ('Hidden', hidden, '#pragma once\nint hidden_offset(void);\n'),
    }
    files = {
        'roota/src/RootA.c': '#include <roota/RootA.h>\n' + guard +
                            'int a_value(SharedInput input) { return shared_value(input); }\n',
        'rootb/src/RootB.c': '#include <rootb/RootB.h>\n' + guard +
                            'int b_value(SharedInput input) { return shared_value(input) + 1; }\n',
        'shared/src/Shared.c': '#include <shared/Input.h>\n#include <hidden/Hidden.h>\n'
                               'int shared_value(SharedInput input) { return input.value + hidden_offset(); }\n',
        'hidden/src/Hidden.c': '#include <hidden/Hidden.h>\nint hidden_offset(void) { return 2; }\n',
    }
    client = ('#include <roota/RootA.h>\n#include <rootb/RootB.h>\n' + guard +
              'int main(void) { SharedInput input = {40}; return a_value(input) != 42 || b_value(input) != 43; }\n')
    write(source, 'CMakeLists.txt', cmake)
    write(source, 'Native.c', client)
    for path, contents in files.items():
        write(source, path, contents)
        write(reference, path, contents)
    for directory, (name, path, contents) in headers.items():
        write(source, f'{directory}/include/{path}', contents)
        if directory == 'hidden':
            write(reference, f'{directory}/public/module.modulemap', 'module Hidden {}\n')
            for owner in ('shared', 'hidden'):
                write(reference, f'{owner}/private/{path}', contents)
        else:
            write(reference, f'{directory}/public/{path}', contents)
            declaration = f'textual header "{path}"' if directory == 'shared' else f'header "{path}" export *'
            write(reference, f'{directory}/public/module.modulemap', f'module {name} {{ {declaration} }}\n')
    write(reference, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "MultiPublic", products: [
    .library(name: "RootA", targets: ["RootA"]),
    .library(name: "RootB", targets: ["RootB"])
], targets: [
    .target(name: "RootA", dependencies: ["Shared"], path: "roota",
            sources: ["src/RootA.c"], publicHeadersPath: "public"),
    .target(name: "RootB", dependencies: ["Shared"], path: "rootb",
            sources: ["src/RootB.c"], publicHeadersPath: "public"),
    .target(name: "Shared", dependencies: ["Hidden"], path: "shared",
            sources: ["src/Shared.c"], publicHeadersPath: "public",
            cSettings: [.headerSearchPath("private")]),
    .target(name: "Hidden", path: "hidden", sources: ["src/Hidden.c"],
            publicHeadersPath: "public", cSettings: [.headerSearchPath("private")])
])
""")
    consumer = work / 'MultiPublicConsumer'
    write(consumer, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke",
    dependencies: [.package(name: "Fixture", path: "../MultiPublicReference")],
    targets: [
        .executableTarget(name: "SwiftSmoke", dependencies: [
            .product(name: "RootA", package: "Fixture"), .product(name: "RootB", package: "Fixture")]),
        .executableTarget(name: "CSmoke", dependencies: [
            .product(name: "RootA", package: "Fixture"), .product(name: "RootB", package: "Fixture")])
    ])
""")
    write(consumer, 'Sources/SwiftSmoke/main.swift',
          'import RootA\nimport RootB\nlet input = SharedInput(value: 40)\n'
          'precondition(a_value(input) == 42 && b_value(input) == 43)\n')
    write(consumer, 'Sources/CSmoke/main.c', client)
    build = work / 'MultiPublicBuild'
    write(build, '.cmake/api/v1/query/codemodel-v2', '')
    run('cmake', '-S', source, '-B', build, '-G', 'Ninja')
    run('cmake', '--build', build, '--target', 'Native')
    run(build / 'Native')
    reply = build / '.cmake/api/v1/reply'
    (index_path,) = reply.glob('index-*.json')
    index = json.loads(index_path.read_text())
    codemodel = json.loads((reply / index['reply']['codemodel-v2']['jsonFile']).read_text())
    (configuration,) = codemodel['configurations']
    targets = {ref['name']: json.loads((reply / ref['jsonFile']).read_text()) for ref in configuration['targets']}
    expected = {
        'RootA': {'roota/include', 'shared/include'},
        'RootB': {'rootb/include', 'shared/include'},
        'Shared': {'shared/include', 'hidden/include'},
        'Hidden': {'hidden/include'},
        'Native': {'roota/include', 'rootb/include', 'shared/include'},
    }
    for name, paths in expected.items():
        (group,) = targets[name]['compileGroups']
        includes = {Path(inc['path']).relative_to(source).as_posix() for inc in group['includes']}
        assert includes == paths, (name, includes)
    fragments = [link['fragment'] for link in targets['Native']['link']['commandFragments']]
    for archive in ('libRootA.a', 'libRootB.a', 'libShared.a', 'libHidden.a'):
        assert any(archive in fragment for fragment in fragments), fragments
    denied = write(work, 'multi-public-deny/cmake', '#!/bin/sh\nexit 121\n')
    denied.chmod(0o755)
    env = {**os.environ, 'PATH': str(denied.parent) + os.pathsep + os.environ['PATH']}
    package = json.loads(run('swift', 'package', '--package-path', reference, 'dump-package', env=env))
    graph = {node['name']: [dep['byName'][0] for dep in node['dependencies']] for node in package['targets']}
    assert graph == {'RootA': ['Shared'], 'RootB': ['Shared'], 'Shared': ['Hidden'], 'Hidden': []}, graph
    assert [(product['name'], product['targets']) for product in package['products']] == [
        ('RootA', ['RootA']), ('RootB', ['RootB'])], package['products']
    for mode in ('debug', 'release'):
        for executable in ('SwiftSmoke', 'CSmoke'):
            run('swift', 'run', '--package-path', consumer, '-c', mode, executable, env=env)
    print('PASS: two public C products share a public dependency and preserve private headers in a reference package')
    verify_shared_dependency_as_product(work, reference, consumer, env)
    verify_private_dependency_as_separate_product(work, reference, env)

    converter = Path(__file__).resolve().parents[1] / 'build/cmake2spm'
    options = ['--export-dependency-headers', '--narrow-target-path']
    command = [converter, source, 'RootA', 'RootB', *options]
    generated = work / 'MultiPublicGenerated'
    preview = run(*command, '--print-manifest')
    assert preview == run(converter, source, 'RootB', 'RootA', *options, '--print-manifest')
    run(*command, '--stage-dir', generated)
    manifest = (generated / 'Package.swift').read_text()
    assert preview == manifest and manifest.count('.library(name:') == 2, manifest
    assert manifest.count('.headerSearchPath("SwiftPMPrivateHeaders/Hidden")') == 2, manifest
    for owner in ('roota', 'rootb'):
        assert not (generated / owner / 'SwiftPMPrivateHeaders').exists()
    for owner in ('shared', 'hidden'):
        assert (generated / owner / 'SwiftPMPrivateHeaders/Hidden' / hidden).read_text() == headers['hidden'][2]
    assert (generated / 'hidden/SwiftPMHeaders/Hidden/module.modulemap').read_text() == 'module Hidden {}\n'
    for side in ('roota', 'rootb', 'shared'):
        name, path, contents = headers[side]
        include = generated / side / 'SwiftPMHeaders' / name
        assert (include / path).read_text() == contents
        module = (include / 'module.modulemap').read_text()
        assert f'textual header "{path}"' in module, module
        if side == 'shared':
            assert not (include / '_cmake2spm_umbrella.h').exists()
        else:
            assert f'header "_cmake2spm_umbrella.h"' in module, module
            assert f'#include "{path}"' in (include / '_cmake2spm_umbrella.h').read_text()
    for path, contents in files.items():
        assert (source / path).read_text() == contents and (generated / path).read_text() == contents
    for directory, (name, path, contents) in headers.items():
        assert (source / directory / 'include' / path).read_text() == contents
        shutil.rmtree(generated / directory / 'include')
    (generated / 'CMakeLists.txt').unlink()
    generated_graph = json.loads(run('swift', 'package', '--package-path', generated, 'dump-package', env=env))
    assert {node['name']: [dep['byName'][0] for dep in node['dependencies']]
            for node in generated_graph['targets']} == graph, generated_graph['targets']
    assert [(product['name'], product['targets']) for product in generated_graph['products']] == [
        ('RootA', ['RootA']), ('RootB', ['RootB'])], generated_graph['products']
    app = work / 'MultiPublicGeneratedConsumer'
    write(app, 'Package.swift',
          (consumer / 'Package.swift').read_text().replace('MultiPublicReference', 'MultiPublicGenerated'))
    for path in ('Sources/SwiftSmoke/main.swift', 'Sources/CSmoke/main.c'):
        write(app, path, (consumer / path).read_text())
    for mode in ('debug', 'release'):
        for executable in ('SwiftSmoke', 'CSmoke'):
            run('swift', 'run', '--package-path', app, '-c', mode, executable, env=env)
    rejected = work / 'MultiPublicRejected'
    for targets, flags, cmake_variant, reason in (
        (['RootA', 'RootB'], ['--export-dependency-headers'], cmake,
         'Multiple-product conversion infers each library'),
        ([], options, cmake, 'Automatic PUBLIC header export requires only local static library products'),

        (['RootA', 'RootB'], options, cmake + 'target_include_directories(RootB PRIVATE hidden/include)\n',
         'PUBLIC includes from the proven direct CMake link'),
    ):
        write(source, 'CMakeLists.txt', cmake_variant)
        result = subprocess.run([converter, source, *targets, *flags, '--stage-dir', rejected],
                                capture_output=True, text=True)
        assert result.returncode != 0 and reason in result.stderr, result.stderr
        assert not rejected.exists() and not (source / 'Package.swift').exists()
    write(source, 'CMakeLists.txt', cmake)
    print('PASS: generated C products share one PUBLIC dependency and isolate its PRIVATE headers')
    verify_generated_shared_product(work, source, converter, options, headers, env)
    verify_generated_private_products(work, source, converter, options, headers, env)
    verify_automatic_public_c_products(work, source, converter, options, env)


def verify_private_cpp_product_reference(work, reference, env):
    """One C++ implementation remains private while an explicit product exposes its API."""
    package = work / 'MultiPublicCpp20IncludingPrivate'
    shutil.copytree(reference, package, ignore=shutil.ignore_patterns('.build', '.swiftpm', 'Package.resolved'))
    manifest = (package / 'Package.swift').read_text()
    anchor = '.library(name: "RootB", targets: ["RootB"])'
    assert manifest.count(anchor) == 1
    manifest = manifest.replace(anchor, anchor + ',\n    .library(name: "Hidden", targets: ["Hidden"])')
    assert manifest.count('dependencies: ["Hidden"]') == 1
    manifest = manifest.replace('dependencies: ["Hidden"]', 'dependencies: ["HiddenImpl"]')
    anchor = '.target(name: "Hidden", path: "hidden"'
    assert manifest.count(anchor) == 1
    manifest = manifest.replace(anchor, '.target(name: "HiddenImpl", path: "hidden"')
    anchor = '\n], cxxLanguageStandard: .cxx20)'
    assert manifest.count(anchor) == 1
    manifest = manifest.replace(anchor,
        ',\n    .target(name: "Hidden", dependencies: ["HiddenImpl"], path: "hidden-export",\n'
        '            sources: ["shim.cpp"], publicHeadersPath: "include")' + anchor)
    write(package, 'Package.swift', manifest)
    write(package, 'hidden/public/module.modulemap', 'module HiddenImpl {}\n')
    # An independently importable concrete C++ value, with a symbol implemented
    # exactly once. The owner's translation unit uses the identical header text.
    header = ('#pragma once\nstruct HiddenValue { int value; int get() const; };\n'
              'HiddenValue make_hidden_value();\nint hidden_offset();\n')
    for owner in ('hidden', 'shared'):
        write(package, owner + '/private/hidden/Hidden.hpp', header)
    write(package, 'hidden-export/include/hidden/Hidden.hpp', header)
    write(package, 'hidden/src/Hidden.cpp',
          '#include <hidden/Hidden.hpp>\nint HiddenValue::get() const { return value; }\n'
          'HiddenValue make_hidden_value() { return {2}; }\nint hidden_offset() { return make_hidden_value().get(); }\n')
    write(package, 'hidden-export/include/_cmake2spm_umbrella.h', '#pragma once\n#include "hidden/Hidden.hpp"\n')
    write(package, 'hidden-export/include/module.modulemap',
          'module Hidden { requires cplusplus\n  textual header "hidden/Hidden.hpp"\n'
          '  header "_cmake2spm_umbrella.h"\n  export *\n}\n')
    write(package, 'hidden-export/shim.cpp', 'using cmake2spm_hidden_export_translation_unit = int;\n')
    graph = json.loads(run('swift', 'package', '--package-path', package, 'dump-package', env=env))
    assert {n['name']: [d['byName'][0] for d in n['dependencies']] for n in graph['targets']} == {
        'RootA': ['Shared'], 'RootB': ['Shared'], 'Shared': ['HiddenImpl'], 'HiddenImpl': [], 'Hidden': ['HiddenImpl']}
    assert [(p['name'], p['targets']) for p in graph['products']] == [
        ('RootA', ['RootA']), ('RootB', ['RootB']), ('Hidden', ['Hidden'])]
    verify_private_cpp_product_consumers(work, package, env, 'Reference', '20')
    print('PASS: a PRIVATE C++ implementation is exposed only through an independently selected product in a reference package')


def verify_private_cpp_product_consumers(work, package, env, prefix, dialect, root_only=False):
    cases = {
        'RootOnly': (['RootA'],
            'import RootA\n#if canImport(Hidden)\n#error("Private product escaped")\n#endif\n'
            'precondition(a_value(make_input()) == 42)\n',
            '#include <roota/RootA.hpp>\n#if __has_include(<hidden/Hidden.hpp>)\n#error PRIVATE header escaped\n#endif\n'
            'int main() { return a_value(make_input()) != 42; }\n'),
        'HiddenOnly': (['Hidden'],
            'import Hidden\nlet value = make_hidden_value()\nprecondition(value.get() == 2 && hidden_offset() == 2)\n',
            '#include <hidden/Hidden.hpp>\nint main() { return make_hidden_value().get() != 2 || hidden_offset() != 2; }\n'),
        'Combined': (['RootA', 'RootB', 'Hidden'],
            'import RootA\nimport RootB\nimport Hidden\nlet input = make_input()\nlet value = make_hidden_value()\n'
            'precondition(a_value(input) == 42 && b_value(input) == 43 && value.get() == 2)\n',
            '#include <roota/RootA.hpp>\n#include <rootb/RootB.hpp>\n#include <hidden/Hidden.hpp>\n'
            'int main() { auto input = make_input(); return a_value(input) != 42 || b_value(input) != 43 || make_hidden_value().get() != 2; }\n'),
    }
    for label, (products, swift_text, native_text) in cases.items():
        if root_only and label != 'RootOnly':
            continue
        app = work / ('PrivateCppConsumer' + prefix + label)
        deps = ', '.join('.product(name: "' + p + '", package: "Fixture")' for p in products)
        write(app, 'Package.swift', '// swift-tools-version: 5.9\nimport PackageDescription\n'
              'let package = Package(name: "Smoke", dependencies: [.package(name: "Fixture", path: "../' + package.name + '")],\n'
              '    targets: [.executableTarget(name: "SwiftSmoke", dependencies: [' + deps + '], swiftSettings: [.interoperabilityMode(.Cxx)]),\n'
              '              .executableTarget(name: "CppSmoke", dependencies: [' + deps + '])], cxxLanguageStandard: .cxx' + dialect + ')\n')
        write(app, 'Sources/SwiftSmoke/main.swift', swift_text)
        write(app, 'Sources/CppSmoke/main.cpp', native_text)
    for label in cases:
        if root_only and label != 'RootOnly':
            continue
        for mode in ('debug', 'release'):
            for executable in ('SwiftSmoke', 'CppSmoke'):
                run('swift', 'run', '--package-path', work / ('PrivateCppConsumer' + prefix + label), '-c', mode, executable, env=env)


def verify_generated_private_cpp_products(work, source, converter, options, env):
    """Use the same concrete C++ API and consumers with the actual generated package."""
    hidden_name = 'Hidden_cmake2spm_impl'
    header = ('#pragma once\nstruct HiddenValue { int value; int get() const; };\n'
              'HiddenValue make_hidden_value();\nint hidden_offset();\n')
    impl = ('#include <hidden/Hidden.hpp>\nint HiddenValue::get() const { return value; }\n'
            'HiddenValue make_hidden_value() { return {2}; }\nint hidden_offset() { return make_hidden_value().get(); }\n')
    original_cmake = (source / 'CMakeLists.txt').read_text()
    for dialect in ('17', '20'):
        fixture = work / ('PrivateCppSource' + dialect)
        shutil.copytree(source, fixture)
        cmake = original_cmake.replace('set(CMAKE_CXX_STANDARD 20)', 'set(CMAKE_CXX_STANDARD ' + dialect + ')')
        shared = fixture / 'shared/src/Shared.cpp'
        if dialect == '17':
            contents = shared.read_text()
            assert '#include <span>\n' in contents
            contents = contents.replace('#include <span>\n', '')
            contents = contents.replace('std::span<const int>(values).front()', 'values[0]')
            shared.write_text(contents)
        write(fixture, 'hidden/include/hidden/Hidden.hpp', header)
        write(fixture, 'hidden/src/Hidden.cpp', impl)
        for label, selected in (('Explicit', ['RootA', 'RootB', 'Hidden']), ('Automatic', [])):
            prefix = 'Cpp' + dialect + label
            package = work / ('GeneratedPrivateProducts' + prefix)
            write(fixture, 'CMakeLists.txt', cmake if selected else cmake[:cmake.index('add_executable(Native ')])
            command = [converter, fixture, *selected, *options]
            preview = run(*command, '--print-manifest')
            if selected:
                assert preview == run(converter, fixture, *reversed(selected), *options, '--print-manifest')
            run(*command, '--stage-dir', package)
            assert (package / 'Package.swift').read_text() == preview
            assert 'cxxLanguageStandard: .cxx' + dialect in preview and 'cSettings:' not in preview
            graph = json.loads(run('swift', 'package', '--package-path', package, 'dump-package', env=env))
            assert {node['name']: [dep['byName'][0] for dep in node['dependencies']] for node in graph['targets']} == {
                'RootA': ['Shared'], 'RootB': ['Shared'], 'Shared': [hidden_name],
                hidden_name: [], 'Hidden': [hidden_name]}
            names = {'RootA', 'RootB', 'Hidden'} | ({'Shared'} if not selected else set())
            assert {item['name']: item['targets'] for item in graph['products']} == {name: [name] for name in names}
            by_name = {node['name']: node for node in graph['targets']}
            assert by_name[hidden_name]['sources'] == ['src/Hidden.cpp'], by_name[hidden_name]
            assert by_name['Hidden']['sources'] == ['shim.cpp'], by_name['Hidden']
            assert (package / 'hidden/SwiftPMHeaders/Hidden/module.modulemap').read_text() == f'module {hidden_name} {{}}\n'
            facade = package / 'SwiftPMPrivateProducts/Hidden/include'
            assert (facade / 'hidden/Hidden.hpp').read_text() == header
            module = (facade / 'module.modulemap').read_text()
            assert 'module Hidden {' in module and 'requires cplusplus' in module
            assert (package / 'hidden/src/Hidden.cpp').read_text() == impl
            assert (fixture / 'hidden/src/Hidden.cpp').read_text() == impl
            # Check root-only visibility with the original tree present, then
            # all clients with only staged headers available and no CMake.
            verify_private_cpp_product_consumers(work, package, env, prefix + 'OriginalTree', dialect, root_only=True)
            for directory in ('roota', 'rootb', 'shared', 'hidden'):
                shutil.rmtree(package / directory / 'include')
            (package / 'CMakeLists.txt').unlink()
            verify_private_cpp_product_consumers(work, package, env, prefix, dialect)
            assert (fixture / 'hidden/include/hidden/Hidden.hpp').read_text() == header
            assert not (fixture / 'Package.swift').exists()
    print('PASS: explicit and automatic conversion expose selected PRIVATE C++17 and C++20 leaves without leaking headers')


def verify_multiple_public_cpp20_products_reference(work):
    """Two public products share one dependency with implementation-only headers."""
    source = work / 'MultiPublicCpp20Source'
    reference = work / 'MultiPublicCpp20Reference'
    cmake = """cmake_minimum_required(VERSION 4.5)
project(MultiPublicCpp20 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_library(Hidden STATIC hidden/src/Hidden.cpp)
target_include_directories(Hidden PUBLIC hidden/include)
add_library(Shared STATIC shared/src/Shared.cpp)
target_include_directories(Shared PUBLIC shared/include)
target_link_libraries(Shared PRIVATE Hidden)
add_library(RootA STATIC roota/src/RootA.cpp)
target_include_directories(RootA PUBLIC roota/include)
target_link_libraries(RootA PUBLIC Shared)
add_library(RootB STATIC rootb/src/RootB.cpp)
target_include_directories(RootB PUBLIC rootb/include)
target_link_libraries(RootB PUBLIC Shared)
add_executable(Native Native.cpp)
target_link_libraries(Native PRIVATE RootA RootB)
"""
    hidden = 'hidden/Hidden.hpp'
    guard = '#if __has_include(<hidden/Hidden.hpp>)\n#error PRIVATE header escaped\n#endif\n'
    headers = {
        'roota': ('RootA', 'roota/RootA.hpp', '#pragma once\n#include <shared/Input.hpp>\nSharedInput make_input();\nint a_value(SharedInput input);\n'),
        'rootb': ('RootB', 'rootb/RootB.hpp', '#pragma once\n#include <shared/Input.hpp>\nint b_value(SharedInput input);\n'),
        'shared': ('Shared', 'shared/Input.hpp', '#pragma once\nstruct SharedInput { int value; constexpr int get() const { return value; } };\nint shared_value(SharedInput input);\n'),
        'hidden': ('Hidden', hidden, '#pragma once\nint hidden_offset();\n'),
    }
    files = {
        'roota/src/RootA.cpp': '#include <roota/RootA.hpp>\n' + guard +
                            'SharedInput make_input() { return {40}; }\nint a_value(SharedInput input) { return shared_value(input); }\n',
        'rootb/src/RootB.cpp': '#include <rootb/RootB.hpp>\n' + guard +
                            'int b_value(SharedInput input) { return shared_value(input) + 1; }\n',
        'shared/src/Shared.cpp': '#include <shared/Input.hpp>\n#include <hidden/Hidden.hpp>\n#include <span>\n'
                               'int shared_value(SharedInput input) { int values[]{input.get()}; '
                               'return std::span<const int>(values).front() + hidden_offset(); }\n',
        'hidden/src/Hidden.cpp': '#include <hidden/Hidden.hpp>\nint hidden_offset() { return 2; }\n',
    }
    client = ('#include <roota/RootA.hpp>\n#include <rootb/RootB.hpp>\n' + guard +
              'int main() { SharedInput input = make_input(); return a_value(input) != 42 || b_value(input) != 43; }\n')
    write(source, 'CMakeLists.txt', cmake)
    write(source, 'Native.cpp', client)
    for path, contents in files.items():
        write(source, path, contents)
        write(reference, path, contents)
    for directory, (name, path, contents) in headers.items():
        write(source, f'{directory}/include/{path}', contents)
        if directory == 'hidden':
            write(reference, f'{directory}/public/module.modulemap', 'module Hidden {}\n')
            for owner in ('shared', 'hidden'):
                write(reference, f'{owner}/private/{path}', contents)
        else:
            write(reference, f'{directory}/public/{path}', contents)
            declaration = f'textual header "{path}"'
            if directory != 'shared':
                write(reference, f'{directory}/public/_cmake2spm_umbrella.h', f'#pragma once\n#include "{path}"\n')
                declaration += '\nheader "_cmake2spm_umbrella.h"\nexport *'
            write(reference, f'{directory}/public/module.modulemap',
                  f'module {name} {{ requires cplusplus\n{declaration}\n}}\n')
    write(reference, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "MultiPublicCpp20", products: [
    .library(name: "RootA", targets: ["RootA"]),
    .library(name: "RootB", targets: ["RootB"])
], targets: [
    .target(name: "RootA", dependencies: ["Shared"], path: "roota",
            sources: ["src/RootA.cpp"], publicHeadersPath: "public"),
    .target(name: "RootB", dependencies: ["Shared"], path: "rootb",
            sources: ["src/RootB.cpp"], publicHeadersPath: "public"),
    .target(name: "Shared", dependencies: ["Hidden"], path: "shared",
            sources: ["src/Shared.cpp"], publicHeadersPath: "public",
            cxxSettings: [.headerSearchPath("private")]),
    .target(name: "Hidden", path: "hidden", sources: ["src/Hidden.cpp"],
            publicHeadersPath: "public", cxxSettings: [.headerSearchPath("private")])
], cxxLanguageStandard: .cxx20)
""")
    consumer = work / 'MultiPublicCpp20Consumer'
    write(consumer, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke",
    dependencies: [.package(name: "Fixture", path: "../MultiPublicCpp20Reference")],
    targets: [
        .executableTarget(name: "SwiftSmoke", dependencies: [
            .product(name: "RootA", package: "Fixture"), .product(name: "RootB", package: "Fixture")],
            swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppSmoke", dependencies: [
            .product(name: "RootA", package: "Fixture"), .product(name: "RootB", package: "Fixture")])
    ], cxxLanguageStandard: .cxx20)
""")
    write(consumer, 'Sources/SwiftSmoke/main.swift',
          'import RootA\nimport RootB\nlet input = make_input()\n'
          'precondition(a_value(input) == 42 && b_value(input) == 43)\n')
    write(consumer, 'Sources/CppSmoke/main.cpp', client)
    build = work / 'MultiPublicCpp20Build'
    write(build, '.cmake/api/v1/query/codemodel-v2', '')
    run('cmake', '-S', source, '-B', build, '-G', 'Ninja')
    run('cmake', '--build', build, '--target', 'Native')
    run(build / 'Native')
    reply = build / '.cmake/api/v1/reply'
    (index_path,) = reply.glob('index-*.json')
    index = json.loads(index_path.read_text())
    codemodel = json.loads((reply / index['reply']['codemodel-v2']['jsonFile']).read_text())
    (configuration,) = codemodel['configurations']
    targets = {ref['name']: json.loads((reply / ref['jsonFile']).read_text()) for ref in configuration['targets']}
    expected = {
        'RootA': {'roota/include', 'shared/include'},
        'RootB': {'rootb/include', 'shared/include'},
        'Shared': {'shared/include', 'hidden/include'},
        'Hidden': {'hidden/include'},
        'Native': {'roota/include', 'rootb/include', 'shared/include'},
    }
    for name, paths in expected.items():
        (group,) = targets[name]['compileGroups']
        includes = {Path(inc['path']).relative_to(source).as_posix() for inc in group['includes']}
        assert includes == paths, (name, includes)
    fragments = [link['fragment'] for link in targets['Native']['link']['commandFragments']]
    for archive in ('libRootA.a', 'libRootB.a', 'libShared.a', 'libHidden.a'):
        assert any(archive in fragment for fragment in fragments), fragments
    denied = write(work, 'multi-public-cpp20-deny/cmake', '#!/bin/sh\nexit 121\n')
    denied.chmod(0o755)
    env = {**os.environ, 'PATH': str(denied.parent) + os.pathsep + os.environ['PATH']}
    package = json.loads(run('swift', 'package', '--package-path', reference, 'dump-package', env=env))
    graph = {node['name']: [dep['byName'][0] for dep in node['dependencies']] for node in package['targets']}
    assert graph == {'RootA': ['Shared'], 'RootB': ['Shared'], 'Shared': ['Hidden'], 'Hidden': []}, graph
    assert [(product['name'], product['targets']) for product in package['products']] == [
        ('RootA', ['RootA']), ('RootB', ['RootB'])], package['products']
    for mode in ('debug', 'release'):
        for executable in ('SwiftSmoke', 'CppSmoke'):
            run('swift', 'run', '--package-path', consumer, '-c', mode, executable, env=env)
    print('PASS: two public C++20 products share a public dependency and preserve private headers in a reference package')
    verify_private_cpp_product_reference(work, reference, env)

    converter = Path(__file__).resolve().parents[1] / 'build/cmake2spm'
    options = ['--export-dependency-headers', '--narrow-target-path']
    command = [converter, source, 'RootA', 'RootB', *options]
    generated = work / 'MultiPublicCpp20Generated'
    preview = run(*command, '--print-manifest')
    assert preview == run(converter, source, 'RootB', 'RootA', *options, '--print-manifest')
    run(*command, '--stage-dir', generated)
    manifest = (generated / 'Package.swift').read_text()
    assert preview == manifest and manifest.count('.library(name:') == 2, manifest
    assert 'cxxLanguageStandard: .cxx20' in manifest and 'cSettings:' not in manifest, manifest
    assert manifest.count('.headerSearchPath("SwiftPMPrivateHeaders/Hidden")') == 2, manifest
    for owner in ('roota', 'rootb'):
        assert not (generated / owner / 'SwiftPMPrivateHeaders').exists()
    for owner in ('shared', 'hidden'):
        assert (generated / owner / 'SwiftPMPrivateHeaders/Hidden' / hidden).read_text() == headers['hidden'][2]
    assert (generated / 'hidden/SwiftPMHeaders/Hidden/module.modulemap').read_text() == 'module Hidden {}\n'
    for side in ('roota', 'rootb', 'shared'):
        name, path, contents = headers[side]
        include = generated / side / 'SwiftPMHeaders' / name
        assert (include / path).read_text() == contents
        module = (include / 'module.modulemap').read_text()
        assert f'textual header "{path}"' in module and 'requires cplusplus' in module, module
        if side == 'shared':
            assert not (include / '_cmake2spm_umbrella.h').exists()
        else:
            assert f'header "_cmake2spm_umbrella.h"' in module, module
            assert f'#include "{path}"' in (include / '_cmake2spm_umbrella.h').read_text()
    for path, contents in files.items():
        assert (source / path).read_text() == contents and (generated / path).read_text() == contents
    for directory, (name, path, contents) in headers.items():
        assert (source / directory / 'include' / path).read_text() == contents
        shutil.rmtree(generated / directory / 'include')
    (generated / 'CMakeLists.txt').unlink()
    generated_graph = json.loads(run('swift', 'package', '--package-path', generated, 'dump-package', env=env))
    assert {node['name']: [dep['byName'][0] for dep in node['dependencies']]
            for node in generated_graph['targets']} == graph, generated_graph['targets']
    assert [(product['name'], product['targets']) for product in generated_graph['products']] == [
        ('RootA', ['RootA']), ('RootB', ['RootB'])], generated_graph['products']
    app = work / 'MultiPublicCpp20GeneratedConsumer'
    write(app, 'Package.swift',
          (consumer / 'Package.swift').read_text().replace('MultiPublicCpp20Reference', 'MultiPublicCpp20Generated'))
    for path in ('Sources/SwiftSmoke/main.swift', 'Sources/CppSmoke/main.cpp'):
        write(app, path, (consumer / path).read_text())
    for mode in ('debug', 'release'):
        for executable in ('SwiftSmoke', 'CppSmoke'):
            run('swift', 'run', '--package-path', app, '-c', mode, executable, env=env)
    rejected = work / 'MultiPublicCpp20Rejected'
    for targets, flags, cmake_variant, reason in (
        (['RootA', 'RootB'], ['--export-dependency-headers'], cmake,
         'Multiple-product conversion infers each library'),
        ([], options, cmake, 'Automatic PUBLIC header export requires only local static library products'),
        (['RootA', 'RootB'], options, cmake + 'target_include_directories(RootB PRIVATE hidden/include)\n',
         'PUBLIC includes from the proven direct CMake link'),
        (['RootA', 'RootB'], options, cmake + 'set_property(TARGET RootB PROPERTY CXX_STANDARD 17)\n',
         'SwiftPM requires a single C++ standard and dialect across this package.'),
        (['RootA', 'RootB'], options, cmake + 'target_compile_definitions(RootB PRIVATE INTERNAL_ROOT=1)\n',
         'PUBLIC C++ definitions or flags'),
    ):
        write(source, 'CMakeLists.txt', cmake_variant)
        result = subprocess.run([converter, source, *targets, *flags, '--stage-dir', rejected],
                                capture_output=True, text=True)
        assert result.returncode != 0 and reason in result.stderr, result.stderr
        assert not rejected.exists() and not (source / 'Package.swift').exists()
    write(source, 'CMakeLists.txt', cmake)
    print('PASS: generated C++20 products share one PUBLIC dependency and isolate its PRIVATE headers')
    verify_generated_shared_product(work, source, converter, options, headers, env, cxx=True)
    verify_generated_private_cpp_products(work, source, converter, options, env)


with tempfile.TemporaryDirectory(prefix='cmake2spm-sdk-source-') as d:
    verify(Path(d).resolve())
    verify_direct_public_source(Path(d).resolve())
    verify_public_diamond_probe(Path(d).resolve())
    verify_public_private_boundaries(Path(d).resolve())
    verify_two_private_c_owners(Path(d).resolve())
    verify_cpp20_private_leaf_reference(Path(d).resolve())
    verify_shared_private_c_leaf_reference(Path(d).resolve())
    verify_nested_private_c_reference(Path(d).resolve())
    verify_multiple_public_products_reference(Path(d).resolve())
    verify_multiple_public_cpp20_products_reference(Path(d).resolve())
