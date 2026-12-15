#pragma once

namespace cmake2spm {

// Python's standard library validates members without extracting any data to disk.
inline constexpr auto binary_zip_verifier = R"py(
from hashlib import sha256
from pathlib import Path
import os
import re
import stat
import sys
from zipfile import ZipFile

archive, bundle = map(Path, sys.argv[1:3])
expected_sum = sys.argv[3]
limit_bytes = 4 * 1024**3
entry_limit = 20000
chunk_size = 1024**2

def fail(message):
    raise SystemExit("XCFramework verification ZIP: " + message)

def verify():
    expected = {}
    directories = {bundle.name}
    total = 0
    for root, dirs, files in os.walk(bundle, followlinks=False):
        for name in dirs + files:
            local = Path(root, name)
            arcname = local.relative_to(bundle.parent).as_posix()
            if not all(part not in (".", "..") and re.fullmatch(r"[A-Za-z0-9_. -]+", part)
                       for part in arcname.split("/")):
                fail("unsupported local file name")
            info = local.lstat()
            if stat.S_ISDIR(info.st_mode):
                directories.add(arcname)
            elif stat.S_ISREG(info.st_mode):
                expected[arcname] = (local, info.st_size)
                total += info.st_size
            else:
                fail("local bundle contains a symlink or another non-regular entry")
            if len(expected) + len(directories) > entry_limit or total > limit_bytes:
                fail("local bundle exceeds the validation limits")

    with archive.open("rb") as raw:
        if os.fstat(raw.fileno()).st_size > limit_bytes:
            fail("ZIP exceeds 4 GiB")
        digest = sha256()
        for chunk in iter(lambda: raw.read(chunk_size), b""):
            digest.update(chunk)
        if digest.hexdigest() != expected_sum:
            fail("SHA256 checksum mismatch")
        raw.seek(0)
        with ZipFile(raw) as zf:
            members = zf.infolist()
            if len(members) > entry_limit:
                fail("ZIP exceeds 20000 entries")
            seen = set()
            found = set()
            for entry in members:
                name = entry.filename
                key = name[:-1] if entry.is_dir() else name
                if (entry.orig_filename != name or key in seen or entry.flag_bits & 1):
                    fail("duplicate, invalid or encrypted ZIP member")
                seen.add(key)
                kind = stat.S_IFMT(entry.external_attr >> 16)
                if entry.is_dir():
                    if kind not in (0, stat.S_IFDIR) or key not in directories or entry.file_size:
                        fail("unexpected ZIP directory")
                    continue
                if kind not in (0, stat.S_IFREG) or key not in expected:
                    fail("unexpected or non-regular ZIP file")
                local, size = expected[key]
                if size != entry.file_size:
                    fail("ZIP file differs from local XCFramework")
                with zf.open(entry) as packed, local.open("rb") as source:
                    while True:
                        chunk = packed.read(chunk_size)
                        if chunk != source.read(chunk_size):
                            fail("ZIP file differs from local XCFramework")
                        if not chunk:
                            break
                found.add(key)
            if found != expected.keys():
                fail("ZIP omits files from local XCFramework")

verify()
)py";

} // namespace cmake2spm
