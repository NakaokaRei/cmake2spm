"""Keep CMake-only directories while excluding them from SwiftPM's scan."""
from pathlib import Path
import json
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def write(folder, relative, contents):
    path = folder / relative
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(contents)
    return path


def swift_build(package, *options):
    return subprocess.run(['swift', 'build', '--package-path', package, *options],
                          text=True, capture_output=True)


def run(*args):
    result = subprocess.run(args, text=True, capture_output=True)
    assert result.returncode == 0, result.stdout + result.stderr
    return result.stdout


def reject(expected, *args):
    result = subprocess.run(args, text=True, capture_output=True)
    choices = (expected,) if isinstance(expected, str) else expected
    assert result.returncode != 0 and any(choice in result.stderr for choice in choices), result.stdout + result.stderr


def verify(work):
    source = work / 'CMakeReader'
    write(source, 'CMakeLists.txt', """cmake_minimum_required(VERSION 4.2)
project(Reader LANGUAGES C)
add_subdirectory(vendor)
add_library(Reader STATIC src/reader.c)
target_include_directories(Reader PUBLIC include)
""")
    write(source, 'vendor/CMakeLists.txt', '# Required during configure.\n')
    relative = 'vendor/locales/en.lproj/Localizable.strings'
    contents = '"title" = "example";\n'
    write(source, relative, contents)
    write(source, 'include/Reader.h', 'int read_value(void);\n')
    write(source, 'src/reader.c', 'int read_value(void) { return 42; }\n')
    write(source, 'data/cfg.txt', 'unchanged\n')
    opts = [ROOT / 'build/cmake2spm', source, 'Reader', '--headers', 'include']
    unusable = work / 'Unusable'
    staged_result = subprocess.run([*opts, '--stage-dir', unusable], text=True, capture_output=True)
    assert staged_result.returncode == 0, staged_result.stderr
    assert '--target-exclude "vendor/locales/en.lproj"' in staged_result.stderr
    assert '--target-exclude' not in staged_result.stdout
    assert (unusable / relative).read_text() == contents
    result = swift_build(unusable)
    assert result.returncode != 0 and 'defaultLocalization' in result.stderr, result.stderr
    reject('add_subdirectory', *opts, '--stage-exclude', 'vendor', '--print-manifest')

    staged = work / 'Staged'
    extra = ['--target-exclude', 'vendor', '--resource', 'data/cfg.txt']
    preview = run(*opts, *extra, '--print-manifest')
    excluded_result = subprocess.run([*opts, *extra, '--stage-dir', staged], text=True, capture_output=True)
    assert excluded_result.returncode == 0, excluded_result.stderr
    assert 'SwiftPM may scan localized strings' not in excluded_result.stderr
    assert (staged / 'Package.swift').read_text() == preview
    assert '"vendor"' in preview and 'defaultLocalization' not in preview
    assert (staged / relative).read_text() == contents
    assert (staged / 'SwiftPMResources/Data/data/cfg.txt').read_text() == 'unchanged\n'
    (staged / 'CMakeLists.txt').unlink()
    for config in ('debug', 'release'):
        result = swift_build(staged, '-c', config)
        assert result.returncode == 0, result.stdout + result.stderr

    for directory, problem in [('include', 'header search directory'),
                               ('src', 'compiled source'), ('../', 'project-relative directory'),
                               ('missing', 'project-relative directory')]:
        bad = work / 'Rejected'
        reject(problem, *opts, '--target-exclude', directory, '--stage-dir', bad)
        assert not bad.exists()
    reject('runtime resource', *opts, '--resource', 'data/cfg.txt',
           '--target-exclude', 'data', '--print-manifest')
    reject('target exclusion', *opts, '--target-exclude', 'vendor',
           '--target-exclude', 'vendor/locales', '--print-manifest')
    reject('requires staged conversion', *opts, '--target-exclude', 'vendor')
    # Do not recommend excluding a path used during C/C++ compilation.
    cmake = source / 'CMakeLists.txt'
    with cmake.open('a') as stream:
        stream.write('target_include_directories(Reader PRIVATE vendor/locales)\n')
    protected = subprocess.run([*opts, '--stage-dir', work / 'Protected'], text=True, capture_output=True)
    assert protected.returncode == 0, protected.stderr
    assert 'SwiftPM may scan localized strings' not in protected.stderr
    print('PASS: SwiftPM target exclusions retain CMake inputs and reject overlapping build files')
    print('PASS: staged localization advice names the directory without changing the manifest')


