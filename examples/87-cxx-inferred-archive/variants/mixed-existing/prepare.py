"""Prepare pinned pugixml archives and a pinned xxHash XCFramework."""
import hashlib
import io
from pathlib import Path
import runpy
import subprocess
import sys
import tarfile
import tempfile
import urllib.request

BASE = Path(__file__).resolve().parents[2]
PUGI = runpy.run_path(str(BASE / "prepare.py"))
URL = "https://codeload.github.com/Cyan4973/xxHash/tar.gz/refs/tags/v0.8.3"
SHA256 = "aae608dfe8213dfd05d909a57718ef82f30722c392344583d3f39050c7f29a80"
MAP = 'module XXHash {\n  header "xxhash.h"\n  export *\n}\n'


def prepare(project):
    PUGI["prepare"](project)
    with urllib.request.urlopen(URL, timeout=60) as response:
        data = response.read(2 * 1024 * 1024 + 1)
    assert hashlib.sha256(data).hexdigest() == SHA256
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as archive:
            for name, path in (("xxhash.c", work / "xxhash.c"), ("xxhash.h", work / "xxhash.h"),
                               ("LICENSE", project / "LICENSE.xxhash")):
                member = archive.getmember("xxHash-0.8.3/" + name)
                assert member.isfile()
                path.write_bytes(archive.extractfile(member).read())
        command = ["xcodebuild", "-create-xcframework"]
        for sdk, triple in PUGI["TRIPLES"].items():
            slot = work / sdk
            headers = slot / "Headers"
            headers.mkdir(parents=True)
            (headers / "xxhash.h").write_bytes((work / "xxhash.h").read_bytes())
            (headers / "module.modulemap").write_text(MAP)
            obj = slot / "xxhash.o"
            library = slot / "libxxhash.a"
            subprocess.run(["xcrun", "--sdk", sdk, "clang", "-target", triple, "-c",
                            work / "xxhash.c", "-o", obj], check=True)
            subprocess.run(["xcrun", "--sdk", sdk, "ar", "rcs", library, obj], check=True)
            command += ["-library", library, "-headers", headers]
        subprocess.run(command + ["-output", project / "Vendor/XXHash.xcframework"], check=True)


if __name__ == "__main__":
    prepare(Path(sys.argv[1]).resolve(strict=True))
