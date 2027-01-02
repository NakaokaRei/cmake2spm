"""Preserve compile-input validation while identifying the failing configuration."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
CONVERTER = Path(os.environ.get('CMAKE2SPM_BIN', ROOT / 'build/cmake2spm'))


def convert(source, *settings):
    return subprocess.run([CONVERTER, source, 'Reader', '--headers', 'include',
                           '--print-manifest', *settings], text=True, capture_output=True)


def verify(work):
    source = work / 'Source'
    headers = source / 'include'
    headers.mkdir(parents=True)
    (headers / 'Reader.h').write_text('int read_value(void);\n')
    (source / 'reader.c').write_text('int read_value(void) { return API_LEVEL; }\n')
    (source / 'not-a-dir').write_text('fixture\n')
    (source / 'CMakeLists.txt').write_text(r'''cmake_minimum_required(VERSION 4.2)
project(CompileDiagnostics LANGUAGES C)
add_library(Reader STATIC reader.c)
target_include_directories(Reader PUBLIC include)
target_compile_definitions(Reader PRIVATE API_LEVEL=42)
if(DEFINED EXTRA_INCLUDE)
  target_include_directories(Reader PRIVATE "${EXTRA_INCLUDE}")
endif()
if(EXTRA_FLAGS)
  target_compile_options(Reader PRIVATE ${EXTRA_FLAGS})
endif()
if(BAD_VALUE)
  target_compile_definitions(Reader PRIVATE "DATA_PATH=\"${CMAKE_CURRENT_SOURCE_DIR}/redacted-fixture-data/\"")
endif()
''')
    outside = work / 'External'
    outside.mkdir()
    positive = convert(source)
    assert positive.returncode == 0 and '.define("API_LEVEL", to: "42")' in positive.stdout, positive.stderr
    for option, expected in [
        ('-DEXTRA_INCLUDE=private', 'Include directory does not exist for Reader: private'),
        ('-DEXTRA_INCLUDE=not-a-dir', 'Include path is not a directory for Reader: not-a-dir'),
        (f'-DEXTRA_INCLUDE={outside}', 'External or system include directories are not supported.'),
        ('-DBAD_VALUE=ON', 'Unsupported value for compile definition DATA_PATH in target Reader.'),
    ]:
        result = convert(source, option)
        assert result.returncode != 0 and expected in result.stderr, result.stdout + result.stderr
        assert 'redacted-fixture-data' not in result.stderr, result.stderr
        assert not (source / 'Package.swift').exists()
    print('PASS: precise compile diagnostics preserve rejection of unsupported headers and macro values')


def verify_omission(work):
    source = work / 'Source'
    flags = '-DEXTRA_FLAGS=-O3;-Wall;-Wextra;-Werror;-g'
    rejected = convert(source, flags)
    assert rejected.returncode and 'Unmapped compiler flags' in rejected.stderr, rejected.stderr
    accepted = convert(source, flags, '--omit-standard-flags')
    assert not accepted.returncode, accepted.stderr
    for flag in ('-O3', '-Wall', '-Wextra', '-Werror', '-g'):
        assert flag in accepted.stderr and flag not in accepted.stdout, flag
    assert '.define("API_LEVEL", to: "42")' in accepted.stdout, accepted.stdout
    assert 'unsafeFlags' not in accepted.stdout, accepted.stdout
    for flag in ('-Ofast', '-ffast-math', '-ffp-contract=fast', '-fvisibility=hidden',
                 '-fPIC', '-Wl,-rpath,placeholder', '-Wp,-DEXTRA=1', '-Wa,-fatal-warnings'):
        result = convert(source, f'-DEXTRA_FLAGS=-Wall;{flag}', '--omit-standard-flags')
        assert result.returncode and f'Unmapped compiler flags: {flag}' in result.stderr, result.stderr
    print('PASS: opt-in standard compiler flag omission keeps unsupported semantic flags strict')


def verify_definition_edits(work):
    source = work / 'Source'
    (source / 'dep.c').write_text('int dependency_value(void) { return API_LEVEL + DEP_ONLY; }\n')
    cmakelists = source / 'CMakeLists.txt'
    with cmakelists.open('a') as output:
        output.write("""
add_library(Dep STATIC dep.c)
target_compile_definitions(Dep PRIVATE API_LEVEL=10 DEP_ONLY=1)
target_link_libraries(Reader PRIVATE Dep)
""")
    (source / 'reader.c').write_text(r"""