def verify_narrow_path(work):
    source = work / 'NarrowSource'
    cmake = write(source, 'CMakeLists.txt', """cmake_minimum_required(VERSION 4.2)
project(Narrow LANGUAGES C)
add_library(Greeter STATIC sdk/src/greeter.c)
target_include_directories(Greeter PUBLIC sdk/include PRIVATE sdk/internal)
""")
    write(source, 'sdk/include/Greeter.h', 'int greeting_value(void);\n')
    write(source, 'sdk/internal/value.h', '#define GREETING_VALUE 42\n')
    write(source, 'sdk/src/greeter.c',
          '#include "Greeter.h"\n#include <value.h>\nint greeting_value(void) { return GREETING_VALUE; }\n')
    relative = 'docs/de.lproj/Localizable.strings'
    localized = '"hello" = "Hallo";\n'
    write(source, relative, localized)

    opts = [ROOT / 'build/cmake2spm', source, 'Greeter', '--headers', 'sdk/include']
    baseline = run(*opts, '--print-manifest')
    assert 'path: "."' in baseline and '"sdk/src/greeter.c"' in baseline, baseline
    narrow = [*opts, '--narrow-target-path']
    preview = run(*narrow, '--print-manifest')
    for snippet in ('path: "sdk"', 'sources: ["src/greeter.c"]',
                    'publicHeadersPath: "include"', '.headerSearchPath("internal")'):
        assert snippet in preview, preview
    staged = work / 'NarrowStaged'
    result = subprocess.run([*narrow, '--stage-dir', staged], text=True, capture_output=True)
    assert result.returncode == 0, result.stderr
    assert '--target-exclude' not in result.stderr, result.stderr
    assert (staged / 'Package.swift').read_text() == preview
    assert (staged / relative).read_text() == localized
    (staged / 'CMakeLists.txt').unlink()
    consumer = work / 'NarrowConsumer'
    write(consumer, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Consumer",
    dependencies: [.package(name: "Generated", path: "../NarrowStaged")],
    targets: [.executableTarget(name: "Smoke", dependencies: [
        .product(name: "Greeter", package: "Generated")
    ])])
""")
    write(consumer, 'Sources/Smoke/main.swift', 'import Greeter\nprecondition(greeting_value() == 42)\n')
    for mode in ('debug', 'release'):
        run('swift', 'run', '--package-path', consumer, '-c', mode, 'Smoke')
    reject('standalone static source library', *narrow, '--target-exclude', 'docs', '--print-manifest')

    # A second separate include root makes the common ancestor the package root.
    write(source, 'shared/unused.h', '\n')
    with cmake.open('a') as stream:
        stream.write('target_include_directories(Greeter PRIVATE shared)\n')
    assert run(*narrow, '--print-manifest') == run(*opts, '--print-manifest')
    print('PASS: narrower target path avoids unrelated localization and preserves public and private headers')


def verify_discovered_narrow_paths(work):
    source = work / 'AutoNarrowSource'
    cmake = write(source, 'CMakeLists.txt', """cmake_minimum_required(VERSION 4.5)
