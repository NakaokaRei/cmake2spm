"""Test the explicit packing CLI; run the generated library through real toolchains on macOS."""
import argparse
import os
from pathlib import Path
import platform
import plistlib
import runpy
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT / 'build/cmake2spm'
ARCHIVES = runpy.run_path(str(ROOT / 'tests/verify-apple-slices.py'))


def run(*args, env=None, cwd=None):
    r = subprocess.run(args, text=True, capture_output=True, env=env, cwd=cwd)
    if r.returncode:
        raise RuntimeError(f'{args}:\n{r.stdout}\n{r.stderr}')
    return r.stdout


def verify(work, native):
    if native:
        source = ARCHIVES['setup'](work)
        archives = {sdk: ARCHIVES['probe'](source, work, sdk, sdk)
                    for sdk in ('macosx', 'iphoneos', 'iphonesimulator')}
        fn = 'cvalue'
        expected = 19
    else:
        archives = ARCHIVES['synthetic_archives'](work)
        fn = 'example'
        expected = 42
    headers = work / 'value-headers'
    headers.mkdir()
    h = headers / 'Value.h'
    h.write_text(f'int {fn}(void);\n')
    module = headers / 'module.modulemap'
    module.write_text('module Value { header "Value.h" export * }\n')
    base = [BIN, 'xcframework']
    output = work / 'Value.xcframework'
    rows = {}
    args = []
    for sdk, mode in [('macosx', 'macos'), ('iphoneos', 'ios'), ('iphonesimulator', 'ios-simulator')]:
        slot = work / mode
        slot.mkdir(exist_ok=True)
        archive = slot / 'libValue.a'
        shutil.copyfile(archives[sdk], archive)
        rows[mode] = archive
        args.extend([mode, archive.relative_to(work), headers.relative_to(work)])

    def reject(diagnostic, *arguments):
        r = subprocess.run([*base, *arguments], text=True, capture_output=True, cwd=work)
        assert r.returncode and diagnostic in r.stderr, r.stderr

    prev = {path: path.read_bytes() for path in [*rows.values(), h, module]}
    assert run(*base, '--check', './Value.xcframework', *args, cwd=work).strip() == 'Validated 3 input slices'
    auto_args = [arg if i % 3 else 'auto' for i, arg in enumerate(args)]
    assert run(*base, '--check', output, *auto_args, cwd=work).strip() == 'Validated 3 input slices'
    for mode, archive in rows.items():
        reject('Duplicate platform slice', '--check', output, 'auto', archive, headers, mode, archive, headers)
    # Build a deliberately mislabeled archive from two real arm64 Mach-O objects.
    # The verifier must inspect beyond the first member.
    mixed = work / 'mixed.a'
    data = bytearray(b'!<arch>\n')
    src = work / 'mixed.c'
    src.write_text('int mixed(void) { return 1; }\n')
    for stem, target in [('device', 'arm64-apple-ios16'), ('sim', 'arm64-apple-ios16-simulator')]:
        obj = work / (stem + '.o')
        run('clang', '-target', target, '-c', src, '-o', obj)
        body = obj.read_bytes()
        name = obj.name + '/'
        data += f"{name:<16}{0:<12}{0:<6}{0:<6}{644:<8}{len(body):<10}`\n".encode()
        data += body + (b'\n' if len(body) % 2 else b'')
    mixed.write_bytes(data)
    reject('mixed Mach-O platforms', '--check', output, 'auto', mixed, headers)
    unsupported = work / 'unsupported.a'
    obj = work / 'watch.o'
    run('clang', '-target', 'arm64-apple-watchos9', '-c', src, '-o', obj)
    body = obj.read_bytes()
    unsupported.write_bytes(b'!<arch>\n' + f"{'watch.o/':<16}{0:<12}{0:<6}{0:<6}{644:<8}{len(body):<10}`\n".encode()
                            + body + (b'\n' if len(body) % 2 else b''))
    reject('unsupported Mach-O platform', '--check', output, 'auto', unsupported, headers)
    print('PASS: inferred macOS, iOS device and Simulator from all Mach-O archive members')
    assert not output.exists()
    reject('platform does not match', '--check', output, 'ios', rows['ios-simulator'], headers)
    reject('Duplicate platform slice', '--check', output, *args[:3], *args[:3])
    reject('Output must not be inside', '--check', headers / 'Nested.xcframework', *args[:3])
    output.mkdir()
    keep = output / 'keep'
    keep.write_text('keep')
    reject('Will not overwrite', '--create', output, *args)
    assert keep.read_text() == 'keep'
    keep.unlink()
    output.rmdir()
    link = headers / 'Link.h'
    link.symlink_to(h)
    reject('must not contain symlinks', '--check', output, *args)
    link.unlink()
    if not native:
        reject('requires macOS with Xcode', '--create', output, *args)
        assert not output.exists()
    else:
        run(*base, '--create', output, *auto_args, cwd=work)
        plist = plistlib.loads((output / 'Info.plist').read_bytes())
        assert len(plist['AvailableLibraries']) == 3
        for sdk, ident, target, mode in [
            ('iphoneos', 'ios-arm64', 'arm64-apple-ios16.0', 'ios'),
            ('iphonesimulator', 'ios-arm64-simulator', 'arm64-apple-ios16.0-simulator', 'ios-simulator')
        ]:
            archive = output / ident / 'libValue.a'
            assert archive.read_bytes() == rows[mode].read_bytes()
            client = work / 'client.c'
            client.write_text(f'#include "Value.h"\nint main(void) {{ return {fn}() == {expected} ? 0 : 1; }}\n')
            run('xcrun', '--sdk', sdk, 'clang', '-target', target, '-I', output / ident / 'Headers',
                client, archive, '-o', work / (mode + '-client'))
        (work / 'Package.swift').write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Client", platforms: [.macOS(.v13)],
    targets: [.binaryTarget(name: "Value", path: "Value.xcframework"),
              .executableTarget(name: "Client", dependencies: ["Value"])])
""")
        src = work / 'Sources/Client'
        src.mkdir(parents=True)
        (src / 'main.swift').write_text(f'import Value\nprecondition({fn}() == {expected})\nprint("ok")\n')
        blocker = work / 'blocker'
        blocker.mkdir()
        cmake = blocker / 'cmake'
        cmake.write_text('#!/bin/sh\nexit 121\n')
        cmake.chmod(0o755)
        env = {**os.environ, 'PATH': str(blocker) + os.pathsep + os.environ['PATH']}
        for mode in ('debug', 'release'):
            assert run('swift', 'run', '-c', mode, 'Client', env=env, cwd=work).strip() == 'ok'
        print('PASS: packed XCFramework runs with SwiftPM on macOS and links on iOS device and Simulator')
    assert not list(work.glob('.cmake2spm-xcframework.*'))
    assert all(path.read_bytes() == data for path, data in prev.items())
    print('PASS: packing CLI validates platforms and preserves original inputs and existing destinations')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--native-linux-control', action='store_true')
    opts = parser.parse_args()
    if opts.native_linux_control:
        assert platform.system() == 'Linux'
    else:
        assert platform.system() == 'Darwin' and platform.machine() == 'arm64'
    with tempfile.TemporaryDirectory(prefix='cmake2spm-packing-') as d:
        verify(Path(d).resolve(), not opts.native_linux_control)