int dependency_value(void);
#ifndef DATA_PATH
#define DATA_PATH "default"
#endif
const char *read_path(void) { return DATA_PATH; }
int read_value(void) { return API_LEVEL + dependency_value(); }
""")
    (source / 'include' / 'Reader.h').write_text(
        'const char *read_path(void);\nint read_value(void);\n')
    bad_value = '-DBAD_VALUE=ON'
    omit = convert(source, bad_value, '--omit-define', 'DATA_PATH')
    assert not omit.returncode and 'DATA_PATH' not in omit.stdout, omit.stderr + omit.stdout
    for settings, expected in [
        (('--omit-define', 'MISSING'), 'Compile definition not found on CMake target Reader: MISSING'),
        (('--omit-define', 'DEP_ONLY'), 'Compile definition not found on CMake target Reader: DEP_ONLY'),
        (('--define', 'MISSING=1'), 'Compile definition not found on CMake target Reader: MISSING'),
        (('--define', 'DATA_PATH=1', '--omit-define', 'DATA_PATH'), 'Multiple compile definition edits'),
        (('--define', 'DATA_PATH='), 'Expected --define NAME=VALUE'),
        (('--omit-define', 'DATA_PATH=1'), 'Expected --omit-define NAME'),
        (('--define', 'DATA_PATH="/var/data"'), 'Unsupported value for compile definition DATA_PATH'),
        (('--define', 'DATA_PATH=/var/data'), 'Unsupported value for compile definition DATA_PATH'),
    ]:
        cmake_options = (bad_value,) if "Unsupported value" in expected else ()
        rejected = convert(source, *cmake_options, *settings)
        assert rejected.returncode and expected in rejected.stderr, rejected.stderr + rejected.stdout
        assert 'redacted-fixture-data' not in rejected.stderr
    assert not (source / 'Package.swift').exists()

    staged = work / 'Package'
    subprocess.run([CONVERTER, source, 'Reader', '--headers', 'include', '--stage-dir', staged,
                    bad_value, '--define', 'DATA_PATH="data/presets"', '--define=API_LEVEL=17'], check=True)
    manifest = (staged / 'Package.swift').read_text()
    assert '.define("DATA_PATH"' in manifest and 'redacted-fixture-data' not in manifest, manifest
    consumer = work / 'Consumer'
    (consumer / 'Sources' / 'Probe').mkdir(parents=True)
    (consumer / 'Package.swift').write_text("""
 // swift-tools-version: 5.9
 import PackageDescription
 let package = Package(name: "Probe", dependencies: [.package(path: "../Package")],
    targets: [.executableTarget(name: "Probe", dependencies: [.product(name: "Reader", package: "Package")])])
""".lstrip())
    (consumer / 'Sources' / 'Probe' / 'main.swift').write_text("""