project(AutoNarrow LANGUAGES C)
add_library(Left STATIC left/src/left.c)
add_library(Right STATIC right/src/right.c)
target_include_directories(Left PUBLIC left/include PRIVATE left/internal)
target_include_directories(Right PUBLIC right/include PRIVATE right/internal)
""")
    for product, value in (('Left', 17), ('Right', 25)):
        key = product.lower()
        write(source, f'{key}/include/{product}.h', f'int {key}_value(void);\n')
        write(source, f'{key}/internal/value.h', f'#define SENTINEL {value}\n')
        write(source, f'{key}/src/{key}.c',
              f'#include "{product}.h"\n#include <value.h>\nint {key}_value(void) {{ return SENTINEL; }}\n')
    relative = 'docs/fr.lproj/Localizable.strings'
    localized = '"hello" = "Bonjour";\n'
    write(source, relative, localized)
    opts = [ROOT / 'build/cmake2spm', source, '--narrow-target-path']
    preview = run(*opts, '--print-manifest')
    for product in ('Left', 'Right'):
        key = product.lower()
        for snippet in (f'.library(name: "{product}", targets: ["{product}"])',
                        f'path: "{key}"', f'sources: ["src/{key}.c"]'):
            assert snippet in preview, preview
    assert preview.count('.headerSearchPath("internal")') == 2, preview
    assert preview.count('publicHeadersPath: "include"') == 2, preview
    assert 'path: "."' not in preview, preview
    assert run(ROOT / 'build/cmake2spm', source, 'Left', 'Right',
               '--narrow-target-path', '--print-manifest') == preview
    stage = work / 'AutoNarrowStaged'
    run(*opts, '--stage-dir', stage)
    assert (stage / 'Package.swift').read_text() == preview
    assert (stage / relative).read_text() == localized
    (stage / 'CMakeLists.txt').unlink()
    consumer = work / 'AutoNarrowConsumer'
    write(consumer, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Consumer",
    dependencies: [.package(name: "Generated", path: "../AutoNarrowStaged")],
    targets: [.executableTarget(name: "Smoke", dependencies: [
        .product(name: "Left", package: "Generated"), .product(name: "Right", package: "Generated")
    ])])
""")
    write(consumer, 'Sources/Smoke/main.swift',
          'import Left\nimport Right\nprecondition(left_value() == 17 && right_value() == 25)\n')
    for mode in ('debug', 'release'):
        run('swift', 'run', '--package-path', consumer, '-c', mode, 'Smoke')
    # A root-level shared include keeps only that target rooted at the package.
    write(source, 'shared/extra.h', '\n')
    with cmake.open('a') as stream:
        stream.write('target_include_directories(Right PRIVATE shared)\n')
    fallback = run(*opts, '--print-manifest')
    assert fallback.count('path: "."') == 1 and 'path: "left"' in fallback, fallback
    assert 'sources: ["right/src/right.c"]' in fallback, fallback
    print('PASS: automatically discovered static products use separate SwiftPM target paths and private headers')
    write(source, 'right/src/right.c',
          '#include "Right.h"\n#include "Left.h"\n#include <value.h>\n'
          'int right_value(void) { return left_value() + SENTINEL; }\n')
    # The linking target falls back to the project root, so this case intentionally
    # removes the unrelated localization before testing the consumer.
    (source / relative).unlink()
    (source / relative).parent.rmdir()
    without_link = cmake.read_text().replace('target_include_directories(Right PRIVATE shared)\n', '')
    cmake.write_text(without_link + 'target_link_libraries(Right PRIVATE Left)\n')
    preview = run(*opts, '--print-manifest')
    assert preview.count('path: "."') == 1 and 'path: "left"' in preview, preview
    assert 'dependencies: ["Left"]' in preview, preview
    assert '.headerSearchPath("left/include")' in preview, preview
    assert preview.count('.target(\n            name: "Left",') == 1, preview
    assert run(ROOT / 'build/cmake2spm', source, 'Right', 'Left',
               '--narrow-target-path', '--print-manifest') == preview
    linked_stage = work / 'LinkedNarrowStaged'
    run(*opts, '--stage-dir', linked_stage)
    assert (linked_stage / 'Package.swift').read_text() == preview
    (linked_stage / 'CMakeLists.txt').unlink()
    linked_consumer = work / 'LinkedNarrowConsumer'
    write(linked_consumer, 'Package.swift',
          (consumer / 'Package.swift').read_text()
          .replace('AutoNarrowStaged', 'LinkedNarrowStaged')
          .replace('.product(name: "Left", package: "Generated"), ', ''))
    write(linked_consumer, 'Sources/Smoke/main.swift',
          'import Right\nprecondition(right_value() == 42)\n')
    for mode in ('debug', 'release'):
        run('swift', 'run', '--package-path', linked_consumer, '-c', mode, 'Smoke')
    # The owner must also have a common directory below the package root.
    hidden = work / 'HiddenDepNarrowRejected'
    reject('--narrow-target-path requires', ROOT / 'build/cmake2spm', source, 'Right', '--auto-headers',
           '--narrow-target-path', '--stage-dir', hidden)
    assert not hidden.exists()
    cmake.write_text(without_link + 'target_link_libraries(Right PUBLIC Left)\n')
    public = work / 'PublicDepNarrowRejected'
    reject(('--narrow-target-path requires', '--auto-headers found multiple public include directories'),
           *opts, '--stage-dir', public)
    assert not public.exists()
    print('PASS: narrower target paths preserve direct PRIVATE links between selected products')


