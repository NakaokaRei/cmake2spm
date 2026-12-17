"""Check Apple XCFramework destination selection using real static archives."""
import argparse
import json
import platform
import plistlib
import shutil
import shlex
import subprocess
import tempfile
from pathlib import Path

KEYS = ("CMAKE_SYSTEM_NAME", "CMAKE_HOST_SYSTEM_NAME", "CMAKE_OSX_SYSROOT",
        "CMAKE_OSX_ARCHITECTURES", "CMAKE_OSX_DEPLOYMENT_TARGET",
        "CMAKE_C_COMPILER_TARGET", "CMAKE_CXX_COMPILER_TARGET")
ROOT = Path(__file__).resolve().parents[1]
SELECTOR = ROOT / 'build/tests/cmake2spm_apple_slice_probe'


def run(*args):
    result = subprocess.run(args, capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(f'{args[0]} failed: {result.stderr}')
    return result.stdout


def setup(work):
    src = work / 'fixture'
    src.mkdir()
    (src / 'CMakeLists.txt').write_text("""cmake_minimum_required(VERSION 4.5)
project(XCFrameworkDestination LANGUAGES C CXX)
add_library(proof STATIC proof.c proof.cpp)
foreach(key IN ITEMS """ + " ".join(KEYS) + """)
  file(APPEND "${CMAKE_CURRENT_BINARY_DIR}/observed.tsv" "${key}\\t${${key}}\\n")
endforeach()
""")
    (src / 'proof.c').write_text('int cvalue(void) { return 19; }\n')
    (src / 'proof.cpp').write_text('extern "C" int cvalue(void);\nint cppvalue() { return cvalue() + 23; }\n')
    return src


def compiler_tokens(item):
    return item.get('arguments') or shlex.split(item['command'])


def option(tokens, flag):
    result = []
    for i, arg in enumerate(tokens):
        if arg == flag:
            if i + 1 >= len(tokens):
                raise RuntimeError('missing value for ' + flag)
            result.append(tokens[i + 1])
        elif arg.startswith(flag + '='):
            result.append(arg[len(flag)+1:])
    return result



def codemodel_destination(build):
    """Read the metadata the converter sees, not the generated compiler command."""
    reply = build / '.cmake/api/v1/reply'
    index = json.loads(next(reply.glob('index-*.json')).read_text())
    model = json.loads((reply / index['reply']['codemodel-v2']['jsonFile']).read_text())
    configuration, = model['configurations']
    proof, = [target for target in configuration['targets'] if target['name'] == 'proof']
    target = json.loads((reply / proof['jsonFile']).read_text())
    observed = {}
    for group in target['compileGroups']:
        flags = [word for fragment in group.get('compileCommandFragments', [])
                 for word in shlex.split(fragment['fragment'])]
        record = {key: option(flags, key) for key in ('-arch', '-isysroot', '-target')}
        record['deployment'] = [word for word in flags
                                if word.startswith(('-miphoneos-version-min=',
                                                    '-mios-simulator-version-min=',
                                                    '-mios-version-min=',
                                                    '-mmacosx-version-min='))]
        record['sysroot'] = group.get('sysroot', {}).get('path')
        language = group['language']
        assert language not in observed, (language, record)
        observed[language] = record
    assert set(observed) == {'C', 'CXX'}, observed
    return observed

def probe(src, work, name, sdk=None):
    build = work / name
    build.mkdir()
    query = build / '.cmake/api/v1/query'
    query.mkdir(parents=True)
    for name in ('codemodel-v2', 'toolchains-v1'):
        (query / name).touch()
    opts = []
    if sdk:
        opts = ['-DCMAKE_OSX_ARCHITECTURES=arm64',
                '-DCMAKE_OSX_SYSROOT=' + sdk,
                '-DCMAKE_OSX_DEPLOYMENT_TARGET=' + ('13.0' if sdk == 'macosx' else '16.0')]
        if sdk != 'macosx':
            opts += ['-DCMAKE_SYSTEM_NAME=iOS']
    run('cmake', '-S', src, '-B', build, '-G', 'Ninja', '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON', *opts)
    run('cmake', '--build', build)
    observed = dict(line.split('\t', 1) for line in (build / 'observed.tsv').read_text().splitlines())
    commands = json.loads((build / 'compile_commands.json').read_text())
    assert {Path(entry['file']).suffix for entry in commands} == {'.c', '.cpp'}
    codemodel = codemodel_destination(build)
    if not sdk:
        assert all(not group['-arch'] and not group['-isysroot'] and
                   not group['-target'] and not group['deployment'] and not group['sysroot']
                   for group in codemodel.values()), codemodel
        assert observed['CMAKE_SYSTEM_NAME'] == 'Linux', observed
        archive = (build / 'libproof.a').read_bytes()
        if archive.startswith(b'!<arch>\n'):
            assert b'\x7fELF' in archive
        print('PASS: actual evaluated Linux configure, C/C++ commands, and native archive (not an Apple destination)')
        return
    expected_root = Path(run('xcrun', '--sdk', sdk, '--show-sdk-path').strip()).resolve(strict=True)
    expected_system = 'Darwin' if sdk == 'macosx' else 'iOS'
    assert observed['CMAKE_SYSTEM_NAME'] == expected_system and observed['CMAKE_HOST_SYSTEM_NAME'] == 'Darwin', observed
    assert observed['CMAKE_OSX_ARCHITECTURES'] == 'arm64', observed
    for cmd in commands:
        tokens = compiler_tokens(cmd)
        roots = option(tokens, '-isysroot')
        assert len(roots) == 1 and Path(roots[0]).resolve(strict=True) == expected_root, roots
        assert option(tokens, '-arch') == ['arm64'], tokens
    for language, record in codemodel.items():
        for root in [*record['-isysroot'], *([record['sysroot']] if record['sysroot'] else [])]:
            assert Path(root).resolve(strict=True) == expected_root, (language, record)
        assert record['-arch'] in ([], ['arm64']), (language, record)
        # Record how each SDK renders the flags without baking a runner SDK path into test output.
        print(f"CODEMODEL {sdk} {language} arch={record['-arch']} "
              f"isysroot={bool(record['-isysroot'])} sysroot={bool(record['sysroot'])} "
              f"target={record['-target']} deployment={record['deployment']}")
    print(f'PASS: {sdk} evaluated SDK and architecture match the C and C++ compile commands')
    return build / 'libproof.a'


def synthetic_archives(work):
    result = {}
    source = work / 'example.c'
    source.write_text('int example(void) { return 42; }\n')
    for sdk, target in [('macosx', 'arm64-apple-macos13'),
                        ('iphoneos', 'arm64-apple-ios16'),
                        ('iphonesimulator', 'arm64-apple-ios16-simulator')]:
        obj = work / (sdk + '.o')
        archive = work / (sdk + '.a')
        run('clang', '-target', target, '-c', source, '-o', obj)
        run('llvm-ar', 'rcs', archive, obj)
        result[sdk] = archive
    return result


def verify_selection(work, archives, native):
    bundle = work / 'Example.xcframework'
    headers = work / 'Headers'
    headers.mkdir()
    (headers / 'Example.h').write_text('int example(void);\n')
    info = dict(CFBundlePackageType='XFWK', XCFrameworkFormatVersion='1.0', AvailableLibraries=[])
    variants = [('macosx', 'macos-arm64', 'macos', 'macos', None),
                ('iphoneos', 'ios-arm64', 'ios', 'ios', None),
                ('iphonesimulator', 'ios-arm64-simulator', 'ios-simulator', 'ios', 'simulator')]
    if native:
        cmd = ['xcodebuild', '-create-xcframework']
        for archive in archives.values():
            cmd.extend(['-library', archive, '-headers', headers])
        run(*cmd, '-output', bundle)
    else:
        for sdk, ident, mode, platform_name, variant in variants:
            folder = bundle / ident
            folder.mkdir(parents=True)
            shutil.copyfile(archives[sdk], folder / 'libproof.a')
            shutil.copytree(headers, folder / 'Headers')
            row = dict(LibraryIdentifier=ident, LibraryPath='libproof.a', HeadersPath='Headers',
                       SupportedPlatform=platform_name, SupportedArchitectures=['arm64'])
            if variant:
                row['SupportedPlatformVariant'] = variant
            info['AvailableLibraries'].append(row)
        (bundle / 'Info.plist').write_bytes(plistlib.dumps(info))
    slots = {}
    for sdk, ident, mode, platform_name, variant in variants:
        archive, include = map(Path, run(SELECTOR, mode, bundle).splitlines())
        assert archive.parent == bundle / ident and include == bundle / ident / 'Headers', (mode, archive, include)
        assert archive.read_bytes() == archives[sdk].read_bytes()
        slots[mode] = archive
    for mode, other in [('ios', 'ios-simulator'), ('ios-simulator', 'ios')]:
        run(SELECTOR, mode, slots[mode], '16.0')
        too_new = subprocess.run([SELECTOR, mode, slots[mode], '15.9'],
                                 text=True, capture_output=True)
        assert too_new.returncode and 'deployment target exceeds' in too_new.stderr, too_new.stderr
        original = slots[mode].read_bytes()
        slots[mode].write_bytes(slots[other].read_bytes())
        result = subprocess.run([SELECTOR, mode, bundle], text=True, capture_output=True)
        assert result.returncode and 'platform does not match' in result.stderr, result.stderr
        slots[mode].write_bytes(original)
        run(SELECTOR, mode, bundle)
    # Normal metadata can still point at the wrong archive. Refuse ambiguity,
    # malformed input and symlink indirection rather than guessing.
    def reject(selector_mode, diagnostic):
        result = subprocess.run([SELECTOR, selector_mode, bundle], text=True, capture_output=True)
        assert result.returncode and diagnostic in result.stderr, result.stderr

    info_path = bundle / 'Info.plist'
    old_info = info_path.read_bytes()
    parsed = plistlib.loads(old_info)
    device = next(x for x in parsed['AvailableLibraries'] if x['LibraryIdentifier'] == 'ios-arm64')
    parsed['AvailableLibraries'].append(dict(device))
    info_path.write_bytes(plistlib.dumps(parsed))
    reject('ios', 'Ambiguous iOS XCFramework slice')
    info_path.write_bytes(old_info)
    original = slots['ios'].read_bytes()
    slots['ios'].write_bytes(b'!<arch>\nnot a member')
    reject('ios', 'truncated archive member header')
    slots['ios'].unlink()
    slots['ios'].symlink_to(archives['iphoneos'])
    reject('ios', 'canonical static archive')
    slots['ios'].unlink()
    slots['ios'].write_bytes(original)
    run(SELECTOR, 'ios', bundle)

    label = 'native Xcode SDK archives' if native else 'cross-compiled fixtures'
    print(f'PASS: selected three XCFramework slices and rejected device/simulator archive swaps ({label})')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--native-linux-control', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='cmake2spm-cmake-destination-') as work:
        work = Path(work).resolve()
        src = setup(work)
        if args.native_linux_control:
            if platform.system() != 'Linux':
                raise SystemExit('Linux control requires a Linux host')
            probe(src, work, 'linux')
            verify_selection(work, synthetic_archives(work), False)
        else:
            if platform.system() != 'Darwin' or platform.machine() != 'arm64':
                raise SystemExit('Native SDK proof requires Apple Silicon and Xcode; no Apple SDK test ran')
            archives = {sdk: probe(src, work, sdk, sdk) for sdk in ('macosx', 'iphoneos', 'iphonesimulator')}
            verify_selection(work, archives, True)


if __name__ == '__main__':
    main()