import Reader
precondition(String(cString: read_path()) == "data/presets")
precondition(read_value() == 28)
""")
    for configuration in ('debug', 'release'):
        subprocess.run(['swift', 'run', '--package-path', consumer, '-c', configuration, 'Probe'], check=True)
    print('PASS: named compile definition edits reach independent SwiftPM consumers in Debug and Release')


def verify_library_source_names(work):
    def fixture(label, filename, kind='STATIC', internal=False):
        source = work / label
        (source / 'include').mkdir(parents=True)
        (source / 'include' / 'Library.h').write_text('int value(void);\n')
        path = source / filename
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text('int value(void) { return 42; }\n')
        language = 'C' if path.suffix == '.c' else 'CXX'
        cmake = f'cmake_minimum_required(VERSION 4.2)\nproject(SourceNames LANGUAGES {language})\n'
        if internal:
            (source / 'outer.c').write_text('int value(void); int outer(void) { return value(); }\n')
            cmake += f'add_library(Inner STATIC {filename})\nadd_library(Library STATIC outer.c)\n'
            cmake += 'target_link_libraries(Library PRIVATE Inner)\n'
        else:
            cmake += f'add_library(Library {kind} {filename})\n'
        cmake += 'target_include_directories(Library PUBLIC include)\n'
        # The representative failing static and shared cases are still valid
        # CMake programs, including their independent native consumer.
        if language == 'C' and not internal:
            (source / 'probe.c').write_text('int value(void); int main(void) { return value() != 42; }\n')
            cmake += 'add_executable(NativeProbe probe.c)\ntarget_link_libraries(NativeProbe PRIVATE Library)\n'
        (source / 'CMakeLists.txt').write_text(cmake)
        return source

    def native(source):
        build = work / (source.name + '-native')
        subprocess.run(['cmake', '-S', source, '-B', build], check=True)
        subprocess.run(['cmake', '--build', build, '--target', 'NativeProbe'], check=True)
        subprocess.run([build / 'NativeProbe'], check=True)

    for index, (filename, kind, internal) in enumerate([
            ('main.c', 'STATIC', False), ('src/Main.c', 'STATIC', False),
            ('Main.cpp', 'STATIC', False), ('MAIN.cc', 'STATIC', False),
            ('nested/main.cxx', 'STATIC', False), ('main.c', 'SHARED', False),
            ('main.c', 'STATIC', True)]):
        source = fixture(f'main-source-{index}', filename, kind, internal)
        if index in (0, 5):
            native(source)
        stage = work / f'rejected-stage-{index}'
        args = [CONVERTER, source, 'Library', '--headers', 'include']
        if kind == 'SHARED':
            args += ['--omit-flag=-fPIC']
        expected = f'SwiftPM treats {filename} as an executable source in CMake library target '
        expected += 'Inner' if internal else 'Library'
        for mode in (['--stage-dir', stage], ['--print-manifest']):
            result = subprocess.run([*args, *mode], text=True, capture_output=True)
            assert result.returncode and expected in result.stderr, result.stdout + result.stderr
            assert 'let package = Package(' not in result.stdout, result.stdout
        assert not stage.exists() and not (source / 'Package.swift').exists()

    source = fixture('ordinary-library', 'library_main.c')
    # Neither an uncompiled main source nor a header changes the intended
    # SwiftPM target type when the evaluated sources are listed explicitly.
    (source / 'unrelated').mkdir()
    (source / 'unrelated' / 'main.c').write_text('int main(void) { return 0; }\n')
    (source / 'include' / 'main.h').write_text('/* ordinary public header */\n')
    native(source)
    stage = work / 'Ordinary'
    subprocess.run([CONVERTER, source, 'Library', '--headers', 'include', '--stage-dir', stage], check=True)
    consumer = work / 'SourceNameConsumer'
    (consumer / 'Sources' / 'Probe').mkdir(parents=True)
    (consumer / 'Package.swift').write_text('''// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Consumer", dependencies: [.package(path: "../Ordinary")],
    targets: [.executableTarget(name: "Probe", dependencies: [.product(name: "Library", package: "Ordinary")])])
''')
    (consumer / 'Sources' / 'Probe' / 'main.swift').write_text('import Library\nprecondition(value() == 42)\n')
    tool = work / 'tool'
    tool.mkdir()
    (tool / 'CMakeLists.txt').write_text('cmake_minimum_required(VERSION 4.2)\nproject(Tool LANGUAGES C)\nadd_executable(Tool main.c)\n')
    (tool / 'main.c').write_text('int main(void) { return 0; }\n')
    tool_package = work / 'ToolPackage'
    subprocess.run([CONVERTER, tool, 'Tool', '--executable', '--stage-dir', tool_package], check=True)
    blocked = work / 'no-cmake'
    blocked.mkdir()
    (blocked / 'cmake').write_text('#!/bin/sh\nexit 97\n')
    (blocked / 'cmake').chmod(0o755)
    env = {**os.environ, 'PATH': str(blocked) + os.pathsep + os.environ['PATH']}
    for path in (stage, tool_package):
        (path / 'CMakeLists.txt').unlink()
    for configuration in ('debug', 'release'):
        subprocess.run(['swift', 'run', '--package-path', consumer, '-c', configuration, 'Probe'], env=env, check=True)
        subprocess.run(['swift', 'run', '--package-path', tool_package, '-c', configuration, 'Tool'], env=env, check=True)
    print('PASS: library main filenames are rejected without changing executable or ordinary library sources', flush=True)


with tempfile.TemporaryDirectory(prefix='cmake2spm-compile-diagnostics-') as scratch:
    verify(Path(scratch).resolve())
    verify_omission(Path(scratch).resolve())
    verify_definition_edits(Path(scratch).resolve())
    verify_library_source_names(Path(scratch).resolve())