def verify_hidden_narrow_path(work):
    source = work / 'PrivateLeafSource'
    cmake = write(source, 'CMakeLists.txt', """cmake_minimum_required(VERSION 4.5)
project(PrivateLeaf LANGUAGES C)
add_library(Inner STATIC sdk/inner/src/inner.c)
target_include_directories(Inner PUBLIC sdk/inner/internal)
add_library(PublicApi STATIC sdk/outer/src/outer.c)
target_include_directories(PublicApi PUBLIC sdk/outer/include)
target_link_libraries(PublicApi PRIVATE Inner)
""")
    write(source, 'sdk/inner/internal/Inner.h', 'int inner_number(void);\n')
    write(source, 'sdk/inner/src/inner.c', '#include <Inner.h>\nint inner_number(void) { return 41; }\n')
    write(source, 'sdk/outer/include/PublicApi.h', 'int public_number(void);\n')
    write(source, 'sdk/outer/src/outer.c',
          '#include <Inner.h>\n#include <PublicApi.h>\nint public_number(void) { return inner_number() + 1; }\n')
    localization = 'docs/fr.lproj/Localizable.strings'
    localized = '"answer" = "réponse";\n'
    write(source, localization, localized)

    opts = [ROOT / 'build/cmake2spm', source, 'PublicApi', '--headers', 'sdk/outer/include']
    legacy = run(*opts, '--print-manifest')
    assert legacy.count('path: "."') == 2 and 'publicHeadersPath: "SwiftPMHeaders/Inner"' in legacy, legacy
    narrow = [*opts, '--narrow-target-path']
    preview = run(*narrow, '--print-manifest')
    for snippet in ('path: "sdk"', 'path: "sdk/inner"', 'dependencies: ["Inner"]',
                    '.headerSearchPath("inner/internal")', '.headerSearchPath("internal")',
                    'publicHeadersPath: "SwiftPMHeaders"'):
        assert snippet in preview, preview
    assert 'path: "."' not in preview and '.library(name: "Inner"' not in preview, preview
    assert '.library(name: "PublicApi"' in preview, preview
    assert not (source / 'sdk/inner/SwiftPMHeaders').exists()
    reject('--narrow-target-path requires staged conversion', *narrow)
    assert not (source / 'Package.swift').exists()

    stage = work / 'PrivateLeafStaged'
    run(*narrow, '--stage-dir', stage)
    assert (stage / 'Package.swift').read_text() == preview
    assert (stage / localization).read_text() == localized
    assert (stage / 'sdk/inner/SwiftPMHeaders/module.modulemap').read_text() == 'module Inner {}\n'
    assert not (stage / 'SwiftPMHeaders').exists()
    assert not (source / 'sdk/inner/SwiftPMHeaders').exists()
    (stage / 'CMakeLists.txt').unlink()
    consumer = work / 'PrivateLeafConsumer'
    write(consumer, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Consumer",
    dependencies: [.package(name: "Generated", path: "../PrivateLeafStaged")],
    targets: [.executableTarget(name: "Smoke", dependencies: [
        .product(name: "PublicApi", package: "Generated")
    ])])
""")
    write(consumer, 'Sources/Smoke/main.swift',
          'import PublicApi\nprecondition(public_number() == 42)\n')
    for mode in ('debug', 'release'):
        run('swift', 'run', '--package-path', consumer, '-c', mode, 'Smoke')
    assert run(*opts, '--print-manifest') == legacy

    colliding_file = write(source, 'sdk/inner/swiftpmheaders/keep.txt', 'keep\n')
    collision = work / 'PrivateLeafCollision'
    reject('header directory already exists', *narrow, '--stage-dir', collision)
    assert not collision.exists() and colliding_file.read_text() == 'keep\n'
    colliding_file.unlink()
    colliding_file.parent.rmdir()

    cmake.write_text(cmake.read_text().replace('PRIVATE Inner', 'PUBLIC Inner'))
    unsupported = work / 'PrivateLeafPublicRejected'
    reject('--narrow-target-path requires', *narrow, '--stage-dir', unsupported)
    assert not unsupported.exists()
    print('PASS: narrowed targets retain an unpublished direct PRIVATE source dependency')


def verify_multiple_hidden_narrow_paths(work):
    source = work / 'PrivateLeavesSource'
    cmake = write(source, 'CMakeLists.txt', """cmake_minimum_required(VERSION 4.5)
project(PrivateLeaves LANGUAGES C)
foreach(dependency IN ITEMS First Second Third)
    add_library(${dependency} STATIC sdk/leaves/src/${dependency}.c)
    target_include_directories(${dependency} PUBLIC sdk/leaves/include)
