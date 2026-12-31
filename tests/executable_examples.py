"""Verify the executable source-chain examples using actual CMake and SwiftPM builds."""
import os
import subprocess
from shutil import copytree


def verify_executable_chain(case, work, converter, source, staged, manifest_only, run, dump_manifest):
    all_products = case.endswith('-all')
    real_oss = case == 'executable-xxhash-chain'
    cpp = case.endswith('-cpp')
    executable = 'DeepTool' if real_oss else 'ChainTool'
    selection = [] if all_products else [executable, '--executable']
    if real_oss:
        selection.append('-DCMAKE_BUILD_TYPE=SwiftPM')
    preview = run(converter, source, *selection, '--print-manifest', stdout=subprocess.PIPE).stdout
    run(converter, source, *selection, '--stage-dir', staged)
    if (staged / 'Package.swift').read_text() != preview:
        raise RuntimeError('Executable chain preview differs from staged manifest')
    manifest = dump_manifest(staged)
    expected = {'ChainTool': ['One'], 'One': ['Two'], 'Two': ['Three'], 'Three': ['Four'], 'Four': []}
    if real_oss:
        expected = {'DeepTool': ['Lib5'], 'Lib5': ['Lib4'], 'Lib4': ['Lib3'],
                    'Lib3': ['Lib2'], 'Lib2': ['Lib1'], 'Lib1': ['xxhash'], 'xxhash': []}
    targets = {target['name']: [edge['byName'][0] for edge in target['dependencies']]
               for target in manifest['targets']}
    products = {product['name'] for product in manifest['products']}
    if targets != expected or products != (set(expected) if all_products else {executable}):
        raise RuntimeError(f'Executable graph changed: {targets}, products {products}')
    if cpp and 'cxxLanguageStandard: .cxx17' not in preview:
        raise RuntimeError('Executable graph lost its C++17 language standard')
    # A branching link graph or a cycle must not fall through to a linear conversion.
    if not real_oss:
        sibling = 'sibling.cpp' if cpp else 'sibling.c'
        original = (source / 'CMakeLists.txt').read_text()
        for label, suffix, diagnostic in (
            ('branch', f'\nadd_library(Sibling STATIC {sibling})\ntarget_link_libraries(Two PRIVATE Sibling)\n', 'non-branching chain'),
            ('cycle', '\ntarget_link_libraries(Four PRIVATE One)\n', 'Cycle in linked CMake targets'),
        ):
            variant = work / label
            copytree(source, variant)
            (variant / 'CMakeLists.txt').write_text(original + suffix)
            (variant / sibling).write_text('int sibling(void) { return 0; }\n')
            output = work / (label + '-out')
            rejected = subprocess.run([converter, variant, *selection, '--stage-dir', output],
                                      text=True, capture_output=True, timeout=180)
            if rejected.returncode == 0 or diagnostic not in rejected.stderr or output.exists():
                raise RuntimeError(f'{label} was not rejected: {rejected.stderr}')
        print(f'PASS: {case} rejects branching links and cycles')
    if manifest_only:
        print(f'PASS: {case} generated a readable SwiftPM manifest')
        return
    for config in ('Debug', 'Release'):
        build = work / ('native-' + config)
        run('cmake', '-S', source, '-B', build, f'-DCMAKE_BUILD_TYPE={config}')
        run('cmake', '--build', build, '--target', executable)
        binary = build / 'tool' / executable if real_oss else build / executable
        if run(binary, stdout=subprocess.PIPE).stdout.strip() != '42':
            raise RuntimeError('CMake chain returned a different answer')
    for cmakelists in staged.rglob('CMakeLists.txt'):
        cmakelists.unlink()
    blocker = work / 'no-cmake'
    blocker.mkdir()
    (blocker / 'cmake').write_text('#!/bin/sh\nexit 99\n')
    (blocker / 'cmake').chmod(0o755)
    env = {**os.environ, 'PATH': str(blocker) + os.pathsep + os.environ['PATH']}
    for config in ('debug', 'release'):
        if run('swift', 'run', '--package-path', staged, '-c', config, executable, env=env,
               stdout=subprocess.PIPE).stdout.strip() != '42':
            raise RuntimeError('SwiftPM chain returned a different answer')
    print(f'PASS: {case} built and ran the full static-library chain in Debug and Release without CMake')
