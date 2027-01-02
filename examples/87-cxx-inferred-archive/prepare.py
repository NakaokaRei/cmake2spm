"""Prepare genuine pinned pugixml static archives; do not create an XCFramework."""
import argparse
import hashlib
import io
from pathlib import Path
import platform
import subprocess
import tarfile
import tempfile
import urllib.request

URL = "https://codeload.github.com/zeux/pugixml/tar.gz/refs/tags/v1.15"
SHA256 = "b39647064d9e28297a34278bfb897092bf33b7c487906ddfc094c9e8868bddcb"
TRIPLES = {
    "macosx": "arm64-apple-macos11.0",
    "iphoneos": "arm64-apple-ios16.0",
    "iphonesimulator": "arm64-apple-ios16.0-simulator",
}


def prepare(project):
    if platform.system() != "Darwin" or platform.machine() != "arm64":
        raise RuntimeError("Preparing the Apple archives requires Apple Silicon and Xcode")
    vendor = project / "Vendor"
    headers = vendor / "include"
    headers.mkdir(parents=True, exist_ok=False)
    with urllib.request.urlopen(URL, timeout=60) as response:
        payload = response.read(8 * 1024 * 1024 + 1)
    if hashlib.sha256(payload).hexdigest() != SHA256:
        raise RuntimeError("Unexpected pugixml archive SHA-256")
    with tempfile.TemporaryDirectory() as folder:
        source = Path(folder) / "pugixml.cpp"
        with tarfile.open(fileobj=io.BytesIO(payload), mode="r:gz") as archive:
            for name, dest in {
                "src/pugixml.cpp": source,
                "src/pugixml.hpp": headers / "pugixml.hpp",
                "src/pugiconfig.hpp": headers / "pugiconfig.hpp",
                "LICENSE.md": project / "LICENSE.pugixml",
            }.items():
                member = archive.getmember("pugixml-1.15/" + name)
                if not member.isfile():
                    raise RuntimeError(f"Expected regular pugixml input: {name}")
                with archive.extractfile(member) as stream:
                    dest.write_bytes(stream.read())
        for sdk, triple in TRIPLES.items():
            output = vendor / "lib" / sdk
            output.mkdir(parents=True)
            obj = Path(folder) / "pugixml.o"
            subprocess.run(["xcrun", "--sdk", sdk, "clang++", "-target", triple,
                            "-std=c++17", "-I", headers, "-c", source, "-o", obj], check=True)
            subprocess.run(["xcrun", "--sdk", sdk, "ar", "rcs", output / "libpugixml.a", obj], check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("project", type=Path)
    prepare(parser.parse_args().project.resolve(strict=True))