endforeach()
add_library(PublicSum STATIC sdk/sum/src/sum.c)
target_include_directories(PublicSum PUBLIC sdk/sum/include)
target_link_libraries(PublicSum PRIVATE First Second Third)
""")
    for leaf, value in (('First', 11), ('Second', 20), ('Third', 11)):
        write(source, f'sdk/leaves/include/{leaf}.h', f'int {leaf.lower()}_number(void);\n')
        write(source, f'sdk/leaves/src/{leaf}.c',
              f'#include <{leaf}.h>\nint {leaf.lower()}_number(void) {{ return {value}; }}\n')
    write(source, 'sdk/sum/include/PublicSum.h', 'int total_value(void);\n')
    write(source, 'sdk/sum/src/sum.c',
          '#include <First.h>\n#include <Second.h>\n#include <Third.h>\n#include <PublicSum.h>\n'
          'int total_value(void) { return first_number() + second_number() + third_number(); }\n')
    locale = 'docs/fr.lproj/Localizable.strings'
    write(source, locale, '"total" = "total";\n')

    command = [ROOT / 'build/cmake2spm', source, 'PublicSum', '--headers', 'sdk/sum/include',
               '--narrow-target-path']
    stage = work / 'PrivateLeavesStaged'
    preview = run(*command, '--print-manifest')
    run(*command, '--stage-dir', stage)
    assert (stage / 'Package.swift').read_text() == preview
    assert preview.count('path: "sdk/leaves"') == 3 and 'path: "sdk"' in preview, preview
    assert '.library(name: "PublicSum"' in preview and 'path: "."' not in preview, preview
    reserved = stage / 'sdk/leaves/SwiftPMHeaders'
    assert {path.name for path in reserved.iterdir()} == {'First', 'Second', 'Third'}
    for leaf in ('First', 'Second', 'Third'):
        assert f'.library(name: "{leaf}"' not in preview, preview
        assert f'publicHeadersPath: "SwiftPMHeaders/{leaf}"' in preview, preview
        assert (reserved / leaf / 'module.modulemap').read_text() == f'module {leaf} {{}}\n'
    assert (stage / locale).read_bytes() == (source / locale).read_bytes()
    assert not (source / 'sdk/leaves/SwiftPMHeaders').exists()
    (stage / 'CMakeLists.txt').unlink()
    consumer = work / 'PrivateLeavesConsumer'
    write(consumer, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Consumer",
    dependencies: [.package(name: "Generated", path: "../PrivateLeavesStaged")],
    targets: [.executableTarget(name: "Smoke", dependencies: [
        .product(name: "PublicSum", package: "Generated")
    ])])
""")
    write(consumer, 'Sources/Smoke/main.swift', 'import PublicSum\nprecondition(total_value() == 42)\n')
    for configuration in ('debug', 'release'):
        run('swift', 'run', '--package-path', consumer, '-c', configuration, 'Smoke')

    original = cmake.read_text()
    for label, overlay in (
        ('Public', original.replace('PRIVATE First Second Third', 'PRIVATE First Second PUBLIC Third')),
        ('OrderOnly', original + 'add_dependencies(Second Third)\n'),
    ):
        cmake.write_text(overlay)
        rejected = work / f'PrivateLeaves{label}Rejected'
        reject(('--narrow-target-path requires', 'Unsupported non-link build dependency'),
               *command, '--stage-dir', rejected)
        assert not rejected.exists() and not (source / 'Package.swift').exists()
    print('PASS: narrowed target paths preserve three unpublished PRIVATE static libraries')


