"""Validate PRIVATE INTERFACE forwarding using independent C/C++ and Swift clients."""
import os
import subprocess
from shutil import copytree


def verify_private_interface_leaves(case, work, converter, source, staged, manifest_only, run, dump_manifest):
    nested = case == 'nested-private-interface-source'
    shared = nested or case == 'private-interface-shared-source'
    recursive = shared or case == 'private-interface-source-graph'
    real_oss = recursive or case == 'private-interface-xxhash-leaves'
    options = ['SDK', '--headers', 'include' if real_oss else 'top/include', '--forward-private-interfaces']
    if real_oss:
        options.append('-DCMAKE_BUILD_TYPE=SwiftPM')
    if nested:
        options.append('--private-interfaces')
    if recursive:
        options.extend(['-DCMAKE_POLICY_VERSION_MINIMUM=3.5', '--omit-flag=-fvisibility=hidden'])
    preview = run(converter, source, *options, '--print-manifest', stdout=subprocess.PIPE).stdout
    if nested:
        forwarding_only = [option for option in options if option != '--private-interfaces']
        if run(converter, source, *forwarding_only, '--print-manifest', stdout=subprocess.PIPE).stdout != preview:
            raise RuntimeError('Nested forwarding depends on unrelated header-only option')
    run(converter, source, *options, '--stage-dir', staged)
    if (staged / 'Package.swift').read_text() != preview:
        raise RuntimeError('Forwarded source preview differs from the staged manifest')
    manifest = dump_manifest(staged)
    expected = {'SDK': {'First', 'Second', 'Third'}, 'First': set(), 'Second': set(), 'Third': set()}
    if real_oss:
        expected = {'SDK': {'xxhash', 'Offset'}, 'xxhash': set(), 'Offset': set()}
    if recursive:
        expected = {'SDK': {'HashFacade', 'JsonFacade'}, 'HashFacade': {'xxhash'},
                    'JsonFacade': {'JsonParser'}, 'JsonParser': {'cjson'},
                    'xxhash': set(), 'cjson': set()}
        if '.linkedLibrary("m")' not in preview:
            raise RuntimeError('Forwarded source graph lost the native math link')
    if shared:
        expected['JsonParser'].add('xxhash')
    targets = {target['name']: {edge['byName'][0] for edge in target['dependencies']}
               for target in manifest['targets']}
    if targets != expected or {product['name'] for product in manifest['products']} != {'SDK'}:
        raise RuntimeError(f'Unexpected forwarded targets: {targets}')
    for name in expected.keys() - {'SDK'}:
        if (staged / 'SwiftPMHeaders' / name / 'module.modulemap').read_text().strip() != f'module {name} {{}}':
            raise RuntimeError(f'Private target {name} unexpectedly exports its header')
    if not real_oss:
        cmake = (source / 'CMakeLists.txt').read_text()
        for label, changed in (
            ('public', cmake.replace('SDK PRIVATE Implementation', 'SDK PUBLIC Implementation')),
            ('duplicate', cmake.replace('Implementation INTERFACE First Second Third', 'Implementation INTERFACE First Second Third First')),
            ('direct', cmake.replace('SDK PRIVATE Implementation', 'SDK PRIVATE Implementation First')),
            ('definition', cmake + '\ntarget_compile_definitions(Implementation INTERFACE EXTRA=1)\n'),
            ('overlap', cmake + '\ntarget_link_libraries(Second PRIVATE Third)\n'),
        ):
            variant = work / label
            copytree(source, variant)
            (variant / 'CMakeLists.txt').write_text(changed)
            output = work / (label + '-out')
            rejected = subprocess.run([converter, variant, *options, '--stage-dir', output],
                                      capture_output=True, text=True, timeout=180)
            diagnostic = 'also linked directly' if label == 'direct' else 'PRIVATE INTERFACE'
            if rejected.returncode == 0 or output.exists() or diagnostic not in rejected.stderr:
                raise RuntimeError(f'{label} was not rejected as expected: {rejected.stderr}')
        print(f'PASS: {case} rejects public, duplicate, direct overlap, compile requirements and overlapping forwarded branches')
    if recursive:
        cmake = (source / 'CMakeLists.txt').read_text()
        for label, changed in (
            ('nested-public', cmake.replace('JsonFacade PRIVATE JsonParser', 'JsonFacade PUBLIC JsonParser')),
            ('nested-cycle', cmake + '\ntarget_link_libraries(JsonParser PRIVATE JsonFacade)\n'),
            ('nested-unknown', cmake + '\ntarget_link_libraries(JsonParser PRIVATE unknown_local_library)\n'),
            ('nested-options', cmake + '\ntarget_link_options(JsonParser INTERFACE -Wl,--as-needed)\n'),
        ):
            variant = work / label
            copytree(source, variant)
            (variant / 'CMakeLists.txt').write_text(changed)
            output = work / (label + '-out')
            rejected = subprocess.run([converter, variant, *options, '--stage-dir', output],
                                      capture_output=True, text=True, timeout=180)
            if rejected.returncode == 0 or output.exists() or 'PRIVATE INTERFACE' not in rejected.stderr:
                raise RuntimeError(f'{label} was not rejected as expected: {rejected.stderr}')
        print(f'PASS: {case} rejects PUBLIC nested links, cycles, unknown inputs and linker options')
    if shared and not nested:
        cmake = (source / 'CMakeLists.txt').read_text()
        for label, changed in (
            ('shared-explicit-first', cmake.replace('Implementation INTERFACE HashFacade JsonFacade',
                                                     'Implementation INTERFACE xxhash HashFacade JsonFacade')),
            ('shared-explicit-last', cmake.replace('Implementation INTERFACE HashFacade JsonFacade',
                                                    'Implementation INTERFACE HashFacade JsonFacade xxhash')),
            ('shared-direct', cmake.replace('SDK PRIVATE Implementation', 'SDK PRIVATE Implementation xxhash')),
            ('shared-direct-first', cmake.replace('SDK PRIVATE Implementation', 'SDK PRIVATE xxhash Implementation')),
        ):
            variant = work / label
            copytree(source, variant)
            (variant / 'CMakeLists.txt').write_text(changed)
            output = work / (label + '-out')
            rejected = subprocess.run([converter, variant, *options, '--stage-dir', output],
                                      capture_output=True, text=True, timeout=180)
            if rejected.returncode == 0 or output.exists() or not any(
                    reason in rejected.stderr for reason in ('PRIVATE INTERFACE', 'also linked directly')):
                raise RuntimeError(f'{label} was not rejected as expected: {rejected.stderr}')
        print(f'PASS: {case} rejects shared descendants explicitly forwarded or directly linked in either order')
    if nested:
        cmake = (source / 'CMakeLists.txt').read_text()
        for label, changed in (
            ('nested-wrapper-cycle', cmake + '\ntarget_link_libraries(HashWrapper INTERFACE Implementation)\n'),
            ('nested-wrapper-repeat', cmake + '\ntarget_link_libraries(JsonWrapper INTERFACE HashFacade)\n'),
            ('nested-wrapper-include', cmake + '\ntarget_include_directories(HashWrapper INTERFACE include)\n'),
            ('nested-wrapper-define', cmake + '\ntarget_compile_definitions(HashWrapper INTERFACE EXTRA=1)\n'),
        ):
            variant = work / label
            copytree(source, variant)
            (variant / 'CMakeLists.txt').write_text(changed)
            output = work / (label + '-out')
            rejected = subprocess.run([converter, variant, *options, '--stage-dir', output],
                                      capture_output=True, text=True, timeout=180)
            if rejected.returncode == 0 or output.exists() or 'PRIVATE INTERFACE' not in rejected.stderr:
                raise RuntimeError(f'{label} was not rejected as expected: {rejected.stderr}')
        print(f'PASS: {case} rejects nested wrapper cycles, duplicate roots and extra usage requirements')
    if manifest_only:
        print(f'PASS: {case} generated a readable SwiftPM manifest')
        return
    for config in ('Debug', 'Release'):
        build = work / ('native-' + config)
        compatibility = ['-DCMAKE_POLICY_VERSION_MINIMUM=3.5'] if recursive else []
        run('cmake', '-S', source, '-B', build, f'-DCMAKE_BUILD_TYPE={config}', *compatibility)
        run('cmake', '--build', build, '--target', 'Original')
        if run(build / 'Original', stdout=subprocess.PIPE).stdout.strip() != '42':
            raise RuntimeError('Original CMake client returned the wrong answer')
    (staged / 'CMakeLists.txt').unlink()
    blocker = work / 'no-cmake'
    blocker.mkdir()
    (blocker / 'cmake').write_text('#!/bin/sh\nexit 99\n')
    (blocker / 'cmake').chmod(0o755)
    env = {**os.environ, 'PATH': str(blocker) + os.pathsep + os.environ['PATH']}
    client = work / 'client'
    cpp = client / 'Sources/Native'
    swift = client / 'Sources/SwiftClient'
    cpp.mkdir(parents=True)
    swift.mkdir(parents=True)
    extension = 'c' if real_oss else 'cpp'
    (cpp / f'main.{extension}').write_bytes((source / f'consumer.{extension}').read_bytes())
    (swift / 'main.swift').write_text('import SDK\nprecondition(sdk_answer() == 42)\nprint(sdk_answer())\n')
    (client / 'Package.swift').write_text('''// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Client", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "Native", dependencies: [.product(name: "SDK", package: "staged")]),
              .executableTarget(name: "SwiftClient", dependencies: [.product(name: "SDK", package: "staged")])],
    cxxLanguageStandard: .cxx20)
''')
    for config in ('debug', 'release'):
        for executable in ('Native', 'SwiftClient'):
            if run('swift', 'run', '--package-path', client, '-c', config, executable, env=env,
                   stdout=subprocess.PIPE).stdout.strip() != '42':
                raise RuntimeError(f'{executable} returned the wrong answer')
    language = 'C' if real_oss else 'C++'
    print(f'PASS: {case} original CMake and independent SwiftPM {language}/Swift clients agree in Debug and Release')
