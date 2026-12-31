"""Acquire pinned cJSON v1.7.19 and xxHash v0.8.3 in a disposable SDK."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import tarfile
import tempfile
import urllib.request
from shutil import copytree

URL = 'https://codeload.github.com/DaveGamble/cJSON/tar.gz/refs/tags/v1.7.19'
SHA256 = '7fa616e3046edfa7a28a32d5f9eacfd23f92900fe1f8ccd988c1662f30454562'


def prepare(sdk, cjson_archive=None, xxhash_archive=None):
    command = ['python3', Path(__file__).resolve().parents[1] / '77-executable-xxhash-chain/prepare.py', sdk]
    if xxhash_archive:
        command += ['--archive', xxhash_archive]
    subprocess.run(command, check=True, timeout=120)
    if (sdk / 'cjson').exists():
        raise ValueError('cjson directory already exists')
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        archive = root / 'cjson.tar.gz'
        if cjson_archive is None:
            with urllib.request.urlopen(URL, timeout=60) as stream:
                archive.write_bytes(stream.read(5_000_001))
        else:
            archive.write_bytes(cjson_archive.read_bytes())
        if hashlib.sha256(archive.read_bytes()).hexdigest() != SHA256:
            raise ValueError('cJSON archive SHA-256 mismatch')
        with tarfile.open(archive) as stream:
            stream.extractall(root, filter='data')
        copytree(root / 'cJSON-1.7.19', sdk / 'cjson')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('sdk', type=Path)
    parser.add_argument('--cjson-archive', type=Path)
    parser.add_argument('--xxhash-archive', type=Path)
    args = parser.parse_args()
    prepare(args.sdk, args.cjson_archive, args.xxhash_archive)