def probe_private_static_diamond(work):
    source = work / 'PrivateDiamondProbe'
    write(source, 'CMakeLists.txt', """cmake_minimum_required(VERSION 4.5)
project(PrivateDiamond LANGUAGES C)
foreach(node IN ITEMS Owner Left Right Leaf)
    add_library(${node} STATIC sdk/${node}/source.c)
    target_include_directories(${node} PUBLIC sdk/${node}/include)
endforeach()
target_link_libraries(Owner PRIVATE Left Right)
target_link_libraries(Left PRIVATE Leaf)
target_link_libraries(Right PRIVATE Leaf)
add_executable(probe main.c)
target_link_libraries(probe PRIVATE Owner)
""")
    for node in ('Owner', 'Left', 'Right', 'Leaf'):
        write(source, f'sdk/{node}/include/{node}.h', f'int {node.lower()}_value(void);\n')
    for node in ('Left', 'Right'):
        write(source, f'sdk/{node}/source.c',
              f'#include <Leaf.h>\nint {node.lower()}_value(void) {{ return leaf_value() + 1; }}\n')
    write(source, 'sdk/Owner/source.c',
          '#include <Left.h>\n#include <Right.h>\n'
          'int owner_value(void) { return left_value() + right_value(); }\n')
    write(source, 'sdk/Leaf/source.c', 'int leaf_value(void) { return 20; }\n')
    write(source, 'main.c', '#include <Owner.h>\nint main(void) { return owner_value() != 42; }\n')

    build = work / 'PrivateDiamondBuild'
    write(build, '.cmake/api/v1/query/codemodel-v2', '')
    run('cmake', '-S', source, '-B', build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release')
    reply = build / '.cmake/api/v1/reply'
    (index_file,) = sorted(reply.glob('index-*.json'))
    index = json.loads(index_file.read_text())
    model = json.loads((reply / index['reply']['codemodel-v2']['jsonFile']).read_text())
    (config,) = [entry for entry in model['configurations'] if entry['name'] == 'Release']
    targets = {entry['name']: json.loads((reply / entry['jsonFile']).read_text())
               for entry in config['targets']}
    names = {target['id']: name for name, target in targets.items()}
    direct_expected = {'Owner': {'Left', 'Right'}, 'Left': {'Leaf'}, 'Right': {'Leaf'},
                       'Leaf': set(), 'probe': {'Owner'}}
    for name, target in sorted(targets.items()):
        graph = target['backtraceGraph']

        def link_command(edge):
            if 'backtrace' not in edge:
                return None
            site = graph['nodes'][edge['backtrace']]
            return graph['commands'][site['command']] if 'command' in site else None

        direct = {names[edge['id']] for edge in target.get('linkLibraries', [])
                  if 'id' in edge and 'fromDependency' not in edge
                  and link_command(edge) == 'target_link_libraries'}
        assert direct == direct_expected[name], (name, direct)
        for field in ('linkLibraries', 'interfaceLinkLibraries', 'compileDependencies',
                      'interfaceCompileDependencies', 'dependencies'):
            evidence = []
            for edge in target.get(field, []):
                if 'id' not in edge:
                    continue
                evidence.append({
                    'target': names.get(edge['id'], edge['id']),
                    'via': edge.get('fromDependency'),
                    'site': link_command(edge),
                    'keys': sorted(edge),
                })
            print(f'PRIVATE diamond {name} {field}: {json.dumps(evidence, sort_keys=True)}')
    owner = targets['Owner']
    owner_includes = {Path(entry['path']).resolve() for group in owner['compileGroups']
                      for entry in group.get('includes', [])}
    assert source / 'sdk/Left/include' in owner_includes
    assert source / 'sdk/Right/include' in owner_includes
    assert source / 'sdk/Leaf/include' not in owner_includes
    run('cmake', '--build', build, '--target', 'probe')
    run(build / 'probe')
    print('PASS: CMake File API and native linkage preserve a private static diamond')

    locale = 'docs/de.lproj/Localizable.strings'
    write(source, locale, '"total" = "Summe";\n')
    stage = work / 'PrivateDiamondStaged'
    command = [ROOT / 'build/cmake2spm', source, 'Owner', '--headers', 'sdk/Owner/include',
               '--narrow-target-path']
    preview = run(*command, '--print-manifest')
    run(*command, '--stage-dir', stage)
    assert (stage / 'Package.swift').read_text() == preview
    assert preview.count('name: "Leaf",') == 1 and 'path: "."' not in preview, preview
    assert re.search(r'name: "Owner",\s+dependencies: \["Left", "Right"\]', preview), preview
    for internal in ('Left', 'Right', 'Leaf'):
        assert f'.library(name: "{internal}"' not in preview, preview
    for side in ('Left', 'Right'):
        assert re.search(rf'name: "{side}",\s+dependencies: \["Leaf"\]', preview), preview
    assert (stage / 'sdk/Leaf/SwiftPMHeaders/Leaf/module.modulemap').read_text() == 'module Leaf {}\n'
    assert (stage / locale).read_bytes() == (source / locale).read_bytes()
    (stage / 'CMakeLists.txt').unlink()
    consumer = work / 'PrivateDiamondConsumer'
    write(consumer, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Consumer",
    dependencies: [.package(name: "Generated", path: "../PrivateDiamondStaged")],
    targets: [.executableTarget(name: "Smoke", dependencies: [
        .product(name: "Owner", package: "Generated")
    ])])
""")
    write(consumer, 'Sources/Smoke/main.swift', 'import Owner\nprecondition(owner_value() == 42)\n')
    for configuration in ('debug', 'release'):
        run('swift', 'run', '--package-path', consumer, '-c', configuration, 'Smoke')

    # Selecting both the owner and one dependency must expose only those products.
    multi = [ROOT / 'build/cmake2spm', source, 'Owner', 'Right', '--narrow-target-path']
    multi_stage = work / 'PrivateDiamondMultiStaged'
    multi_preview = run(*multi, '--print-manifest')
    run(*multi, '--stage-dir', multi_stage)
    assert (multi_stage / 'Package.swift').read_text() == multi_preview
    assert 'path: "."' not in multi_preview, multi_preview
    assert multi_preview.count('name: "Leaf",') == 1, multi_preview
    for name in ('Owner', 'Right'):
        assert f'.library(name: "{name}"' in multi_preview, multi_preview
    for name in ('Left', 'Leaf'):
        assert f'.library(name: "{name}"' not in multi_preview, multi_preview
    for name, links in (('Owner', '"Left", "Right"'), ('Left', '"Leaf"'), ('Right', '"Leaf"')):
        assert re.search(rf'name: "{name}",\s+dependencies: \[{links}\]', multi_preview), multi_preview
    assert not (multi_stage / 'SwiftPMHeaders').exists()
    assert (multi_stage / locale).read_bytes() == (source / locale).read_bytes()
    (multi_stage / 'CMakeLists.txt').unlink()
    multi_consumer = work / 'PrivateDiamondMultiConsumer'
    write(multi_consumer, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Consumer",
    dependencies: [.package(name: "Generated", path: "../PrivateDiamondMultiStaged")],
    targets: [.executableTarget(name: "Smoke", dependencies: [
        .product(name: "Owner", package: "Generated"),
        .product(name: "Right", package: "Generated")
    ])])
""")
    write(multi_consumer, 'Sources/Smoke/main.swift',
          'import Owner\nimport Right\nprecondition(owner_value() == 42 && right_value() == 21)\n')
    for configuration in ('debug', 'release'):
        run('swift', 'run', '--package-path', multi_consumer, '-c', configuration, 'Smoke')

    cmake = source / 'CMakeLists.txt'
    cmake.write_text(cmake.read_text().replace('Left PRIVATE Leaf', 'Left PUBLIC Leaf'))
    rejected = work / 'PublicInnerDiamondRejected'
    reject('--narrow-target-path requires', *command, '--stage-dir', rejected)
    assert not rejected.exists()
    multi_rejected = work / 'PublicInnerMultiDiamondRejected'
    reject(('--narrow-target-path requires', '--auto-headers found multiple public include directories'),
           *multi, '--stage-dir', multi_rejected)
    assert not multi_rejected.exists()
    print('PASS: Swift consumes one product backed by a private static dependency diamond')
    print('PASS: two selected products share unpublished PRIVATE static dependencies')



