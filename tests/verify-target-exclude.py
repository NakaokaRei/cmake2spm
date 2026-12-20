"""Keep CMake-only directories while excluding them from SwiftPM's scan."""
from pathlib import Path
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
    assert result.returncode != 0 and expected in result.stderr, result.stdout + result.stderr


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


with tempfile.TemporaryDirectory(prefix='cmake2spm-target-exclude-') as scratch:
    verify(Path(scratch).resolve())
    verify_narrow_path(Path(scratch).resolve())
