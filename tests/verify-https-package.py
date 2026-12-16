"""Test an exact real HTTPS dependency with no CMake install available to SwiftPM."""
from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
import urllib.request

REPOSITORY = "https://github.com/swiftlang/swift-cmark.git"
VERSION = "0.7.1"
REVISION = "5d9bdaa4228b381639fff09403e39a04926e2dbe"
DIGEST = "1f446f9de52a4d0031995f2c5a4d197384d53ac4cb479e09ebf3e4984cff9525"


def verify(work):
    archive = work / "source.tar.gz"
    with urllib.request.urlopen(
            f"https://codeload.github.com/swiftlang/swift-cmark/tar.gz/refs/tags/{VERSION}", timeout=60) as response:
        archive.write_bytes(response.read(20_000_001))
    if sha256(archive.read_bytes()).hexdigest() != DIGEST:
        raise RuntimeError("swift-cmark archive checksum did not match the pinned tag")
    with tarfile.open(archive) as source:
        source.extractall(work, filter="data")
    upstream = work / f"swift-cmark-{VERSION}"
    build = work / "cmake-build"
    vendor = work / "cmake-install"
    subprocess.run(["cmake", "-S", str(upstream), "-B", str(build), "-DBUILD_TESTING=OFF",
                    "-DCMARK_THREADING=OFF", "-DBUILD_SHARED_LIBS=OFF", "-DCMAKE_INSTALL_LIBDIR=lib",
                    f"-DCMAKE_INSTALL_PREFIX={vendor}"], check=True)
    subprocess.run(["cmake", "--build", str(build), "--parallel", "4"], check=True)
    subprocess.run(["cmake", "--install", str(build)], check=True)

    wrapper = work / "wrapper"
    (wrapper / "include").mkdir(parents=True)
    (wrapper / "CMakeLists.txt").write_text("""cmake_minimum_required(VERSION 4.5)
project(MarkdownWrapper LANGUAGES C)
find_package(cmark-gfm CONFIG REQUIRED)
add_library(MarkdownWrapper STATIC wrapper.c)
target_include_directories(MarkdownWrapper PUBLIC include)
target_link_libraries(MarkdownWrapper PRIVATE libcmark-gfm)
""")
    (wrapper / "include" / "wrapper.h").write_text("int markdown_matches(void);\n")
    (wrapper / "wrapper.c").write_text(r"""#include <cmark-gfm.h>
#include <stdlib.h>
#include <string.h>
#include "wrapper.h"

int markdown_matches(void) {
    const char markdown[] = "# SwiftPM\n\n**mapped**\n";
    const char expected[] = "<h1>SwiftPM</h1>\n<p><strong>mapped</strong></p>\n";
    char *html = cmark_markdown_to_html(markdown, sizeof(markdown) - 1, CMARK_OPT_DEFAULT);
    const int matches = html && strcmp(html, expected) == 0;
    free(html);
    return matches;
}
""")
    mapping = work / "packages.json"
    mapping.write_text(json.dumps({"libcmark-gfm": {"url": REPOSITORY, "version": VERSION, "product": "cmark-gfm"}}))
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build" / "cmake2spm"))
    subprocess.run([converter, str(wrapper), "MarkdownWrapper", "--headers", "include", "--package-map",
                    str(mapping), f"-Dcmark-gfm_DIR={vendor / 'lib' / 'cmake'}"], check=True)
    manifest = (wrapper / "Package.swift").read_text()
    if (f'.package(url: "{REPOSITORY}", exact: "{VERSION}")' not in manifest
            or '.product(name: "cmark-gfm", package: "swift-cmark")' not in manifest
            or '.define("CMARK_GFM_STATIC_DEFINE")' not in manifest
            or str(vendor) in manifest or ".binaryTarget(" in manifest):
        raise RuntimeError("Mapping did not preserve the expected package, product and compile definition")

    (wrapper / "CMakeLists.txt").unlink()
    shutil.rmtree(vendor)
    shutil.rmtree(build)
    blocked = work / "bin"
    blocked.mkdir()
    (blocked / "cmake").write_text("#!/bin/sh\necho 'Unexpected CMake invocation' >&2\nexit 99\n")
    (blocked / "cmake").chmod(0o755)
    env = dict(os.environ, PATH=str(blocked) + os.pathsep + os.environ["PATH"])

    consumer = work / "consumer"
    app = consumer / "Sources" / "Smoke"
    app.mkdir(parents=True)
    (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke",
    dependencies: [.package(path: "../wrapper")],
    targets: [.executableTarget(name: "Smoke", dependencies: [
        .product(name: "MarkdownWrapper", package: "wrapper")
    ])])
""")
    (app / "main.swift").write_text("import MarkdownWrapper\nprecondition(markdown_matches() == 1)\n")
    for config in ("debug", "release"):
        subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", config, "Smoke"], env=env, check=True)
    resolved = json.loads((consumer / "Package.resolved").read_text())
    if not any(pin["identity"] == "swift-cmark" and pin["state"] == {"version": VERSION, "revision": REVISION}
               for pin in resolved["pins"]):
        raise RuntimeError("SwiftPM did not resolve the expected upstream swift-cmark version and revision")
    print("PASS: mapped swift-cmark over HTTPS, exact Markdown output (debug and release)", flush=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="cmake2spm-https-map-") as scratch:
        verify(Path(scratch))