def probe_manually_grouped_cycle(work, source):
    package = work / 'GroupedPrivateCycle'
    for relative in ('alpha/entry.c', 'alpha/value.c', 'alpha/include/Alpha.h', 'beta/entry.c'):
        destination = package / 'Sources/Alpha' / relative
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes((source / 'sdk' / relative).read_bytes())
    write(package, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "GroupedPrivateCycle",
    products: [.library(name: "Alpha", targets: ["Alpha"])],
    targets: [.target(name: "Alpha",
        sources: ["alpha/entry.c", "alpha/value.c", "beta/entry.c"],
        publicHeadersPath: "alpha/include")])
""")
    consumer = work / 'GroupedPrivateCycleConsumer'
    write(consumer, 'Package.swift', """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Consumer",
    dependencies: [.package(name: "GroupedPrivateCycle", path: "../GroupedPrivateCycle")],
    targets: [.executableTarget(name: "Smoke", dependencies: [
        .product(name: "Alpha", package: "GroupedPrivateCycle")
    ])])
""")
    write(consumer, 'Sources/Smoke/main.swift', 'import Alpha\nprecondition(alpha_entry() == 42)\n')
    for mode in ('debug', 'release'):
        run('swift', 'run', '--package-path', consumer, '-c', mode, 'Smoke')
    print('PASS: one manually grouped SwiftPM C target preserves the private cycle fixture')


def probe_static_archive_selection(work, source):
    # An archive member can define a conflicting symbol and still remain unused
    # in the original link. Passing every source as an object changes that.
    variant = work / 'PrivateCycleArchiveSelection'
    for path in sorted(source.rglob('*')):
        if path.is_file():
            relative = path.relative_to(source)
            destination = variant / relative
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_bytes(path.read_bytes())
    write(variant, 'sdk/alpha/unused.c', 'int unused_duplicate(void) { return 1; }\n')
    write(variant, 'sdk/beta/unused.c', 'int unused_duplicate(void) { return -1; }\n')
    cmake = variant / 'CMakeLists.txt'
    cmake.write_text(cmake.read_text() + '\ntarget_sources(Alpha PRIVATE sdk/alpha/unused.c)\n'
                     'target_sources(Beta PRIVATE sdk/beta/unused.c)\n')
    build = work / 'PrivateCycleArchiveSelectionBuild'
    run('cmake', '-S', variant, '-B', build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release')
    run('cmake', '--build', build, '--target', 'probe')
    run(build / 'probe')

    flattened = work / 'PrivateCycleAllObjects'
    result = subprocess.run([
        'cc', '-I', variant / 'sdk/alpha/include', variant / 'main.c',
        variant / 'sdk/alpha/entry.c', variant / 'sdk/alpha/value.c',
        variant / 'sdk/alpha/unused.c', variant / 'sdk/beta/entry.c', variant / 'sdk/beta/unused.c',
        '-o', flattened,
    ], text=True, capture_output=True)
    assert result.returncode != 0 and not flattened.exists(), result.stdout + result.stderr
    diagnostic = result.stderr.lower()
    assert 'unused_duplicate' in diagnostic and (
        'duplicate symbol' in diagnostic or 'multiple definition' in diagnostic
    ), result.stdout + result.stderr
    print('PASS: a private static cycle may rely on archive member selection')


def probe_private_static_cycle(work):
    source = work / 'PrivateCycleProbe'
    write(source, 'CMakeLists.txt', """cmake_minimum_required(VERSION 4.5)
