"""Acquire and verify xxHash v0.8.3 in a disposable copy of the SDK fixture."""
import argparse
import hashlib
from shutil import copytree
from pathlib import Path
import tarfile
import tempfile
import urllib.request

URL = 'https://codeload.github.com/Cyan4973/xxHash/tar.gz/refs/tags/v0.8.3'
SHA256 = 'aae608dfe8213dfd05d909a57718ef82f30722c392344583d3f39050c7f29a80'


def prepare(sdk, archive=None):
    if (sdk / 'xxhash').exists():
        raise ValueError('xxhash directory already exists')
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        downloaded = work / 'xxhash.tar.gz'
        if archive is None:
            with urllib.request.urlopen(URL, timeout=60) as source:
                downloaded.write_bytes(source.read(5_000_001))
        else:
            downloaded.write_bytes(archive.read_bytes())
        if hashlib.sha256(downloaded.read_bytes()).hexdigest() != SHA256:
            raise ValueError('xxHash archive SHA-256 mismatch')
        with tarfile.open(downloaded) as source:
            source.extractall(work, filter='data')
        copytree(work / 'xxHash-0.8.3', sdk / 'xxhash')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('sdk', type=Path)
    parser.add_argument('--archive', type=Path, help='Use an existing archive; the same SHA-256 is required')
    args = parser.parse_args()
    prepare(args.sdk, args.archive)
