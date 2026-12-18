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


with tempfile.TemporaryDirectory(prefix='cmake2spm-compile-diagnostics-') as scratch:
    verify(Path(scratch).resolve())
    verify_omission(Path(scratch).resolve())