project(PrivateCycle LANGUAGES C)
add_library(Alpha STATIC sdk/alpha/entry.c sdk/alpha/value.c)
target_include_directories(Alpha PUBLIC sdk/alpha/include)
add_library(Beta STATIC sdk/beta/entry.c)
target_link_libraries(Alpha PRIVATE Beta)
target_link_libraries(Beta PRIVATE Alpha)
add_executable(probe main.c)
target_link_libraries(probe PRIVATE Alpha)
""")
    write(source, 'sdk/alpha/include/Alpha.h', 'int alpha_entry(void);\nint alpha_value(void);\n')
    write(source, 'sdk/alpha/entry.c',
          '#include <Alpha.h>\nint beta_entry(void);\nint alpha_entry(void) { return beta_entry(); }\n')
    write(source, 'sdk/alpha/value.c', '#include <Alpha.h>\nint alpha_value(void) { return 42; }\n')
    write(source, 'sdk/beta/entry.c',
          '#include <Alpha.h>\nint beta_entry(void) { return alpha_value(); }\n')
    write(source, 'main.c', '#include <Alpha.h>\nint main(void) { return alpha_entry() != 42; }\n')
    build = work / 'PrivateCycleBuild'
    write(build, '.cmake/api/v1/query/codemodel-v2', '')
    run('cmake', '-S', source, '-B', build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release')
    reply = build / '.cmake/api/v1/reply'
    (index,) = [json.loads(p.read_text()) for p in reply.glob('index-*.json')]
    model = json.loads((reply / index['reply']['codemodel-v2']['jsonFile']).read_text())
    (config,) = [entry for entry in model['configurations'] if entry['name'] == 'Release']
    targets = {entry['name']: json.loads((reply / entry['jsonFile']).read_text())
               for entry in config['targets']}
    names = {target['id']: name for name, target in targets.items()}
    for name, required in (('Alpha', 'Beta'), ('Beta', 'Alpha')):
        target = targets[name]
        bt = target['backtraceGraph']
        direct = {names[edge['id']] for edge in target.get('linkLibraries', [])
                  if 'id' in edge and 'fromDependency' not in edge and 'backtrace' in edge
                  and 'command' in bt['nodes'][edge['backtrace']]
                  and bt['commands'][bt['nodes'][edge['backtrace']]['command']] == 'target_link_libraries'}
        assert direct == {required}, (name, direct)
        print(f'PRIVATE static cycle {name} has direct link to {required}')
    fragments = targets['probe'].get('link', {}).get('commandFragments', [])
    print('PRIVATE static cycle native linker archive inputs:',
          [entry['fragment'] for entry in fragments if entry.get('role') == 'libraries'])
    run('cmake', '--build', build, '--target', 'probe')
    run(build / 'probe')
    probe_manually_grouped_cycle(work, source)
    probe_static_archive_selection(work, source)
    rejected = work / 'PrivateCycleRejected'
    reject('Cycle in linked CMake targets: Alpha -> Beta -> Alpha',
           ROOT / 'build/cmake2spm', source, 'Alpha', '--headers', 'sdk/alpha/include',
           '--narrow-target-path', '--stage-dir', rejected)
    assert not rejected.exists() and not (source / 'Package.swift').exists()
    reverse = work / 'ReversePrivateCycleRejected'
    write(source, 'sdk/beta/include/Beta.h', 'int beta_entry(void);\n')
    cmake = source / 'CMakeLists.txt'
    cmake.write_text(cmake.read_text().replace('target_link_libraries(Alpha PRIVATE Beta)',
        'target_include_directories(Beta PUBLIC sdk/beta/include)\ntarget_link_libraries(Alpha PRIVATE Beta)'))
    reject('Cycle in linked CMake targets: Beta -> Alpha -> Beta',
           ROOT / 'build/cmake2spm', source, 'Beta', '--headers', 'sdk/beta/include',
           '--narrow-target-path', '--stage-dir', reverse)
    assert not reverse.exists() and not (source / 'Package.swift').exists()
    print('PASS: CMake links a real private static cycle and conversion rejects it without partial output')


with tempfile.TemporaryDirectory(prefix='cmake2spm-target-exclude-') as scratch:
    verify(Path(scratch).resolve())
    verify_narrow_path(Path(scratch).resolve())
    verify_discovered_narrow_paths(Path(scratch).resolve())
    verify_hidden_narrow_path(Path(scratch).resolve())
    verify_multiple_hidden_narrow_paths(Path(scratch).resolve())
    probe_private_static_diamond(Path(scratch).resolve())
    probe_private_static_cycle(Path(scratch).resolve())
