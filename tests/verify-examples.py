#!/usr/bin/env python3
"""Generate manifests from the repository examples and run a Swift consumer."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
from zipfile import ZipFile
from example_snapshots import copy_example_source, read_snapshot_index, snapshot_directory, INDEX_PATH
from example_workers import bounded_build_args, configure_build_jobs, positive_int, verify_selected
from executable_examples import verify_executable_chain
from interface_examples import verify_private_interface_leaves

ROOT = Path(__file__).resolve().parents[1]
EXAMPLES = ROOT / "examples"
CASES = {
    "c-adder": ("01-c-adder/CAdder", "CAdder", None),
    "modular-cpp": ("02-modular-cpp", "ModularCPP", "modular_answer() == 42"),
    "mixed-sdk": ("03-mixed-sdk", "ExampleSDK", "sdk_answer() == 44"),
    "mixed-sdk-private-cpp": ("03-mixed-sdk", "ExampleSDK", "sdk_answer() == 47"),
    "runtime-data": ("04-runtime-data/RuntimeData", "RuntimeData", None),
    "multi-product-selected": ("05-multi-product/SDK", None, None),
    "multi-product-automatic": ("05-multi-product/SDK", None, None),
    "multi-product-cpp17": ("06-multi-product-cpp/SDK", None, None),
    "multi-product-cpp20": ("06-multi-product-cpp/SDK", None, None),
    "multi-product-cpp-nested20": ("06-multi-product-cpp/SDK", None, None),
    "multi-product-cpp-math17": ("06-multi-product-cpp/SDK", None, None),
    "public-source-sdk": ("07-public-source-sdk/SDK", None, None),
    "private-source-sdk-auto": ("08-private-source-sdk/SDK", None, None),
    "private-source-sdk-single": ("08-private-source-sdk/SDK", None, None),
    "multiple-fetchcontent": ("09-multiple-fetchcontent/SDK", None, None),
    "multiple-fetchcontent-cpp20": ("10-multiple-fetchcontent-cpp/SDK", None, None),
    "automatic-fetchcontent": ("11-automatic-fetchcontent/SDK", None, None),
    "configured-fetchcontent": ("12-configured-fetchcontent/SDK", None, None),
    "fetchcontent-source-subdir": ("13-fetchcontent-source-subdir/SDK", None, None),
    "nested-fetchcontent-source-subdir": ("14-nested-fetchcontent-source-subdir/SDK", None, None),
    "fetched-system-includes": ("15-fetched-system-includes/SDK", None, None),
    "public-source-fetchcontent": ("17-public-source-fetchcontent/SDK", None, None),
    "public-fetchcontent-diamond": ("18-public-fetchcontent-diamond/SDK", None, None),
    "public-fetchcontent-cpp17": ("19-public-fetchcontent-cpp/SDK", None, None),
    "public-fetchcontent-cpp20": ("19-public-fetchcontent-cpp/SDK", None, None),
    "mixed-public-fetchcontent-cpp20": ("20-mixed-public-fetchcontent-cpp/SDK", None, None),
    "multiple-targets-fetchcontent": ("21-multiple-targets-fetchcontent/SDK", None, None),
    "fetched-multitarget-gmock": ("22-multiple-targets-gmock/SDK", None, None),
    "normal-pinned-git": ("23-normal-pinned-git/SDK", None, None),
    "normal-pinned-git-subdir": ("24-normal-git-source-subdir/SDK", None, None),
    "native-zlib": ("25-native-zlib/SDK", None, None),
    "libspng-native-zlib": ("26-libspng", None, None),
    "libpng-configured-header-utility": ("32-libpng", "png_static", None),
    "libpng-build-header-utility": ("32-libpng", "png_static", None),
    "configured-header-build-include": ("33-configured-header-build-include/SDK", "ConfiguredSDK", None),
    "libyaml-configure-trace": ("37-libyaml", "yaml", None),
    "unlisted-configured-header": ("37a-unlisted-configured-header/SDK", "TraceSDK", None),
    "miniz-amalgamation": ("39-miniz-amalgamation", "miniz", None),
    "configured-c-source": ("39a-configured-c-source/SDK", "ConfiguredSourceSDK", None),
    "miniz-installed-headers": ("39-miniz-amalgamation", "miniz", None),
    "cmark-installed-headers": ("40-cmark-installed-headers", "cmark", None),
    "jansson-installed-headers": ("41-jansson-installed-headers", "jansson", None),
    "cjson-installed-headers": ("42-cjson-installed-headers", "cjson", None),
    "cjson-installed-graph": ("44-cjson-installed-graph", None, None),
    "tinyxml2-installed-cpp17": ("45-tinyxml2-installed-headers", "tinyxml2", None),
    "tinyxml2-installed-cpp20": ("45-tinyxml2-installed-headers", "tinyxml2", None),
    "double-conversion-installed": ("46-double-conversion-installed", "double-conversion", None),
    "libcbor-installed-directory": ("47-libcbor-installed-directory", "cbor", None),
    "utf8proc-included-data": ("48-utf8proc-included-data", "utf8proc", None),
    "json-c-traced-private-header": ("49-json-c-traced-private-header", "json-c", None),
    "public-header-fileset": ("50-public-header-fileset/SDK", None, None),
    "materialx-core-fileset": ("51-materialx-core-fileset", "MaterialXCore", None),
    "multiple-header-filesets": ("52-multiple-header-filesets/SDK", None, None),
    "automatic-localization-exclusion": ("53-automatic-localization-exclusion/SDK", None, None),
    "configured-cpp-source": ("54-configured-cpp-source/SDK", None, None),
    "split-installed-headers": ("55-split-installed-headers/SDK", None, None),
    "overlapping-header-file-sets": ("56-overlapping-header-file-sets/SDK", None, None),
    "local-compiler-flags": ("56a-local-compiler-flags/SDK", "LocalFlags", None),
    "expat-installed-local-flags": ("57-expat-installed-local-flags", "expat", None),
    "libjpeg-turbo-configured-headers": ("58-libjpeg-turbo-configured-headers", "jpeg-static", None),
    "libjpeg-turbo-public-prelude": ("59-public-header-prelude", "jpeg-static", None),
    "libdeflate-diagnostics": ("60-libdeflate-diagnostics", "libdeflate_static", None),
    "cares-diagnostics": ("61-cares-diagnostics", "c-ares", None),
    "cares-automatic-headers": ("66-cares-automatic-headers", "c-ares", None),
    "libxml2-namespaced-headers": ("67-libxml2-namespaced-headers", "LibXml2", None),
    "libxml2-automatic-headers": ("68-libxml2-automatic-headers", "LibXml2", None),
    "libxml2-native-threads": ("73-libxml2-native-threads", "LibXml2", None),
    "libuv-linux-links": ("69-libuv-linux-links", "uv_a", None),
    "libuv-module-header": ("70-libuv-module-header", "uv_a", None),
    "spdlog-native-threads": ("71-spdlog-native-threads", None, None),
    "native-private-threads": ("72-native-private-threads/SDK", None, None),
    "native-private-threads-subdir": ("72-native-private-threads/SDKSubdir", None, None),
    "native-private-threads-links": ("72-native-private-threads/SDKNativeLinks", None, None),
    "multiple-native-threads": ("74-multiple-native-threads/SDK", None, None),
    "native-threads-source-graph": ("75-native-threads-source-graph/SDK", "WorkerB", None),
    "native-threads-nonleaf": ("75-native-threads-source-graph/SDKNonleaf", "WorkerB", None),
    "native-threads-deep": ("75-native-threads-source-graph/SDKDeep", "WorkerC", None),
    "split-installed-directories": ("62-split-installed-directories/SDK", None, None),
    "split-installed-package-metadata": ("63-split-installed-package-metadata/SDK", None, None),
    "configured-source-list": ("64-configured-source-list/SDK", None, None),
    "unused-threads-probe": ("65-unused-threads-probe/SDK", None, None),
    "lz4-installed-headers": ("43-lz4-installed-headers", "lz4_static", None),
    "libogg-configured-headers": ("34-libogg", "ogg", None),
    "configured-multi-product": ("35-configured-multi-product/SDK", None, None),
    "build-header-utility": ("36-build-header-utility/SDK", "GeneratedSDK", None),
    "private-configured-graph": ("36-private-configured-graph/SDK", "Root", None),
    "public-configured-graph": ("38-public-configured-graph/SDK", None, None),
    "public-configured-graph-cpp20": ("38-public-configured-graph/SDKCpp", None, None),
    "public-configured-diamond": ("38a-public-configured-diamond/SDK", None, None),
    "multiple-inferred-linux-archives": ("27-multiple-inferred-archives/SDK", "ArchiveSDK", None),
    "multiple-inferred-linux-generated-maps": ("27-multiple-inferred-archives/SDK", "ArchiveSDK", None),
    "find-library-native-archive": ("28-find-library-native-archive/SDK", "FindArchiveSDK", None),
    "find-library-unknown-archive": ("28-find-library-native-archive/SDK", "FindArchiveSDK", None),
    "find-library-configured-archive": ("28-find-library-native-archive/SDK", "FindArchiveSDK", None),
    "independent-binary-products": ("29-independent-binary-products/SDK", None, None),
    "implicit-cxx-standard": ("30-implicit-cxx-standard/SDK", None, None),
    "native-implicit-link-libraries": ("31-native-implicit-link-libraries/SDK", None, None),
    "private-interface-xxhash-leaves": ("78-private-interface-source-leaves/OSS", "SDK", None),
    "private-interface-source-graph": ("79-private-interface-source-graph/SDK", "SDK", None),
    "private-interface-shared-source": ("80-private-interface-shared-source/SDK", "SDK", None),
    "nested-private-interface-source": ("81-nested-private-interface-source/SDK", "SDK", None),
    "private-interface-source-leaves": ("78-private-interface-source-leaves/SDK", "SDK", None),
    "executable-source-chain": ("76-executable-source-chain/Tool", None, None),
    "executable-source-chain-all": ("76-executable-source-chain/Tool", None, None),
    "executable-source-chain-cpp": ("76-executable-source-chain/ToolCpp", None, None),
    "executable-xxhash-chain": ("77-executable-xxhash-chain/SDK", None, None),
}

PUBLIC_CPP_FETCH_CASES = {"public-fetchcontent-cpp17", "public-fetchcontent-cpp20", "mixed-public-fetchcontent-cpp20"}
PUBLIC_FETCH_CASES = {"public-source-fetchcontent", "public-fetchcontent-diamond"} | PUBLIC_CPP_FETCH_CASES
PUBLIC_CONFIGURED_CASES = {"public-configured-graph", "public-configured-graph-cpp20"}
PRIVATE_SOURCE_CASES = {"private-source-sdk-auto", "private-source-sdk-single"}
MIXED_CASES = {"mixed-sdk", "mixed-sdk-private-cpp"}
LINUX_MATH_CASES = {"multi-product-cpp-math17"}
MULTI_ARCHIVE_CASES = {"multiple-inferred-linux-archives", "multiple-inferred-linux-generated-maps"}
UNKNOWN_ARCHIVE_CASES = {"find-library-unknown-archive", "find-library-configured-archive"}
FIND_ARCHIVE_CASES = {"find-library-native-archive"} | UNKNOWN_ARCHIVE_CASES
LINUX_ONLY_CASES = LINUX_MATH_CASES | MULTI_ARCHIVE_CASES | FIND_ARCHIVE_CASES | {"independent-binary-products", "implicit-cxx-standard", "native-implicit-link-libraries", "libpng-configured-header-utility", "libpng-build-header-utility", "miniz-amalgamation", "miniz-installed-headers", "materialx-core-fileset", "expat-installed-local-flags", "libjpeg-turbo-configured-headers", "libjpeg-turbo-public-prelude", "libdeflate-diagnostics", "cares-diagnostics", "unused-threads-probe", "cares-automatic-headers", "libxml2-namespaced-headers", "libxml2-automatic-headers", "libxml2-native-threads", "libuv-linux-links", "libuv-module-header", "spdlog-native-threads", "native-private-threads", "native-private-threads-subdir", "native-private-threads-links", "multiple-native-threads", "native-threads-source-graph", "native-threads-nonleaf", "native-threads-deep"}
NESTED_CPP_CASES = {"multi-product-cpp-nested20"}
CPP_PRODUCT_CASES = {"multi-product-cpp17", "multi-product-cpp20"} | LINUX_MATH_CASES | NESTED_CPP_CASES
MULTI_PRODUCT_CASES = {"multi-product-selected", "multi-product-automatic"} | CPP_PRODUCT_CASES


def run(*args, **kwargs):
    return subprocess.run(bounded_build_args(args), check=True, text=True, timeout=180, **kwargs)


def rejected_swift_build(args, **kwargs):
    return subprocess.run(bounded_build_args(args), **kwargs)


def dump_manifest(package):
    # SwiftPM may create scratch metadata even when only evaluating the
    # manifest (e.g. Swift 6.4 .build/CACHEDIR.TAG). Keep it outside the
    # generated package so exact staged-file comparisons remain complete.
    with tempfile.TemporaryDirectory(prefix="cmake2spm-manifest-scratch-") as scratch:
        return json.loads(run("swift", "package", "--package-path", package,
                              "--scratch-path", scratch, "dump-package", stdout=subprocess.PIPE).stdout)


def verify(case, work, converter, manifest_only):
    example, target, assertion = CASES[case]
    source = work / "input"
    if case == "spdlog-native-threads":
        upstream = work / "upstream"
        run("git", "clone", "--depth", "1", "--branch", "v1.15.3",
            "https://github.com/gabime/spdlog.git", upstream)
        if run("git", "-C", upstream, "rev-parse", "HEAD", stdout=subprocess.PIPE).stdout.strip() != "6fa36017cfd5731d617e1a934f0e5ea9c4445b13" or run(
                "git", "-C", upstream, "status", "--porcelain", stdout=subprocess.PIPE).stdout:
            raise RuntimeError("spdlog pinned checkout mismatch")
        shutil.copytree(upstream, source, ignore=shutil.ignore_patterns(".git"))
        original = {file.relative_to(source): hashlib.sha256(file.read_bytes()).hexdigest()
                    for file in source.rglob("*") if file.is_file()}
    elif case in {"libuv-linux-links", "libuv-module-header"}:
        upstream = work / "upstream"
        run("git", "clone", "--depth", "1", "--branch", "v1.51.0",
            "https://github.com/libuv/libuv.git", upstream)
        if run("git", "-C", upstream, "rev-parse", "HEAD", stdout=subprocess.PIPE).stdout.strip() != "5152db2cbfeb5582e9c27c5ea1dba2cd9e10759b" or run(
                "git", "-C", upstream, "status", "--porcelain", stdout=subprocess.PIPE).stdout:
            raise RuntimeError("libuv pinned checkout mismatch")
        shutil.copytree(upstream, source, ignore=shutil.ignore_patterns(".git"))
        original = {file.relative_to(source): hashlib.sha256(file.read_bytes()).hexdigest()
                    for file in source.rglob("*") if file.is_file()}
    elif case in {"libxml2-namespaced-headers", "libxml2-automatic-headers", "libxml2-native-threads"}:
        upstream = work / "upstream"
        run("git", "clone", "--depth", "1", "--branch", "v2.14.6",
            "https://github.com/GNOME/libxml2.git", upstream)
        if run("git", "-C", upstream, "rev-parse", "HEAD", stdout=subprocess.PIPE).stdout.strip() != "d23960a130c5bb82779c9405fbbf85e65fb3c57c" or run(
                "git", "-C", upstream, "status", "--porcelain", stdout=subprocess.PIPE).stdout:
            raise RuntimeError("libxml2 pinned checkout mismatch")
        shutil.copytree(upstream, source, ignore=shutil.ignore_patterns(".git"))
        original = {file.relative_to(source): hashlib.sha256(file.read_bytes()).hexdigest()
                    for file in source.rglob("*") if file.is_file()}
    elif case in {"cares-diagnostics", "cares-automatic-headers"}:
        upstream = work / "upstream"
        run("git", "clone", "--depth", "1", "--branch", "v1.34.5",
            "https://github.com/c-ares/c-ares.git", upstream)
        if run("git", "-C", upstream, "rev-parse", "HEAD", stdout=subprocess.PIPE).stdout.strip() != "d3a507e920e7af18a5efb7f9f1d8044ed4750013" or run(
                "git", "-C", upstream, "status", "--porcelain", stdout=subprocess.PIPE).stdout:
            raise RuntimeError("c-ares pinned checkout mismatch")
        shutil.copytree(upstream, source, ignore=shutil.ignore_patterns(".git"))
        original = {file.relative_to(source): hashlib.sha256(file.read_bytes()).hexdigest()
                    for file in source.rglob("*") if file.is_file()}
    elif case == "libdeflate-diagnostics":
        upstream = work / "upstream"
        run("git", "clone", "--depth", "1", "--branch", "v1.25",
            "https://github.com/ebiggers/libdeflate.git", upstream)
        if run("git", "-C", upstream, "rev-parse", "HEAD", stdout=subprocess.PIPE).stdout.strip() != "c8c56a20f8f621e6a966b716b31f1dedab6a41e3" or run(
                "git", "-C", upstream, "status", "--porcelain", stdout=subprocess.PIPE).stdout:
            raise RuntimeError("libdeflate pinned checkout mismatch")
        shutil.copytree(upstream, source, ignore=shutil.ignore_patterns(".git"))
        original = {file.relative_to(source): hashlib.sha256(file.read_bytes()).hexdigest()
                    for file in source.rglob("*") if file.is_file()}
    elif case in {"libjpeg-turbo-configured-headers", "libjpeg-turbo-public-prelude"}:
        upstream = work / "upstream"
        run("git", "clone", "--depth", "1", "--branch", "3.1.2",
            "https://github.com/libjpeg-turbo/libjpeg-turbo.git", upstream)
        if run("git", "-C", upstream, "rev-parse", "HEAD", stdout=subprocess.PIPE).stdout.strip() != "4e151a4ad91001b3aa8c2ece2205c15f487ce320" or run(
                "git", "-C", upstream, "status", "--porcelain", stdout=subprocess.PIPE).stdout:
            raise RuntimeError("libjpeg-turbo pinned checkout mismatch")
        shutil.copytree(upstream, source, ignore=shutil.ignore_patterns(".git"))
        original = {file.relative_to(source): hashlib.sha256(file.read_bytes()).hexdigest()
                    for file in source.rglob("*") if file.is_file()}
    elif case == "expat-installed-local-flags":
        upstream = work / "upstream"
        run("git", "clone", "--depth", "1", "--branch", "R_2_7_3",
            "https://github.com/libexpat/libexpat.git", upstream)
        commit = run("git", "-C", upstream, "rev-parse", "HEAD", stdout=subprocess.PIPE).stdout.strip()
        if commit != "4575e52f83e0d6d7bd24939eab8952bbc7bc358f" or run(
                "git", "-C", upstream, "status", "--porcelain", stdout=subprocess.PIPE).stdout:
            raise RuntimeError("Expat pinned checkout mismatch")
        shutil.copytree(upstream / "expat", source)
        original = {file.relative_to(source): hashlib.sha256(file.read_bytes()).hexdigest()
                    for file in source.rglob("*") if file.is_file()}
    elif case == "materialx-core-fileset":
        archive = work / "materialx.tar.gz"
        commit = "670d0928feb760bdc7c52f86690aa0837afe35cd"
        digest = "a67f483e0e68beed190ccef3fb0416a74ef7041f74e1c38960d1c19bd25ce2c9"
        with urllib.request.urlopen(f"https://codeload.github.com/AcademySoftwareFoundation/MaterialX/tar.gz/{commit}", timeout=120) as f:
            archive.write_bytes(f.read(130_000_001))
        if hashlib.sha256(archive.read_bytes()).hexdigest() != digest:
            raise RuntimeError("MaterialX archive SHA-256 mismatch")
        with tarfile.open(archive) as f:
            f.extractall(work, filter="data")
        (work / f"MaterialX-{commit}").rename(source)
        original = {file.relative_to(source): hashlib.sha256(file.read_bytes()).hexdigest()
                    for file in source.rglob("*") if file.is_file()}
    elif case == "libspng-native-zlib":
        # Use an unmodified real project; no downloaded upstream source is
        # committed to the examples tree.
        archive = work / "libspng.tar.gz"
        commit = "fb768002d4288590083a476af628e51c3f1d47cd"
        digest = "d656813290d70a750b69e768323ff3b3875adf8c2e8c2fdb4e57ca1467abf86a"
        with urllib.request.urlopen(f"https://codeload.github.com/randy408/libspng/tar.gz/{commit}", timeout=60) as f:
            archive.write_bytes(f.read(5_000_001))
        if hashlib.sha256(archive.read_bytes()).hexdigest() != digest:
            raise RuntimeError("libspng archive SHA-256 mismatch")
        with tarfile.open(archive) as f:
            f.extractall(work, filter="data")
        (work / f"libspng-{commit}").rename(source)
        original = {file.relative_to(source): file.read_bytes()
                    for file in source.rglob("*") if file.is_file()}
    elif case in {"libpng-configured-header-utility", "libpng-build-header-utility"}:
        archive = work / "libpng.tar.gz"
        with urllib.request.urlopen("https://codeload.github.com/pnggroup/libpng/tar.gz/refs/tags/v1.6.44", timeout=60) as f:
            archive.write_bytes(f.read(20_000_001))
        if hashlib.sha256(archive.read_bytes()).hexdigest() != "0ef5b633d0c65f780c4fced27ff832998e71478c13b45dfb6e94f23a82f64f7c":
            raise RuntimeError("libpng archive SHA-256 mismatch")
        with tarfile.open(archive) as f:
            f.extractall(work, filter="data")
        (work / "libpng-1.6.44").rename(source)
        original = {file.relative_to(source): file.read_bytes()
                    for file in source.rglob("*") if file.is_file()}
    elif case in {"miniz-amalgamation", "miniz-installed-headers"}:
        archive = work / "miniz.tar.gz"
        with urllib.request.urlopen("https://codeload.github.com/richgel999/miniz/tar.gz/refs/tags/3.1.2", timeout=60) as f:
            archive.write_bytes(f.read(5_000_001))
        if hashlib.sha256(archive.read_bytes()).hexdigest() != "98468f8924934b723276680f85238b6c78bf1f8b49b4459cc9b7214a20e2e9fb":
            raise RuntimeError("miniz archive SHA-256 mismatch")
        with tarfile.open(archive) as f:
            f.extractall(work, filter="data")
        (work / "miniz-3.1.2").rename(source)
        original = {file.relative_to(source): file.read_bytes() for file in source.rglob("*") if file.is_file()}
    elif case == "json-c-traced-private-header":
        archive = work / "json-c.tar.gz"
        with urllib.request.urlopen("https://codeload.github.com/json-c/json-c/tar.gz/refs/tags/json-c-0.19-20260627", timeout=60) as f:
            archive.write_bytes(f.read(5_000_001))
        if hashlib.sha256(archive.read_bytes()).hexdigest() != "f17a6d7d265cf840dfd8f0f46a606d98c6b5b26dc7cfe27275d1546a213086c8":
            raise RuntimeError("json-c archive SHA-256 mismatch")
        with tarfile.open(archive) as f:
            f.extractall(work, filter="data")
        (work / "json-c-json-c-0.19-20260627").rename(source)
        original = {file.relative_to(source): file.read_bytes() for file in source.rglob("*") if file.is_file()}
    elif case == "utf8proc-included-data":
        archive = work / "utf8proc.tar.gz"
        with urllib.request.urlopen("https://codeload.github.com/JuliaStrings/utf8proc/tar.gz/refs/tags/v2.12.0", timeout=60) as f:
            archive.write_bytes(f.read(5_000_001))
        if hashlib.sha256(archive.read_bytes()).hexdigest() != "f564011d38b2888d583d510b08e69ffa15aa117155db1b9b49ef1dfe1fa25111":
            raise RuntimeError("utf8proc archive SHA-256 mismatch")
        with tarfile.open(archive) as f:
            f.extractall(work, filter="data")
        (work / "utf8proc-2.12.0").rename(source)
        original = {file.relative_to(source): file.read_bytes() for file in source.rglob("*") if file.is_file()}
    elif case == "libcbor-installed-directory":
        archive = work / "libcbor.tar.gz"
        with urllib.request.urlopen("https://codeload.github.com/PJK/libcbor/tar.gz/refs/tags/v0.14.0", timeout=60) as f:
            archive.write_bytes(f.read(5_000_001))
        if hashlib.sha256(archive.read_bytes()).hexdigest() != "a8c1516e741562cf95aa4479c64916c3d4d2623e24fdc35e414e2320e7300aae":
            raise RuntimeError("libcbor archive SHA-256 mismatch")
        with tarfile.open(archive) as f:
            f.extractall(work, filter="data")
        (work / "libcbor-0.14.0").rename(source)
        original = {file.relative_to(source): file.read_bytes() for file in source.rglob("*") if file.is_file()}
    elif case == "double-conversion-installed":
        archive = work / "double-conversion.tar.gz"
        with urllib.request.urlopen("https://codeload.github.com/google/double-conversion/tar.gz/refs/tags/v3.4.0", timeout=60) as f:
            archive.write_bytes(f.read(20_000_001))
        if hashlib.sha256(archive.read_bytes()).hexdigest() != "42fd4d980ea86426e457b24bdfa835a6f5ad9517ddb01cdb42b99ab9c8dd5dc9":
            raise RuntimeError("double-conversion archive SHA-256 mismatch")
        with tarfile.open(archive) as f:
            f.extractall(work, filter="data")
        (work / "double-conversion-3.4.0").rename(source)
        original = {file.relative_to(source): file.read_bytes() for file in source.rglob("*") if file.is_file()}
    elif case in {"tinyxml2-installed-cpp17", "tinyxml2-installed-cpp20"}:
        archive = work / "tinyxml2.tar.gz"
        with urllib.request.urlopen("https://codeload.github.com/leethomason/tinyxml2/tar.gz/refs/tags/10.0.0", timeout=60) as f:
            archive.write_bytes(f.read(5_000_001))
        if hashlib.sha256(archive.read_bytes()).hexdigest() != "3bdf15128ba16686e69bce256cc468e76c7b94ff2c7f391cc5ec09e40bff3839":
            raise RuntimeError("TinyXML-2 archive SHA-256 mismatch")
        with tarfile.open(archive) as f:
            f.extractall(work, filter="data")
        (work / "tinyxml2-10.0.0").rename(source)
        original = {file.relative_to(source): file.read_bytes() for file in source.rglob("*") if file.is_file()}
    elif case == "lz4-installed-headers":
        archive = work / "lz4.tar.gz"
        with urllib.request.urlopen("https://codeload.github.com/lz4/lz4/tar.gz/refs/tags/v1.10.0", timeout=60) as f:
            archive.write_bytes(f.read(5_000_001))
        if hashlib.sha256(archive.read_bytes()).hexdigest() != "537512904744b35e232912055ccf8ec66d768639ff3abe5788d90d792ec5f48b":
            raise RuntimeError("LZ4 archive SHA-256 mismatch")
        with tarfile.open(archive) as f:
            f.extractall(work, filter="data")
        (work / "lz4-1.10.0").rename(source)
        original = {file.relative_to(source): file.read_bytes() for file in source.rglob("*") if file.is_file()}
    elif case in {"cjson-installed-headers", "cjson-installed-graph"}:
        archive = work / "cjson.tar.gz"
        with urllib.request.urlopen("https://codeload.github.com/DaveGamble/cJSON/tar.gz/refs/tags/v1.7.19", timeout=60) as f:
            archive.write_bytes(f.read(5_000_001))
        if hashlib.sha256(archive.read_bytes()).hexdigest() != "7fa616e3046edfa7a28a32d5f9eacfd23f92900fe1f8ccd988c1662f30454562":
            raise RuntimeError("cJSON archive SHA-256 mismatch")
        with tarfile.open(archive) as f:
            f.extractall(work, filter="data")
        (work / "cJSON-1.7.19").rename(source)
        original = {file.relative_to(source): file.read_bytes() for file in source.rglob("*") if file.is_file()}
    elif case == "jansson-installed-headers":
        archive = work / "jansson.tar.gz"
        with urllib.request.urlopen("https://codeload.github.com/akheron/jansson/tar.gz/refs/tags/v2.14.1", timeout=60) as f:
            archive.write_bytes(f.read(5_000_001))
        if hashlib.sha256(archive.read_bytes()).hexdigest() != "979210eaffdffbcf54cfc34d047fccde13f21b529a381df26db871d886f729a4":
            raise RuntimeError("Jansson archive SHA-256 mismatch")
        with tarfile.open(archive) as f:
            f.extractall(work, filter="data")
        (work / "jansson-2.14.1").rename(source)
        original = {file.relative_to(source): file.read_bytes() for file in source.rglob("*") if file.is_file()}
    elif case == "cmark-installed-headers":
        archive = work / "cmark.tar.gz"
        with urllib.request.urlopen("https://codeload.github.com/commonmark/cmark/tar.gz/refs/tags/0.31.1", timeout=60) as f:
            archive.write_bytes(f.read(5_000_001))
        if hashlib.sha256(archive.read_bytes()).hexdigest() != "3da93db5469c30588cfeb283d9d62edfc6ded9eb0edc10a4f5bbfb7d722ea802":
            raise RuntimeError("cmark archive SHA-256 mismatch")
        with tarfile.open(archive) as f:
            f.extractall(work, filter="data")
        (work / "cmark-0.31.1").rename(source)
        original = {file.relative_to(source): file.read_bytes() for file in source.rglob("*") if file.is_file()}
    elif case == "libyaml-configure-trace":
        archive = work / "yaml.tar.gz"
        commit = "2c891fc7a770e8ba2fec34fc6b545c672beb37e6"
        with urllib.request.urlopen(f"https://codeload.github.com/yaml/libyaml/tar.gz/{commit}", timeout=60) as f:
            archive.write_bytes(f.read(5_000_001))
        if hashlib.sha256(archive.read_bytes()).hexdigest() != "77987051b6f5bee8ba472f1efbe0053663a58d8d3e7a2f0f4a27d178adbf8844":
            raise RuntimeError("libyaml archive SHA-256 mismatch")
        with tarfile.open(archive) as f:
            f.extractall(work, filter="data")
        (work / f"libyaml-{commit}").rename(source)
        original = {file.relative_to(source): file.read_bytes() for file in source.rglob("*") if file.is_file()}
    elif case == "libogg-configured-headers":
        archive = work / "ogg.tar.gz"
        with urllib.request.urlopen("https://codeload.github.com/xiph/ogg/tar.gz/refs/tags/v1.3.6", timeout=60) as f:
            archive.write_bytes(f.read(5_000_001))
        if hashlib.sha256(archive.read_bytes()).hexdigest() != "95b643da661155d79db9de2fca55daed3a8d491039829def246aacb3d9201c81":
            raise RuntimeError("libogg archive SHA-256 mismatch")
        with tarfile.open(archive) as f:
            f.extractall(work, filter="data")
        (work / "ogg-1.3.6").rename(source)
        original = {file.relative_to(source): file.read_bytes() for file in source.rglob("*") if file.is_file()}
    else:
        copy_example_source(EXAMPLES / example, source)
        if case in {"build-header-utility", "unlisted-configured-header"}:
            original = {p.relative_to(source): p.read_bytes() for p in source.rglob("*") if p.is_file()}
    staged = work / ("CAdder" if case == "c-adder" else "staged")
    if case == "private-interface-xxhash-leaves":
        run("python3", EXAMPLES / "77-executable-xxhash-chain/prepare.py", source)
    if case in {"private-interface-source-graph", "private-interface-shared-source", "nested-private-interface-source"}:
        run("python3", EXAMPLES / "79-private-interface-source-graph/prepare.py", source)
    if case in {"private-interface-source-leaves", "private-interface-xxhash-leaves", "private-interface-source-graph", "private-interface-shared-source", "nested-private-interface-source"}:
        return verify_private_interface_leaves(case, work, converter, source, staged, manifest_only, run, dump_manifest)
    if case == "executable-xxhash-chain":
        run("python3", EXAMPLES / "77-executable-xxhash-chain/prepare.py", source)
    if case in {"executable-source-chain", "executable-source-chain-all", "executable-source-chain-cpp", "executable-xxhash-chain"}:
        return verify_executable_chain(case, work, converter, source, staged, manifest_only, run, dump_manifest)
    if case in MULTI_PRODUCT_CASES or case == "public-source-sdk":
        targets = ["RootA", "RootB", "Shared"] if case == "multi-product-selected" else []
        args = [converter, source, *targets, "--stage-dir", staged]
        if case in CPP_PRODUCT_CASES:
            args.append(f"-DCMAKE_CXX_STANDARD={case[-2:]}")
        if case in LINUX_MATH_CASES:
            args.append("-DEXAMPLE_CPP_NATIVE_MATH=ON")
        if case in NESTED_CPP_CASES:
            args.append("-DEXAMPLE_CPP_NESTED_PRIVATE=ON")
    elif case in FIND_ARCHIVE_CASES:
        run("python3", EXAMPLES / "28-find-library-native-archive/prepare.py", source)
        triple = f"{platform.machine()}-unknown-linux-gnu"
        args = [converter, source, target, "--headers", "include",
                "--auto-artifactbundle", triple, "--artifact-version", "1.0.0"]
        if case in UNKNOWN_ARCHIVE_CASES:
            args += ["-DEXAMPLE_UNKNOWN_IMPORT=ON"]
        if case == "find-library-configured-archive":
            args += ["-DEXAMPLE_CONFIGURED_IMPORT=ON", "-DCMAKE_BUILD_TYPE=Release",
                     "-DCMAKE_C_FLAGS_RELEASE=", "-DCMAKE_C_FLAGS_DEBUG="]
        args += ["--stage-dir", staged]
    elif case == "native-implicit-link-libraries":
        args = [converter, source, "--preserve-native-link-libraries", "--stage-dir", staged]
    elif case == "implicit-cxx-standard":
        args = [converter, source, "--stage-dir", staged]
    elif case == "independent-binary-products":
        run("python3", EXAMPLES / "29-independent-binary-products/prepare.py", source)
        triple = f"{platform.machine()}-unknown-linux-gnu"
        args = [converter, source, "--auto-artifactbundle", triple, "--artifact-version", "1.0.0",
                "--stage-dir", staged]
    elif case in MULTI_ARCHIVE_CASES:
        run("python3", EXAMPLES / "27-multiple-inferred-archives/prepare.py", source)
        if case.endswith("generated-maps"):
            for name in ("First", "Second"):
                (source / f"Vendor/{name}/headers/module.modulemap").unlink()
        triple = f"{platform.machine()}-unknown-linux-gnu"
        args = [converter, source, target, "--headers", "include",
                "--auto-artifactbundle", triple, "--artifact-version", "1.2.3", "--stage-dir", staged]
    elif case == "materialx-core-fileset":
        args = [converter, source, target, "--stage-dir", staged,
                "-DMATERIALX_BUILD_GEN_GLSL=OFF", "-DMATERIALX_BUILD_GEN_OSL=OFF",
                "-DMATERIALX_BUILD_GEN_MDL=OFF", "-DMATERIALX_BUILD_GEN_MSL=OFF",
                "-DMATERIALX_BUILD_GEN_SLANG=OFF", "-DMATERIALX_BUILD_RENDER=OFF",
                "-DMATERIALX_BUILD_USE_CCACHE=OFF", "-DMATERIALX_BUILD_TESTS=OFF",
                "-DCMAKE_CXX_EXTENSIONS=OFF", "-DCMAKE_BUILD_TYPE=SwiftPM", "--omit-standard-flags",
                "--omit-flag=-fvisibility=hidden", "--omit-flag=-fPIC",
                "--omit-flag=-Wunused-parameter", "--omit-flag=-Wno-missing-braces"]
    elif case in {"native-threads-source-graph", "native-threads-nonleaf", "native-threads-deep"}:
        args = [converter, source, target, "--auto-headers", "-DCMAKE_BUILD_TYPE=SwiftPM", "--stage-dir", staged]
    elif case == "multiple-native-threads":
        args = [converter, source, "-DCMAKE_BUILD_TYPE=SwiftPM", "--stage-dir", staged]
    elif case in {"native-private-threads", "native-private-threads-subdir", "native-private-threads-links"}:
        args = [converter, source, "-DCMAKE_BUILD_TYPE=SwiftPM", "--stage-dir", staged]
    elif case == "spdlog-native-threads":
        spdlog_options = ["-DSPDLOG_BUILD_TESTS=OFF", "-DSPDLOG_BUILD_EXAMPLE=OFF",
                          "-DSPDLOG_BUILD_BENCH=OFF", "-DSPDLOG_BUILD_SHARED=OFF",
                          "-DSPDLOG_FMT_EXTERNAL=OFF", "-DCMAKE_CXX_STANDARD=17",
                          "-DCMAKE_CXX_EXTENSIONS=OFF", "-DCMAKE_BUILD_TYPE=SwiftPM", "--omit-standard-flags"]
        args = [converter, source, *spdlog_options, "--stage-dir", staged]
    elif case in {"libuv-linux-links", "libuv-module-header"}:
        uv_options = ["-DLIBUV_BUILD_SHARED=OFF", "-DLIBUV_BUILD_TESTS=OFF",
                      "-DLIBUV_BUILD_BENCH=OFF", "-DCMAKE_BUILD_TYPE=SwiftPM",
                      "--preserve-compiler-flag=-fno-strict-aliasing", "--preserve-compiler-flag=-fvisibility=hidden"]
        uv_headers = ("uv.h", "uv/errno.h", "uv/version.h", "uv/unix.h", "uv/linux.h", "uv/threadpool.h")
        if case == "libuv-module-header":
            uv_headers = tuple(sorted(file.relative_to(source / "include").as_posix()
                                      for file in (source / "include").rglob("*.h")))
            explicit_uv_options = uv_options + ["--auto-headers", "--module-header", "uv.h"]
            uv_options += ["--auto-module-header"]
        else:
            for header in uv_headers:
                uv_options += ["--export-header", f"include/{header}={header}"]
        args = [converter, source, target, *uv_options, "--omit-standard-flags", "--stage-dir", staged]
    elif case in {"libxml2-namespaced-headers", "libxml2-automatic-headers", "libxml2-native-threads"}:
        xml_options = ["-DBUILD_SHARED_LIBS=OFF", "-DLIBXML2_WITH_PROGRAMS=OFF",
                       "-DLIBXML2_WITH_TESTS=OFF", "-DLIBXML2_WITH_PYTHON=OFF",
                       "-DLIBXML2_WITH_ICONV=OFF", "-DLIBXML2_WITH_MODULES=OFF",
                       "-DLIBXML2_WITH_THREADS=" + ("ON" if case == "libxml2-native-threads" else "OFF"), "-DCMAKE_BUILD_TYPE=SwiftPM",
                       "--omit-flag=-fPIC",
                       "--generated-header", "config.h", "--generated-header", "libxml/xmlversion.h",
                       "--export-header", "libxml/xmlversion.h=libxml/xmlversion.h"]
        xml_headers = sorted((source / "include/libxml").glob("*.h"))
        if len(xml_headers) != 45:
            raise RuntimeError("libxml2 pinned public header set differs")
        for header in xml_headers:
            xml_options += ["--export-header", f"include/libxml/{header.name}=libxml/{header.name}"]
        if case == "libxml2-automatic-headers":
            auto_xml_options = xml_options[:9] + ["--omit-standard-flags"]
            args = [converter, source, *auto_xml_options, "--stage-dir", staged]
        else:
            args = [converter, source, target, *xml_options, "--omit-standard-flags", "--stage-dir", staged]
    elif case in {"cares-diagnostics", "cares-automatic-headers"}:
        cares_options = ["-DCARES_STATIC=ON", "-DCARES_SHARED=OFF", "-DCARES_BUILD_TOOLS=OFF",
                         "-DCARES_BUILD_TESTS=OFF", "-DCMAKE_BUILD_TYPE=SwiftPM", "--module-name", "c_ares",
                         "--generated-header", "ares_build.h", "--generated-header", "ares_config.h"]
        for header in ("include/ares.h", "include/ares_nameser.h", "include/ares_dns.h",
                       "include/ares_dns_record.h", "include/ares_version.h", "ares_build.h"):
            cares_options += ["--export-header", header]
        if case == "cares-automatic-headers":
            automatic_options = cares_options[:5] + ["--omit-standard-flags"]
            args = [converter, source, *automatic_options, "--stage-dir", staged]
        else:
            args = [converter, source, target, *cares_options, "--omit-standard-flags", "--stage-dir", staged]
    elif case == "libdeflate-diagnostics":
        deflate_options = ["-DLIBDEFLATE_BUILD_STATIC_LIB=ON", "-DLIBDEFLATE_BUILD_SHARED_LIB=OFF",
                           "-DLIBDEFLATE_BUILD_GZIP=OFF", "-DLIBDEFLATE_BUILD_TESTS=OFF",
                           "-DCMAKE_BUILD_TYPE=SwiftPM"]
        args = [converter, source, *deflate_options, "--omit-standard-flags", "--stage-dir", staged]
    elif case in {"libjpeg-turbo-configured-headers", "libjpeg-turbo-public-prelude"}:
        jpeg_options = ["-DENABLE_SHARED=OFF", "-DENABLE_STATIC=ON", "-DWITH_SIMD=OFF",
                        "-DWITH_TOOLS=OFF", "-DWITH_TESTS=OFF", "-DWITH_TURBOJPEG=OFF",
                        "-DCMAKE_BUILD_TYPE=SwiftPM"]
        if case == "libjpeg-turbo-public-prelude":
            jpeg_options += ["--public-header-prelude", "stddef.h", "--public-header-prelude", "stdio.h"]
        args = [converter, source, *jpeg_options, "--stage-dir", staged]
    elif case == "expat-installed-local-flags":
        expat_options = ["-DEXPAT_SHARED_LIBS=OFF", "-DEXPAT_BUILD_TOOLS=OFF",
                         "-DEXPAT_BUILD_EXAMPLES=OFF", "-DEXPAT_BUILD_TESTS=OFF",
                         "-DEXPAT_BUILD_DOCS=OFF", "-DEXPAT_BUILD_PKGCONFIG=OFF",
                         "-DCMAKE_BUILD_TYPE=SwiftPM", "--omit-standard-flags",
                         "--preserve-compiler-flag=-fno-strict-aliasing",
                         "--preserve-compiler-flag=-fvisibility=hidden"]
        args = [converter, source, target, "--auto-headers", *expat_options, "--stage-dir", staged]
    elif case == "local-compiler-flags":
        args = [converter, source, "LocalFlags", "--headers", "include",
                "--preserve-compiler-flag=-fno-strict-aliasing",
                "--preserve-compiler-flag=-fvisibility=hidden", "--stage-dir", staged]
    elif case in {"configured-multi-product", "public-header-fileset", "multiple-header-filesets", "automatic-localization-exclusion", "configured-cpp-source", "overlapping-header-file-sets", "split-installed-headers", "split-installed-directories", "split-installed-package-metadata", "configured-source-list", "unused-threads-probe"}:
        args = [converter, source, "--stage-dir", staged]
    elif case in PUBLIC_CONFIGURED_CASES or case == "public-configured-diamond":
        args = [converter, source, "--stage-dir", staged]
    elif case == "private-configured-graph":
        args = [converter, source, target, "--stage-dir", staged]
    elif case == "unlisted-configured-header":
        args = [converter, source, "--stage-dir", staged]
    elif case == "configured-c-source":
        args = [converter, source, "--stage-dir", staged]
    elif case in {"miniz-amalgamation", "miniz-installed-headers"}:
        args = [converter, source, "--stage-dir", staged,
                "-DAMALGAMATE_SOURCES=" + ("ON" if case == "miniz-amalgamation" else "OFF"), "-DBUILD_TESTS=OFF",
                "-DBUILD_EXAMPLES=OFF", "-DBUILD_SHARED_LIBS=OFF", "-DCMAKE_BUILD_TYPE=SwiftPM",
                "-DCMAKE_C_COMPILER=gcc", "--omit-standard-flags"]
    elif case == "json-c-traced-private-header":
        args = [converter, source, "--stage-dir", staged, "--stage-exclude", "tests", "-DBUILD_TESTING=OFF",
                "-DBUILD_APPS=OFF", "-DBUILD_SHARED_LIBS=OFF", "-DDISABLE_WERROR=ON", "-DDISABLE_EXTRA_LIBS=ON",
                "-DCMAKE_BUILD_TYPE=SwiftPM", "-DCMAKE_DISABLE_FIND_PACKAGE_Doxygen=ON", "--omit-standard-flags",
                "--omit-flag=-ffunction-sections", "--omit-flag=-fdata-sections", "--omit-flag=-fPIC",
                "--omit-flag=-Wno-error=deprecated-declarations", "--omit-flag=-Wno-shorten-64-to-32"]
    elif case == "utf8proc-included-data":
        args = [converter, source, "--stage-dir", staged, "-DBUILD_SHARED_LIBS=OFF",
                "-DUTF8PROC_ENABLE_TESTING=OFF", "-DUTF8PROC_INSTALL=ON", "--omit-flag=-fPIC"]
    elif case == "libcbor-installed-directory":
        args = [converter, source, "--stage-dir", staged, "-DBUILD_SHARED_LIBS=OFF", "-DWITH_TESTS=OFF",
                "-DWITH_EXAMPLES=OFF", "-DSANITIZE=OFF", "-DCMAKE_C_STANDARD=17", "-DCMAKE_BUILD_TYPE=SwiftPM",
                "--omit-flag=-pedantic"]
    elif case == "double-conversion-installed":
        args = [converter, source, target, "--auto-headers", "--module-name", "double_conversion", "--link-library", "m@linux",
                "--stage-dir", staged, "-DBUILD_SHARED_LIBS=OFF", "-DBUILD_TESTING=OFF", "-DCMAKE_CXX_STANDARD=17",
                "-DCMAKE_CXX_EXTENSIONS=OFF", "-DCMAKE_BUILD_TYPE=SwiftPM"]
    elif case in {"tinyxml2-installed-cpp17", "tinyxml2-installed-cpp20"}:
        standard = "20" if case.endswith("20") else "17"
        args = [converter, source, "--stage-dir", staged, "-DBUILD_SHARED_LIBS=OFF", "-Dtinyxml2_BUILD_TESTING=OFF",
                "-DCMAKE_CXX_STANDARD=" + standard, "-DCMAKE_CXX_EXTENSIONS=OFF",
                "--omit-flag=-fvisibility=hidden", "--omit-flag=-fvisibility-inlines-hidden"]
    elif case == "lz4-installed-headers":
        args = [converter, source, "--cmake-source", "build/cmake", "--stage-dir", staged,
                "-DBUILD_SHARED_LIBS=OFF", "-DBUILD_STATIC_LIBS=ON", "-DLZ4_BUILD_CLI=OFF", "--omit-flag=-fPIC"]
    elif case == "cjson-installed-graph":
        args = [converter, source, "--stage-dir", staged, "-DCMAKE_POLICY_VERSION_MINIMUM=3.5",
                "-DBUILD_SHARED_LIBS=OFF", "-DENABLE_CJSON_TEST=OFF", "-DENABLE_CUSTOM_COMPILER_FLAGS=OFF",
                "-DENABLE_CJSON_UTILS=ON", "--omit-flag=-fvisibility=hidden"]
    elif case == "cjson-installed-headers":
        args = [converter, source, "--stage-dir", staged, "-DCMAKE_POLICY_VERSION_MINIMUM=3.5",
                "-DBUILD_SHARED_LIBS=OFF", "-DENABLE_CJSON_TEST=OFF", "-DENABLE_CUSTOM_COMPILER_FLAGS=OFF",
                "--omit-flag=-fvisibility=hidden"]
    elif case == "jansson-installed-headers":
        args = [converter, source, "--stage-dir", staged, "-DCMAKE_POLICY_VERSION_MINIMUM=3.5",
                "-DJANSSON_BUILD_DOCS=OFF", "-DJANSSON_WITHOUT_TESTS=ON", "-DJANSSON_BUILD_SHARED_LIBS=OFF",
                "-DJANSSON_EXAMPLES=OFF", "-DCMAKE_BUILD_TYPE=SwiftPM", "--omit-flag=-Wno-format-truncation",
                "--omit-flag=-fPIC", "--omit-standard-flags"]
    elif case == "cmark-installed-headers":
        args = [converter, source, target, "--stage-dir", staged, "-DBUILD_SHARED_LIBS=OFF", "-DBUILD_TESTING=OFF",
                "-DCMAKE_BUILD_TYPE=SwiftPM", "-DCMAKE_POLICY_VERSION_MINIMUM=3.5",
                "--omit-flag=-fPIC", "--omit-flag=-fvisibility=hidden", "--omit-standard-flags"]
    elif case == "libyaml-configure-trace":
        args = [converter, source, target, "--auto-configured-headers", "--stage-dir", staged,
                "-DBUILD_SHARED_LIBS=OFF", "-DBUILD_TESTING=OFF", "-DCMAKE_POLICY_VERSION_MINIMUM=3.5",
                "-DCMAKE_BUILD_TYPE=SwiftPM"]
    elif case == "libogg-configured-headers":
        args = [converter, source, target, "--auto-configured-headers", "--stage-dir", staged,
                "-DBUILD_SHARED_LIBS=OFF", "-DBUILD_TESTING=OFF", "-DCMAKE_BUILD_TYPE=SwiftPM"]
    elif case in {"libpng-configured-header-utility", "libpng-build-header-utility"}:
        args = [converter, source, target, "--module-name", "PNG", "--stage-dir", staged,
                "--export-header=png.h=png.h", "--export-header=pngconf.h=pngconf.h",
                "--export-header=pnglibconf.h=pnglibconf.h", "--generated-header=pnglibconf.h",
                "--prebuilt-header=png_genfiles=pnglibconf.h", "--system-zlib", "--omit-standard-flags",
                "-DPNG_SHARED=OFF", "-DPNG_STATIC=ON", "-DPNG_FRAMEWORK=OFF", "-DPNG_TESTS=OFF",
                "-DPNG_TOOLS=OFF", "-DPNG_HARDWARE_OPTIMIZATIONS=OFF", "-DCMAKE_BUILD_TYPE=SwiftPM",
                "-DCMAKE_POLICY_VERSION_MINIMUM=3.5", "-DAWK=OFF", "-DSKIP_INSTALL_ALL=ON"]
        if case == "libpng-build-header-utility":
            args = [arg for arg in args if arg not in ("-DAWK=OFF", "--generated-header=pnglibconf.h",
                                                       "--prebuilt-header=png_genfiles=pnglibconf.h")]
            args += ["--build-header=png_genfiles=pnglibconf.h", "--build-header=png_genfiles=pngprefix.h"]
    elif case in {"native-zlib", "libspng-native-zlib"}:
        args = [converter, source, "--stage-dir", staged]
        if case == "libspng-native-zlib":
            args += ["-DSPNG_SHARED=OFF", "-DBUILD_EXAMPLES=OFF"]
        if platform.system() == "Darwin":
            sdk = Path(run("/usr/bin/xcrun", "--sdk", "macosx", "--show-sdk-path",
                           stdout=subprocess.PIPE).stdout.strip())
            args += [f"-DZLIB_INCLUDE_DIR={sdk / 'usr/include'}",
                     f"-DZLIB_LIBRARY_RELEASE={sdk / 'usr/lib/libz.tbd'}"]
    elif case in PRIVATE_SOURCE_CASES:
        targets = ["SDK"] if case.endswith("-single") else []
        args = [converter, source, *targets, "--stage-dir", staged]
    elif case in {"fetched-system-includes", "fetched-multitarget-gmock"}:
        args = [converter, source, "--stage-dir", staged, "-DCMAKE_BUILD_TYPE=SwiftPM",
                "--omit-standard-flags", "--omit-flag=-Wundef", "--omit-flag=-Wno-error=dangling-else",
                "--omit-flag=-fexceptions", "--omit-flag=-Wno-missing-field-initializers",
                "--treat-fetched-system-includes-as-normal"]
    elif case == "multiple-targets-fetchcontent":
        args = [converter, source, "--fetchcontent-source", "tiny_vendor=vendor/tiny", "--stage-dir", staged]
    elif case == "nested-fetchcontent-source-subdir":
        args = [converter, source, "--stage-dir", staged, "--fetchcontent-source", "tiny_vendor=vendor/tiny"]
    elif case in {"fetchcontent-source-subdir", "normal-pinned-git-subdir"}:
        args = [converter, source, "--stage-dir", staged, "-DCMAKE_BUILD_TYPE=SwiftPM"]
    elif case == "configured-fetchcontent":
        args = [converter, source, "--stage-dir", staged, "-DCMAKE_POLICY_VERSION_MINIMUM=3.5",
                "-DCMAKE_BUILD_TYPE=SwiftPM", "--omit-flag=-fvisibility=hidden", "--omit-flag=-fPIC"]
    elif case in PUBLIC_CPP_FETCH_CASES:
        args = [converter, source, "--stage-dir", staged, "-DCMAKE_BUILD_TYPE=SwiftPM",
                f"-DCMAKE_CXX_STANDARD={case[-2:]}", "-DCMAKE_CXX_SCAN_FOR_MODULES=OFF",
                "--omit-flag=-fPIC"]
    elif case in {"automatic-fetchcontent", "normal-pinned-git"} or case in PUBLIC_FETCH_CASES:
        args = [converter, source, "--stage-dir", staged]
    elif case == "multiple-fetchcontent-cpp20":
        args = [converter, source, "--auto-fetchcontent", "--stage-dir", staged,
                "-DCMAKE_BUILD_TYPE=SwiftPM", "-DCMAKE_CXX_SCAN_FOR_MODULES=OFF", "--omit-flag=-fPIC"]
    elif case == "multiple-fetchcontent":
        args = [converter, source, "--auto-fetchcontent", "--stage-dir", staged,
                "-DCMAKE_POLICY_VERSION_MINIMUM=3.5", "-DCMAKE_BUILD_TYPE=SwiftPM",
                "--omit-flag=-fvisibility=hidden"]
    else:
        args = [converter, source, target, "--headers", "include", "--stage-dir", staged]
    if case == "build-header-utility":
        args += ["--build-header-utility", "generate_version"]
    if case == "configured-header-build-include":
        args += ["--generated-header=private/configured.h", "--prebuilt-header=generate-definitions=private/configured.h"]
    if case == "runtime-data":
        args += ["--resource", "data/presets/default.txt"]
    if case in MIXED_CASES:
        arch = platform.machine() if platform.system() == "Darwin" else "arm64"
        fixture = ROOT / "tests" / "fixtures" / "xcframework" / "remote-number.zip"
        expected = "1fd5dc5eb3cf077769f53435e12b4ee3faa2cabd6861c52ce2b238c98c7e3f4e"
        if hashlib.sha256(fixture.read_bytes()).hexdigest() != expected:
            raise RuntimeError("The bundled synthetic XCFramework fixture has changed")
        with ZipFile(fixture) as payload:
            payload.extractall(source / "Vendor")
        key = f"file:SwiftPMFetchContent/number_asset/macos-{arch}/libRemoteNumber.a"
        mapping = work / "binary-map.json"
        mapping.write_text(json.dumps({key: {
            "binaryTarget": {"path": "Vendor/RemoteNumber.xcframework"}
        }}))
        args += ["--auto-fetchcontent", "--package-map", mapping,
                 "--prebuilt-header", "generate-version=version/version.h",
                 f"-DCMAKE_OSX_ARCHITECTURES={arch}", "-DCMAKE_BUILD_TYPE=SwiftPM",
                 "-DCMAKE_POLICY_VERSION_MINIMUM=3.5", "-DENABLE_CUSTOM_COMPILER_FLAGS=OFF",
                 "--omit-flag=-fvisibility=hidden"]
    if case == "mixed-sdk-private-cpp":
        args += ["--private-interfaces", "-DEXAMPLE_SDK_PRIVATE_CPP=ON"]
    run(*args)
    if case in {"multiple-fetchcontent", "multiple-fetchcontent-cpp20", "automatic-fetchcontent",
                "configured-fetchcontent", "fetchcontent-source-subdir", "normal-pinned-git-subdir",
                "nested-fetchcontent-source-subdir"}:
        acquired_files = {file.relative_to(staged): file.read_bytes()
                          for file in staged.rglob("*") if file.is_file()}
    if case in MULTI_PRODUCT_CASES or case == "public-source-sdk":
        # Compare every staged file before SwiftPM produces build artifacts.
        def snapshot(directory):
            return {file.relative_to(directory): file.read_bytes()
                    for file in directory.rglob("*") if file.is_file()}
        expected = snapshot(staged)
        for mode, flags in (("narrow", ["--narrow-target-path"]),
                            ("explicit", ["--narrow-target-path", "--export-dependency-headers"])):
            alternate = work / (mode + "-staged")
            alternate_args = list(args)
            alternate_args[alternate_args.index("--stage-dir") + 1] = alternate
            run(*alternate_args, *flags)
            if snapshot(alternate) != expected:
                raise RuntimeError(f"Default PUBLIC header staging differs for {case}: {mode}")
            shutil.rmtree(alternate)
        print(f"PASS: {case} inferred PUBLIC header staging matches explicit staging", flush=True)
        print(f"PASS: {case} default staged layout matches explicit layout", flush=True)
    if case in PRIVATE_SOURCE_CASES:
        preview = run(converter, source, *targets, "--print-manifest", stdout=subprocess.PIPE)
        if preview.stdout != (staged / "Package.swift").read_text():
            raise RuntimeError("PRIVATE source SDK preview differs from staged manifest")
        print(f"PASS: {case} default scoped layout matches preview", flush=True)
    manifest = dump_manifest(staged)
    if case == "materialx-core-fileset":
        contents = (staged / "Package.swift").read_text()
        public = staged / "SwiftPMHeaders/MaterialXCore"
        names = ("Definition", "Document", "Element", "Exception", "Export", "Geom", "Interface",
                 "Library", "Look", "Material", "Node", "Property", "Traversal", "Types", "Unit",
                 "Util", "Value", "Variant", "Generated")
        headers = {f"MaterialXCore/{name}.h" for name in names}
        if ({p.relative_to(public).as_posix() for p in public.rglob("*") if p.is_file()} != headers or
                'publicHeadersPath: "SwiftPMHeaders/MaterialXCore"' not in contents or
                '.linkedLibrary("dl")' not in contents or
                (source / "source/MaterialXCore/Generated.h").exists()):
            raise RuntimeError("MaterialX public header file set differs")
        explicit = work / "explicit"
        manual = [converter, source, target, "--stage-dir", explicit, *args[5:],
                  "--generated-header", "source/MaterialXCore/Generated.h"]
        for header in sorted(headers):
            manual += ["--export-header", f"source/{header}={header}"]
        run(*manual)
        if ((explicit / "Package.swift").read_text().replace('name: "MaterialXCore",', 'name: "MaterialX",', 1) != contents or
                any((explicit / "SwiftPMHeaders/MaterialXCore" / header).read_bytes() != (public / header).read_bytes()
                    for header in headers)):
            raise RuntimeError("MaterialX explicit and inferred packages differ")
        shutil.rmtree(explicit)
        preview = [converter, source, target, "--print-manifest", *args[5:]]
        if run(*preview, stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("MaterialX preview differs")
        if original != {file.relative_to(source): hashlib.sha256(file.read_bytes()).hexdigest()
                        for file in source.rglob("*") if file.is_file()}:
            raise RuntimeError("MaterialX conversion modified original input")
        print("PASS: MaterialXCore public file set has exact source and configure-generated headers", flush=True)
    if case == "native-threads-deep":
        manifest = (staged / "Package.swift").read_text()
        for expected in ('.library(name: "WorkerC", targets: ["WorkerC"])',
                         'dependencies: ["WorkerA"]', 'dependencies: ["WorkerB"]'):
            if expected not in manifest:
                raise RuntimeError(f"Selected deep native Threads graph missing {expected}")
        if any(f'.library(name: "{name}"' in manifest for name in ("WorkerA", "WorkerB")) or manifest.count("linkerSettings: []") != 3:
            raise RuntimeError("Deep private source dependency exposed or artificial link introduced")
        if run(converter, source, target, "--auto-headers", "-DCMAKE_BUILD_TYPE=SwiftPM",
               "--print-manifest", stdout=subprocess.PIPE).stdout != manifest:
            raise RuntimeError("Deep native Threads selected preview differs")
        all_stage = work / "all/staged"
        all_stage.parent.mkdir()
        run(converter, source, "-DCMAKE_BUILD_TYPE=SwiftPM", "--stage-dir", all_stage)
        all_manifest = (all_stage / "Package.swift").read_text()
        for name in ("WorkerA", "WorkerB", "WorkerC"):
            if f'.library(name: "{name}", targets: ["{name}"])' not in all_manifest:
                raise RuntimeError(f"Deep automatic graph missing product {name}")
        for name in ("WorkerA", "WorkerB"):
            if all_manifest.count(f'dependencies: ["{name}_cmake2spm_impl"]') != 2:
                raise RuntimeError(f"Deep automatic graph missing scoped implementation edge {name}")
        if all_manifest.count("linkerSettings: []") != 5:
            raise RuntimeError("Deep automatic graph acquired unexpected link settings")
        if run(converter, source, "-DCMAKE_BUILD_TYPE=SwiftPM", "--print-manifest",
               stdout=subprocess.PIPE).stdout != all_manifest:
            raise RuntimeError("Deep native Threads automatic preview differs")
        bad = work / "bad-deep-site"
        shutil.copytree(source, bad)
        cmake = bad / "CMakeLists.txt"
        cmake.write_text(cmake.read_text().replace("target_link_libraries(WorkerC PRIVATE WorkerB)\n"
                                                    "target_link_libraries(WorkerC PRIVATE Threads::Threads)",
                                                    "target_link_libraries(WorkerC PRIVATE WorkerB Threads::Threads)"))
        output = work / "bad-deep-output"
        refused = subprocess.run([converter, bad, target, "--auto-headers", "-DCMAKE_BUILD_TYPE=SwiftPM", "--stage-dir", output],
                                 capture_output=True, text=True, timeout=180)
        if not refused.returncode or output.exists() or "Unsupported imported CMake dependency: Threads::Threads" not in refused.stderr:
            raise RuntimeError(f"Unproven deep native Threads source graph accepted: {refused.stderr}")
        print("PASS: deep native Threads graph preserves evaluated transitive private source dependencies")
    if case in {"native-threads-source-graph", "native-threads-nonleaf"}:
        manifest = (staged / "Package.swift").read_text()
        if ('.library(name: "WorkerA"' in manifest or '.library(name: "WorkerB", targets: ["WorkerB"])' not in manifest or
                'dependencies: ["WorkerA"]' not in manifest or manifest.count("linkerSettings: []") != 2 or
                (staged / "SwiftPMHeaders/WorkerA/module.modulemap").read_text() != "module WorkerA {}\n"):
            raise RuntimeError("Native Threads leaf was exposed or lost in the source graph")
        if run(converter, source, target, "--auto-headers", "-DCMAKE_BUILD_TYPE=SwiftPM",
               "--print-manifest", stdout=subprocess.PIPE).stdout != manifest:
            raise RuntimeError("Native Threads source-graph preview differs")
        all_stage = work / "all/staged"
        all_stage.parent.mkdir()
        run(converter, source, "-DCMAKE_BUILD_TYPE=SwiftPM", "--stage-dir", all_stage)
        all_manifest = (all_stage / "Package.swift").read_text()
        if ('.library(name: "WorkerA", targets: ["WorkerA"])' not in all_manifest or
                '.library(name: "WorkerB", targets: ["WorkerB"])' not in all_manifest or
                all_manifest.count('dependencies: ["WorkerA_cmake2spm_impl"]') != 2 or
                all_manifest.count("linkerSettings: []") != 3 or
                'path: "A"' not in all_manifest or 'path: "B"' not in all_manifest or
                'path: "SwiftPMPrivateProducts/WorkerA"' not in all_manifest or
                '.headerSearchPath("A/include")' in all_manifest or
                (all_stage / "A/SwiftPMHeaders/WorkerA/module.modulemap").read_text() != "module WorkerA_cmake2spm_impl {}\n"):
            raise RuntimeError("Native Threads all-products scoped source graph differs")
        for relative in ("A/SwiftPMPrivateHeaders/WorkerA/WorkerA.h", "B/SwiftPMPrivateHeaders/WorkerA/WorkerA.h",
                         "SwiftPMPrivateProducts/WorkerA/include/WorkerA.h"):
            if (all_stage / relative).read_bytes() != (source / "A/include/WorkerA.h").read_bytes():
                raise RuntimeError("Scoped native Threads header bytes differ")
        if run(converter, source, "-DCMAKE_BUILD_TYPE=SwiftPM", "--print-manifest",
               stdout=subprocess.PIPE).stdout != all_manifest:
            raise RuntimeError("Native Threads all-products preview differs")
        for label, modification in (
            ("inherited-usage", "target_compile_definitions(Threads::Threads INTERFACE THREADS_REQUIRED)"),
            ("shared-link-site", ""),
            ("unknown-leaf-link", "target_link_libraries(WorkerA PRIVATE dl)"),
        ):
            bad = work / label
            shutil.copytree(source, bad)
            cmake = bad / "CMakeLists.txt"
            if label == "shared-link-site":
                content = cmake.read_text().replace("target_link_libraries(WorkerB PRIVATE Threads::Threads)\n", "")
                cmake.write_text(content.replace("target_link_libraries(WorkerB PRIVATE WorkerA)",
                                                 "target_link_libraries(WorkerB PRIVATE WorkerA Threads::Threads)"))
            else:
                cmake.write_text(cmake.read_text() + "\n" + modification + "\n")
            output = work / (label + "-rejected")
            refused = subprocess.run([converter, bad, target, "--auto-headers", "-DCMAKE_BUILD_TYPE=SwiftPM", "--stage-dir", output],
                                      capture_output=True, text=True, timeout=180)
            if not refused.returncode or output.exists() or "Unsupported imported CMake dependency: Threads::Threads" not in refused.stderr:
                raise RuntimeError(f"Unproven native Threads source graph accepted: {label}: {refused.stderr}")
        print(f"PASS: {case} retained verified native Threads and private target-local header scopes")
    if case == "multiple-native-threads":
        manifest = (staged / "Package.swift").read_text()
        for value in ('.library(name: "WorkerA", targets: ["WorkerA"])',
                      '.library(name: "WorkerB", targets: ["WorkerB"])',
                      'publicHeadersPath: "A/include"', 'publicHeadersPath: "B/include"'):
            if value not in manifest:
                raise RuntimeError(f"Multiple independent native Threads products missing: {value}")
        if manifest.count("linkerSettings: []") != 2 or "Threads::Threads" in manifest:
            raise RuntimeError("Native empty Threads acquired an artificial link")
        if run(converter, source, "-DCMAKE_BUILD_TYPE=SwiftPM", "--print-manifest",
               stdout=subprocess.PIPE).stdout != manifest:
            raise RuntimeError("Multiple native Threads preview differs")
        explicit = work / "explicit"
        run(converter, source, "WorkerB", "WorkerA", "-DCMAKE_BUILD_TYPE=SwiftPM", "--stage-dir", explicit)
        if (explicit / "Package.swift").read_bytes() != (staged / "Package.swift").read_bytes():
            raise RuntimeError("Explicit independent Threads products differ from automatic discovery")
        subset = work / "subset"
        run(converter, source, "WorkerB", "--auto-headers", "-DCMAKE_BUILD_TYPE=SwiftPM", "--stage-dir", subset)
        subset_manifest = (subset / "Package.swift").read_text()
        if 'WorkerA' in subset_manifest or '.library(name: "WorkerB", targets: ["WorkerB"])' not in subset_manifest:
            raise RuntimeError("Unexpected product in selected native Threads subset")
        for label, modification, options in (
            ("preseed", "", ["-DCMAKE_HAVE_LIBC_PTHREAD:INTERNAL=1"]),
            ("inherited", 'target_compile_options(Threads::Threads INTERFACE -Wall)', []),
            ("unproven-link", 'target_link_libraries(WorkerB PRIVATE dl)', []),
            ("shared-link-site", '', []),
        ):
            bad = work / label
            shutil.copytree(source, bad)
            if label == "shared-link-site":
                cmake = bad / "CMakeLists.txt"
                cmake.write_text(cmake.read_text().replace("target_link_libraries(WorkerB PUBLIC Threads::Threads)",
                                                           "target_link_libraries(WorkerB PUBLIC Threads::Threads WorkerA)"))
            elif modification:
                cmake = bad / "CMakeLists.txt"
                cmake.write_text(cmake.read_text() + "\n" + modification + "\n")
            output = work / (label + "-rejected")
            refused = subprocess.run([converter, bad, "-DCMAKE_BUILD_TYPE=SwiftPM", *options, "--stage-dir", output],
                                      capture_output=True, text=True, timeout=180)
            if not refused.returncode or output.exists():
                raise RuntimeError(f"Unproven multi-product native Threads accepted: {label}")
        print("PASS: independent native PUBLIC and PRIVATE Threads products selected automatically, explicitly and by subset")
    if case in {"native-private-threads", "native-private-threads-subdir", "native-private-threads-links"}:
        manifest = (staged / "Package.swift").read_text()
        expected = ('linkerSettings: [.linkedLibrary("rt", .when(platforms: [.linux])), '
                    '.linkedLibrary("pthread", .when(platforms: [.linux]))]' if case == "native-private-threads-links"
                    else 'linkerSettings: []')
        if expected not in manifest or 'Threads::Threads' in manifest:
            raise RuntimeError("Empty PRIVATE native Threads dependency or explicit companion native links incorrectly translated")
        if case == "native-private-threads-subdir" and ('publicHeadersPath: "src/include"' not in manifest or
                                                      '"src/worker.cpp"' not in manifest):
            raise RuntimeError("Nested source directory for root-scoped Threads not preserved")
        if run(converter, source, "-DCMAKE_BUILD_TYPE=SwiftPM", "--print-manifest",
               stdout=subprocess.PIPE).stdout != manifest:
            raise RuntimeError("PRIVATE native Threads preview differs")
        for name, content in (("preseed", None), ("inherited", "\ntarget_compile_definitions(Threads::Threads INTERFACE SPECIAL_THREAD_DEFINE)\n")):
            bad = work / name
            shutil.copytree(source, bad)
            options = ["-DCMAKE_BUILD_TYPE=SwiftPM"]
            if content is None:
                options += ["-DCMAKE_HAVE_LIBC_PTHREAD:INTERNAL=1"]
            else:
                cmake = bad / "CMakeLists.txt"
                cmake.write_text(cmake.read_text() + content)
            output = work / (name + "-rejected")
            rejected = subprocess.run([converter, bad, *options, "--stage-dir", output],
                                      capture_output=True, text=True, timeout=180)
            if not rejected.returncode or output.exists() or "Unsupported imported CMake dependency: Threads::Threads" not in rejected.stderr:
                raise RuntimeError(f"Invalid PRIVATE native Threads accepted: {name}: {rejected.stderr}")
        if case == "native-private-threads-links":
            explicit = work / "explicit"
            run(converter, source, "ThreadedWorker", "--auto-headers", "-DCMAKE_BUILD_TYPE=SwiftPM", "--stage-dir", explicit)
            if (explicit / "Package.swift").read_text() != manifest:
                raise RuntimeError("Explicit and automatic native companion link conversion differ")
            for name, addition in (("duplicate-rt", "target_link_libraries(ThreadedWorker PRIVATE -lrt)"),
                                   ("unknown-link", "target_link_libraries(ThreadedWorker PRIVATE dl)")):
                bad = work / name
                shutil.copytree(source, bad)
                cmake = bad / "CMakeLists.txt"
                cmake.write_text(cmake.read_text() + "\n" + addition + "\n")
                output = work / (name + "-rejected")
                rejected = subprocess.run([converter, bad, "-DCMAKE_BUILD_TYPE=SwiftPM", "--stage-dir", output],
                                          capture_output=True, text=True, timeout=180)
                if not rejected.returncode or output.exists() or "Unsupported imported CMake dependency: Threads::Threads" not in rejected.stderr:
                    raise RuntimeError(f"Unproven companion native link accepted: {name}: {rejected.stderr}")
            print("PASS: verified explicit native realtime and pthread links remain alongside empty Threads import")
        if case == "native-private-threads-subdir":
            bad = work / "child-scope"
            shutil.copytree(source, bad)
            top, child = bad / "CMakeLists.txt", bad / "src/CMakeLists.txt"
            top.write_text(top.read_text().replace("find_package(Threads REQUIRED)\n", "", 1))
            child.write_text("find_package(Threads REQUIRED)\n" + child.read_text())
            output = work / "child-scope-rejected"
            rejected = subprocess.run([converter, bad, "-DCMAKE_BUILD_TYPE=SwiftPM", "--stage-dir", output],
                                      capture_output=True, text=True, timeout=180)
            if not rejected.returncode or output.exists() or "Unsupported imported CMake dependency: Threads::Threads" not in rejected.stderr:
                raise RuntimeError("Unproven non-root Threads lookup accepted")
        print("PASS: verified empty native PRIVATE Threads link and rejected nonempty or unproven usage", flush=True)
    if case == "spdlog-native-threads":
        manifest = (staged / "Package.swift").read_text()
        for setting in ('publicHeadersPath: "include"', '.define("SPDLOG_COMPILED_LIB")',
                        '.define("SPDLOG_FWRITE_UNLOCKED")', 'linkerSettings: []', 'cxxLanguageStandard: .cxx17'):
            if setting not in manifest:
                raise RuntimeError(f"Unexpected spdlog native Threads conversion: {setting}")
        if '"Threads::Threads"' in manifest or '.linkedLibrary("pthread")' in manifest:
            raise RuntimeError("Empty native Threads target acquired an artificial link input")
        if run(converter, source, *spdlog_options, "--print-manifest", stdout=subprocess.PIPE).stdout != manifest:
            raise RuntimeError("spdlog preview differs")
        for label, input_source, options in (
            ("preseed", source, spdlog_options + ["-DCMAKE_HAVE_LIBC_PTHREAD:INTERNAL=1"]),
        ):
            output = work / (label + "-rejected")
            rejected = subprocess.run([converter, input_source, *options, "--stage-dir", output],
                                      capture_output=True, text=True, timeout=180)
            if not rejected.returncode or output.exists() or "Unsupported imported CMake dependency: Threads::Threads" not in rejected.stderr:
                raise RuntimeError(f"Unverified Threads probe accepted: {label}: {rejected.stderr}")
        modified = work / "modified"
        shutil.copytree(source, modified)
        cmake = modified / "CMakeLists.txt"
        cmake.write_text(cmake.read_text() + "\ntarget_compile_definitions(Threads::Threads INTERFACE SPECIAL_THREAD_DEFINE)\n")
        output = work / "extra-usage-rejected"
        rejected = subprocess.run([converter, modified, *spdlog_options, "--stage-dir", output],
                                  capture_output=True, text=True, timeout=180)
        if not rejected.returncode or output.exists() or "Unsupported imported CMake dependency: Threads::Threads" not in rejected.stderr:
            raise RuntimeError("Nonempty Threads usage requirements accepted")
        if original != {file.relative_to(source): hashlib.sha256(file.read_bytes()).hexdigest()
                        for file in source.rglob("*") if file.is_file()}:
            raise RuntimeError("spdlog original source changed")
        print("PASS: pinned spdlog verified empty native Threads link and rejected unproven usage", flush=True)
    if case in {"libuv-linux-links", "libuv-module-header"}:
        manifest = (staged / "Package.swift").read_text()
        for setting in ('.linkedLibrary("pthread", .when(platforms: [.linux]))',
                        '.linkedLibrary("rt", .when(platforms: [.linux]))',
                        '.linkedLibrary("dl")', '.linkedLibrary("m")',
                        '.unsafeFlags(["-fvisibility=hidden", "-fno-strict-aliasing"])'):
            if setting not in manifest:
                raise RuntimeError(f"libuv evaluated link or compile setting absent: {setting}")
        full_tree = case == "libuv-module-header"
        public = staged / ("include" if full_tree else "SwiftPMHeaders/uv_a")
        expected = set(uv_headers) | ({"module.modulemap"} if full_tree else set())
        if {file.relative_to(public).as_posix() for file in public.rglob("*") if file.is_file()} != expected:
            raise RuntimeError("libuv Linux public header set differs")
        if full_tree:
            modulemap = 'module uv_a {\n  header "uv.h"\n  export *\n}\n'
            if (public / "module.modulemap").read_text() != modulemap or 'publicHeadersPath: "include"' not in manifest:
                raise RuntimeError("libuv explicit module did not preserve original public header directory")
            explicit = work / "explicit-entry"
            run(converter, source, target, *explicit_uv_options, "--omit-standard-flags", "--stage-dir", explicit)
            def digest_tree(root):
                return {file.relative_to(root): hashlib.sha256(file.read_bytes()).hexdigest()
                        for file in root.rglob("*") if file.is_file()}
            if digest_tree(explicit) != digest_tree(staged):
                raise RuntimeError("Explicit and automatic libuv module entry differ")
            targetless = work / "targetless/staged"
            targetless.parent.mkdir()
            run(converter, source, *uv_options, "--omit-standard-flags", "--stage-dir", targetless)
            automatic_manifest = (targetless / "Package.swift").read_text()
            named_files, discovered_files = digest_tree(staged), digest_tree(targetless)
            named_files.pop(Path("Package.swift"))
            discovered_files.pop(Path("Package.swift"))
            if (named_files != discovered_files or
                    automatic_manifest != manifest.replace('name: "uv_a",\n    products:', 'name: "libuv",\n    products:', 1)):
                raise RuntimeError("Targetless libuv conversion differs beyond the package name")
            if run(converter, source, *uv_options, "--omit-standard-flags", "--print-manifest",
                   stdout=subprocess.PIPE).stdout != automatic_manifest:
                raise RuntimeError("Targetless libuv module entry preview differs")
            for label, options, expected_error in (
                    ("multiple-products", ["-DLIBUV_BUILD_SHARED=ON" if option == "-DLIBUV_BUILD_SHARED=OFF" else option
                                           for option in uv_options], "exactly one project-owned static library"),
                    ("without-module-mode", uv_options[:-1], "--preserve-compiler-flag requires"),
                    ("manual-directory", uv_options + ["--headers", "include"], "Module entry header options require"),
            ):
                output = work / (label + "-targetless-rejected")
                rejected = subprocess.run([converter, source, *options, "--omit-standard-flags", "--stage-dir", output],
                                          capture_output=True, text=True, timeout=180)
                if not rejected.returncode or output.exists() or expected_error not in rejected.stderr:
                    raise RuntimeError(f"Invalid targetless module selection: {label}: {rejected.stderr}")
            print("PASS: targetless libuv selected exactly one static product and matched named conversion", flush=True)
            if run(converter, source, target, *explicit_uv_options, "--omit-standard-flags", "--print-manifest",
                   stdout=subprocess.PIPE).stdout != manifest:
                raise RuntimeError("Explicit libuv module entry preview differs")
            for label, options in (
                ("missing", explicit_uv_options[:-1] + ["missing.h"]),
                ("traversal", explicit_uv_options[:-1] + ["../uv.h"]),
                ("wrong-case", explicit_uv_options[:-1] + ["UV.H"]),
                ("duplicate", explicit_uv_options + ["--module-header", "uv.h"]),
                ("export-conflict", explicit_uv_options + ["--export-header", "include/uv.h"]),
                ("conflicting-modes", uv_options + ["--module-header", "uv.h"]),
                ("auto-export-conflict", uv_options + ["--export-header", "include/uv.h"]),
            ):
                output = work / (label + "-rejected")
                rejected = subprocess.run([converter, source, target, *options, "--omit-standard-flags", "--stage-dir", output],
                                          capture_output=True, text=True, timeout=180)
                if not rejected.returncode or output.exists():
                    raise RuntimeError(f"Invalid module header accepted or partial output: {label}")
            bad = work / "existing-map"
            shutil.copytree(source, bad)
            existing = bad / "include/module.modulemap"
            existing.write_text("module Existing {}\n")
            output = work / "existing-map-rejected"
            for label, options in (("explicit", explicit_uv_options), ("auto", uv_options)):
                output = work / ("existing-map-rejected-" + label)
                rejected = subprocess.run([converter, bad, target, *options, "--omit-standard-flags", "--stage-dir", output],
                                          capture_output=True, text=True, timeout=180)
                if not rejected.returncode or output.exists() or existing.read_text() != "module Existing {}\n":
                    raise RuntimeError("Existing module map was replaced")
            for label, path in (("extra-root", "include/extra.h"), ("unreachable", "include/uv/extra.h")):
                bad = work / label
                shutil.copytree(source, bad)
                (bad / path).write_text("int separate_api(void);\n")
                output = work / (label + "-rejected")
                rejected = subprocess.run([converter, bad, target, *uv_options, "--omit-standard-flags", "--stage-dir", output],
                                          capture_output=True, text=True, timeout=180)
                if not rejected.returncode or output.exists() or "--auto-module-header could not prove" not in rejected.stderr:
                    raise RuntimeError(f"Unproven automatic module entry accepted: {label}: {rejected.stderr}")
            plain = work / "plain-directory"
            run(converter, source, target, *uv_options[:-1], "--auto-headers", "--omit-standard-flags", "--stage-dir", plain)
            if (plain / "include/module.modulemap").exists() or (plain / "Package.swift").read_text() != manifest:
                raise RuntimeError("Explicit option unexpectedly changed default conversion")
            print("PASS: inferred and explicit libuv Clang module entry match; all original headers preserved; invalid inputs rejected", flush=True)
        for name in uv_headers:
            if (public / name).read_bytes() != (source / "include" / name).read_bytes():
                raise RuntimeError("libuv public header bytes differ")
        if run(converter, source, target, *uv_options, "--omit-standard-flags", "--print-manifest",
               stdout=subprocess.PIPE).stdout != manifest:
            raise RuntimeError("libuv preview differs")
        if original != {file.relative_to(source): hashlib.sha256(file.read_bytes()).hexdigest()
                        for file in source.rglob("*") if file.is_file()}:
            raise RuntimeError("libuv original source changed")
        print("PASS: pinned libuv native Linux direct pthread/rt and preserved compiler flags verified", flush=True)
    if case in {"libxml2-namespaced-headers", "libxml2-automatic-headers", "libxml2-native-threads"}:
        public = staged / "SwiftPMHeaders/LibXml2/libxml"
        expected = {header.name for header in xml_headers} | {"xmlversion.h"}
        if {header.name for header in public.iterdir()} != expected:
            raise RuntimeError("libxml2 namespaced public header set differs")
        if (public / "xmlversion.h").read_bytes() != (staged / "libxml/xmlversion.h").read_bytes() or not (staged / "config.h").is_file():
            raise RuntimeError("libxml2 generated header staging differs")
        for header in xml_headers:
            if (public / header.name).read_bytes() != header.read_bytes():
                raise RuntimeError("libxml2 installed header differs from upstream")
        manifest = (staged / "Package.swift").read_text()
        if case == "libxml2-native-threads":
            if 'linkerSettings: [.linkedLibrary("m")]' not in manifest or 'Threads::Threads' in manifest:
                raise RuntimeError("libxml2 native math/Threads linkage not preserved")
            if run(converter, source, target, *xml_options, "--omit-standard-flags", "--print-manifest",
                   stdout=subprocess.PIPE).stdout != manifest:
                raise RuntimeError("libxml2 threaded preview differs")
            bad = work / "thread-compile-options"
            shutil.copytree(source, bad)
            script = bad / "CMakeLists.txt"
            script.write_text(script.read_text() + "\ntarget_compile_options(Threads::Threads INTERFACE -Wall)\n")
            output = work / "thread-compile-options-rejected"
            rejected = subprocess.run([converter, bad, target, *xml_options, "--omit-standard-flags", "--stage-dir", output],
                                      capture_output=True, text=True, timeout=180)
            if not rejected.returncode or output.exists() or "Unsupported imported CMake dependency: Threads::Threads" not in rejected.stderr:
                raise RuntimeError("Inherited thread compiler option was not rejected")
            print("PASS: pinned libxml2 native Threads plus verified math link; inherited options rejected", flush=True)
            auto_thread_options = xml_options[:9] + ["--omit-standard-flags"]
            auto_stage = work / "automatic/staged"
            auto_stage.parent.mkdir()
            run(converter, source, *auto_thread_options, "--stage-dir", auto_stage)
            auto_manifest = (auto_stage / "Package.swift").read_text()
            if auto_manifest != manifest.replace('name: "LibXml2",\n    products:', 'name: "libxml2",\n    products:', 1):
                raise RuntimeError("Native Threads automatic and explicit libxml2 manifest differ")
            def tree_digest(directory):
                return {file.relative_to(directory): hashlib.sha256(file.read_bytes()).hexdigest()
                        for file in directory.rglob("*") if file.is_file()}
            named_files, auto_files = tree_digest(staged), tree_digest(auto_stage)
            named_files.pop(Path("Package.swift"))
            auto_files.pop(Path("Package.swift"))
            if named_files != auto_files:
                raise RuntimeError("Native Threads automatic and explicit generated libxml2 files differ")
            if run(converter, source, *auto_thread_options, "--print-manifest",
                   stdout=subprocess.PIPE).stdout != auto_manifest:
                raise RuntimeError("Native Threads automatic preview differs")
            for label, command, options in (
                ("extra-output", 'file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/unproven.h" "#define EXTRA 1")', []),
                ("wrong-namespace", 'install(FILES include/libxml/tree.h DESTINATION include/other)', []),
                ("duplicate-threads", 'find_package(Threads REQUIRED)', []),
                ("thread-required-other", 'list(APPEND CMAKE_REQUIRED_LIBRARIES Other)', []),
                ("preseed", "", ["-DCMAKE_HAVE_LIBC_PTHREAD:INTERNAL=1"]),
            ):
                modified = work / label
                shutil.copytree(source, modified)
                script = modified / "CMakeLists.txt"
                if command:
                    script.write_text(script.read_text() + "\n" + command + "\n")
                output = work / (label + "-auto-rejected")
                refused = subprocess.run([converter, modified, *auto_thread_options, *options, "--stage-dir", output],
                                         text=True, capture_output=True, timeout=180)
                if not refused.returncode or output.exists():
                    raise RuntimeError(f"Unproven native Threads/configure namespace accepted: {label}")
            print("PASS: native Threads libxml2 automatic installed namespace, generated headers and explicit output match", flush=True)
        if case == "libxml2-automatic-headers":
            if run(converter, source, *auto_xml_options, "--print-manifest", stdout=subprocess.PIPE).stdout != manifest:
                raise RuntimeError("libxml2 automatic preview differs")
            explicit = work / "explicit"
            run(converter, source, target, *xml_options, "--omit-standard-flags", "--stage-dir", explicit)
            if (explicit / "Package.swift").read_text().replace('name: "LibXml2",\n    products:', 'name: "libxml2",\n    products:', 1) != manifest:
                raise RuntimeError("libxml2 automatic and explicit manifests differ")
            for relative in [f"SwiftPMHeaders/LibXml2/libxml/{name}" for name in expected] + ["config.h", "libxml/xmlversion.h"]:
                if (explicit / relative).read_bytes() != (staged / relative).read_bytes():
                    raise RuntimeError("libxml2 automatic and explicit headers differ")
            for name in ("xml2-config", "libxml-2.0.pc", "libxml2-config.cmake", "libxml2-config-version.cmake",
                         "CPackConfig.cmake", "CPackSourceConfig.cmake"):
                if (staged / name).exists():
                    raise RuntimeError("libxml2 generated packaging metadata leaked into package")
            for label, command in (
                ("extra-output", 'file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/unproven.h" "#define EXTRA 1")'),
                ("wrong-namespace", 'install(FILES include/libxml/tree.h DESTINATION include/other)'),
            ):
                bad = work / label
                shutil.copytree(source, bad)
                script = bad / "CMakeLists.txt"
                script.write_text(script.read_text() + "\n" + command + "\n")
                output = work / (label + "-rejected")
                refused = subprocess.run([converter, bad, *auto_xml_options, "--stage-dir", output],
                                         text=True, capture_output=True, timeout=180)
                if not refused.returncode or output.exists():
                    raise RuntimeError(f"Unproven libxml2 namespace or configure output accepted: {label}")
            print("PASS: pinned libxml2 automatic installed namespace and configured headers verified", flush=True)
        elif run(converter, source, target, *xml_options, "--omit-standard-flags", "--print-manifest",
                 stdout=subprocess.PIPE).stdout != manifest:
            raise RuntimeError("libxml2 preview differs")
        rejected = subprocess.run([converter, source, target, *xml_options, "--print-manifest"],
                                  text=True, capture_output=True, timeout=180)
        if rejected.returncode == 0 or "Unmapped compiler flags" not in rejected.stderr:
            raise RuntimeError("unrequested libxml2 diagnostic omission was accepted")
        if original != {file.relative_to(source): hashlib.sha256(file.read_bytes()).hexdigest()
                        for file in source.rglob("*") if file.is_file()}:
            raise RuntimeError("libxml2 original project changed")
        print(f"PASS: {case} headers and diagnostic filtering verified", flush=True)
    if case in {"cares-diagnostics", "cares-automatic-headers"}:
        public = staged / "SwiftPMHeaders/c_ares"
        expected = {"ares.h", "ares_nameser.h", "ares_dns.h", "ares_dns_record.h", "ares_version.h", "ares_build.h"}
        if {file.name for file in public.iterdir()} != expected:
            raise RuntimeError("c-ares public header set differs")
        if (public / "ares_build.h").read_bytes() != (staged / "ares_build.h").read_bytes() or not (staged / "ares_config.h").is_file():
            raise RuntimeError("c-ares configured headers differ")
        for name in expected - {"ares_build.h"}:
            if (public / name).read_bytes() != (source / "include" / name).read_bytes():
                raise RuntimeError("c-ares public header differs from upstream")
        manifest = (staged / "Package.swift").read_text()
        if case == "cares-automatic-headers":
            if run(converter, source, *automatic_options, "--print-manifest", stdout=subprocess.PIPE).stdout != manifest:
                raise RuntimeError("c-ares automatic preview differs")
            explicit = work / "explicit"
            run(converter, source, target, *cares_options, "--omit-standard-flags", "--stage-dir", explicit)
            if (explicit / "Package.swift").read_text().replace('name: "c_ares",\n    products:', 'name: "c-ares",\n    products:', 1) != manifest:
                raise RuntimeError("c-ares explicit and automatic manifests differ")
            for header in expected:
                rel = Path("SwiftPMHeaders/c_ares") / header
                if (explicit / rel).read_bytes() != (staged / rel).read_bytes():
                    raise RuntimeError("c-ares automatic and explicit public headers differ")
            for file in ("ares_build.h", "ares_config.h"):
                if (explicit / file).read_bytes() != (staged / file).read_bytes():
                    raise RuntimeError("c-ares automatic and explicit generated headers differ")
            for file in ("c-ares-config.cmake", "c-ares-config-version.cmake", "CPackConfig.cmake",
                         "CPackSourceConfig.cmake", "libcares.pc", "src/lib/Makefile.inc.cmake"):
                if (staged / file).exists():
                    raise RuntimeError("c-ares configure metadata leaked into package")
            bad = work / "module-write"
            shutil.copytree(source, bad)
            script = bad / "cmake/EnableWarnings.cmake"
            script.write_text(script.read_text() + '\nfile(WRITE "${PROJECT_BINARY_DIR}/unexpected.cmake" "# extra")\n')
            output = work / "module-write-rejected"
            refused = subprocess.run([converter, bad, *automatic_options, "--stage-dir", output],
                                     text=True, capture_output=True, timeout=180)
            if not refused.returncode or output.exists():
                raise RuntimeError("Unproven configure-module write accepted")
            print("PASS: pinned c-ares targetless automatic headers and source-list evidence; unknown module write rejected", flush=True)
        elif run(converter, source, target, *cares_options, "--omit-standard-flags", "--print-manifest",
                 stdout=subprocess.PIPE).stdout != manifest:
            raise RuntimeError("c-ares preview differs")
        rejected = subprocess.run([converter, source, target, *cares_options, "--print-manifest"],
                                  text=True, capture_output=True, timeout=180)
        if rejected.returncode == 0 or "Unmapped compiler flags" not in rejected.stderr:
            raise RuntimeError("unrequested c-ares warning omission was accepted")
        if original != {file.relative_to(source): hashlib.sha256(file.read_bytes()).hexdigest()
                        for file in source.rglob("*") if file.is_file()}:
            raise RuntimeError("c-ares original project changed")
        print(f"PASS: pinned {case} headers and opt-in diagnostic filtering verified", flush=True)
    if case == "libdeflate-diagnostics":
        manifest = (staged / "Package.swift").read_text()
        header = staged / "SwiftPMHeaders/libdeflate_static/libdeflate.h"
        if header.read_bytes() != (source / "libdeflate.h").read_bytes():
            raise RuntimeError("libdeflate public header differs")
        if run(converter, source, *deflate_options, "--omit-standard-flags",
               "--print-manifest", stdout=subprocess.PIPE).stdout != manifest:
            raise RuntimeError("libdeflate automatic preview differs")
        rejected = subprocess.run([converter, source, *deflate_options, "--print-manifest"],
                                  text=True, capture_output=True, timeout=180)
        if rejected.returncode == 0 or "Unmapped compiler flags" not in rejected.stderr:
            raise RuntimeError("unrequested libdeflate warning omission was accepted")
        if original != {file.relative_to(source): hashlib.sha256(file.read_bytes()).hexdigest()
                        for file in source.rglob("*") if file.is_file()}:
            raise RuntimeError("libdeflate original project changed")
        print("PASS: pinned libdeflate automatic conversion omits only opt-in diagnostic flags", flush=True)
    if case in {"libjpeg-turbo-configured-headers", "libjpeg-turbo-public-prelude"}:
        manifest = (staged / "Package.swift").read_text()
        public = staged / "SwiftPMHeaders/jpeg_static"
        expected_headers = {"jconfig.h", "jerror.h", "jmorecfg.h", "jpeglib.h"}
        if case == "libjpeg-turbo-public-prelude":
            expected_headers |= {"_cmake2spm_public.h", "module.modulemap"}
            umbrella = (public / "_cmake2spm_public.h").read_text()
            if not umbrella.startswith("#pragma once\n#include <stddef.h>\n#include <stdio.h>\n"):
                raise RuntimeError("C standard header prelude missing or reordered")
        if {file.name for file in public.iterdir()} != expected_headers:
            raise RuntimeError("libjpeg-turbo public header set differs")
        for header in ("jconfig.h", "jconfigint.h", "jversion.h"):
            if not (staged / header).is_file() or (source / header).exists():
                raise RuntimeError(f"Generated header not correctly staged: {header}")
        if (public / "jconfig.h").read_bytes() != (staged / "jconfig.h").read_bytes():
            raise RuntimeError("Public libjpeg-turbo config differs from compile input")
        explicit = work / "explicit"
        run(converter, source, target, "--module-name", "jpeg_static",
            "--generated-header", "jconfig.h", "--generated-header", "jconfigint.h",
            "--generated-header", "jversion.h", "--export-header", "src/jpeglib.h",
            "--export-header", "src/jmorecfg.h", "--export-header", "src/jerror.h",
            "--export-header", "jconfig.h", *jpeg_options, "--stage-dir", explicit)
        def tree(root):
            return {file.relative_to(root): hashlib.sha256(file.read_bytes()).hexdigest()
                    for file in root.rglob("*") if file.is_file()}
        # The named conversion uses the requested module as the package
        # display name, whereas automatic discovery retains the CMake project.
        # Compare every file and the manifest apart from that exact field.
        explicit_files, automatic_files = tree(explicit), tree(staged)
        explicit_files.pop(Path("Package.swift"))
        automatic_files.pop(Path("Package.swift"))
        explicit_manifest = (explicit / "Package.swift").read_text()
        if (explicit_files != automatic_files or
                explicit_manifest.replace('name: "jpeg_static",\n    products:', 'name: "libjpeg-turbo",\n    products:', 1) != manifest):
            raise RuntimeError("libjpeg-turbo explicit and automatic staging differ")
        if run(converter, source, *jpeg_options, "--print-manifest", stdout=subprocess.PIPE).stdout != manifest:
            raise RuntimeError("libjpeg-turbo automatic preview differs")
        for label, relative, command in (
            ("unknown-header", "CMakeLists.txt", 'file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/unlisted.h" "/* unproven */")'),
            ("duplicate", "CMakeLists.txt", "configure_file(src/jconfigint.h.in jconfigint.h)"),
            ("opaque", "cmakescripts/BuildPackages.cmake", 'file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/pkgscripts/extra.h" "/* unknown */")'),
            ("metadata-elsewhere", "cmakescripts/BuildPackages.cmake", "configure_file(release/makerpm.in other/makerpm)"),
        ):
            bad = work / label
            shutil.copytree(source, bad)
            script = bad / relative
            script.write_text(script.read_text() + "\n" + command + "\n")
            output = work / (label + "-rejected")
            rejected = subprocess.run([converter, bad, *jpeg_options, "--stage-dir", output],
                                      capture_output=True, text=True, timeout=180)
            if not rejected.returncode or output.exists():
                raise RuntimeError(f"Unproven libjpeg-turbo configure output accepted: {label}")
        if tree(source) != original:
            raise RuntimeError("libjpeg-turbo original project changed")
        if case == "libjpeg-turbo-public-prelude":
            for label, extra in (
                ("unsafe", ["--public-header-prelude", "../stdio.h"]),
                ("duplicate-prelude", ["--public-header-prelude", "stdio.h"]),
                ("broad-headers", ["--headers", "src"]),
            ):
                output = work / (label + "-rejected")
                rejected = subprocess.run([converter, source, *jpeg_options, *extra, "--stage-dir", output],
                                          capture_output=True, text=True, timeout=180)
                if not rejected.returncode or output.exists():
                    raise RuntimeError(f"Unproven public header prelude accepted: {label}")
        print("PASS: pinned libjpeg-turbo public/private configured headers inferred; packaging metadata and rejected mutations verified", flush=True)
    if case == "expat-installed-local-flags":
        manifest = (staged / "Package.swift").read_text()
        public = staged / "SwiftPMHeaders/expat"
        if {file.name for file in public.iterdir()} != {"expat.h", "expat_external.h", "expat_config.h", "module.modulemap"}:
            raise RuntimeError("Unexpected Expat public header set")
        if (public / "module.modulemap").read_text() != 'module expat {\n  header "expat.h"\n  header "expat_config.h"\n  header "expat_external.h"\n  export *\n}\n':
            raise RuntimeError("Expat incomplete implicit umbrella was not replaced")
        if (public / "expat_config.h").read_bytes() != (staged / "expat_config.h").read_bytes():
            raise RuntimeError("Expat generated public header differs from compile input")
        if '.unsafeFlags(["-fno-strict-aliasing", "-fvisibility=hidden"])' not in manifest:
            raise RuntimeError("Original Expat compiler flags changed")
        explicit = work / "explicit"
        run(converter, source, target, "--generated-header", "expat_config.h",
            "--export-header", "lib/expat.h", "--export-header", "lib/expat_external.h",
            "--export-header", "expat_config.h", *expat_options, "--stage-dir", explicit)
        def tree(root):
            return {file.relative_to(root): hashlib.sha256(file.read_bytes()).hexdigest()
                    for file in root.rglob("*") if file.is_file()}
        if tree(explicit) != tree(staged):
            raise RuntimeError("Expat inferred and explicit staged packages differ")
        if run(converter, source, target, "--auto-headers", *expat_options,
               "--print-manifest", stdout=subprocess.PIPE).stdout != manifest:
            raise RuntimeError("Expat automatic header preview differs")
        for label, command in (
            ("unexpected", 'file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/unknown.h" "/* unproven */")'),
            ("doc-mutated", 'file(APPEND "${CMAKE_CURRENT_BINARY_DIR}/changelog" "# changed")'),
            ("duplicate", 'install(FILES lib/expat.h DESTINATION include)'),
            ("different-destination", 'install(FILES lib/expat.h DESTINATION include/other)'),
        ):
            bad = work / label
            shutil.copytree(source, bad)
            script = bad / "CMakeLists.txt"
            script.write_text(script.read_text() + "\n" + command + "\n")
            output = work / (label + "-rejected")
            rejected = subprocess.run([converter, bad, target, "--auto-headers", *expat_options,
                                       "--stage-dir", output], text=True, capture_output=True, timeout=180)
            if not rejected.returncode or output.exists():
                raise RuntimeError(f"Unproven Expat installation accepted: {label}")
        if tree(source) != original:
            raise RuntimeError("Expat conversion modified the original project")
        print("PASS: pinned Expat installed source/configured headers and exact native metadata inferred; negative controls rejected", flush=True)
    if case == "local-compiler-flags":
        manifest = (staged / "Package.swift").read_text()
        if '.unsafeFlags(["-fno-strict-aliasing", "-fvisibility=hidden"])' not in manifest:
            raise RuntimeError("Evaluated compiler flags were not preserved in order")
        base = [converter, source, "LocalFlags", "--headers", "include"]
        options = ["--preserve-compiler-flag=-fno-strict-aliasing",
                   "--preserve-compiler-flag=-fvisibility=hidden"]
        if run(*base, *options, "--print-manifest", stdout=subprocess.PIPE).stdout != manifest:
            raise RuntimeError("Local compiler flag preview differs")
        for label, flag_options in (
            ("default", []),
            ("unrequested", ["--preserve-compiler-flag=-fno-strict-aliasing"]),
            ("unsupported", ["--preserve-compiler-flag=-I/tmp"]),
            ("contradictory-omit", [*options, "--omit-flag=-fno-strict-aliasing"]),
        ):
            output = work / (label + "-rejected")
            rejected = subprocess.run([*base, *flag_options, "--stage-dir", output], text=True,
                                      capture_output=True, timeout=180)
            if not rejected.returncode or output.exists():
                raise RuntimeError(f"Unproven local compiler flag configuration accepted: {label}")
        dependent = work / "dependent-input"
        shutil.copytree(source, dependent)
        (dependent / "dependency.c").write_text("int dependency(void) { return 0; }\n")
        cmake_file = dependent / "CMakeLists.txt"
        cmake_file.write_text(cmake_file.read_text() +
                              "\nadd_library(Dependency STATIC dependency.c)\n"
                              "target_link_libraries(LocalFlags PRIVATE Dependency)\n")
        output = work / "dependent-rejected"
        rejected = subprocess.run([converter, dependent, "LocalFlags", "--headers", "include",
                                   *options, "--stage-dir", output], text=True, capture_output=True, timeout=180)
        if not rejected.returncode or output.exists():
            raise RuntimeError("Compiler flag preservation accepted a source dependency graph")
        print("PASS: preserved compiler flags remain opt-in, ordered and fail closed", flush=True)
    if case in {"split-installed-directories", "split-installed-package-metadata", "configured-source-list", "unused-threads-probe"}:
        manifest = (staged / "Package.swift").read_bytes()
        public = staged / "SwiftPMHeaders/SplitDirectoryHeaders"
        if ({p.name for p in public.iterdir()} != {"api.h", "api_config.h"} or
                (public / "api.h").read_bytes() != (source / "include/api.h").read_bytes() or
                (public / "api_config.h").read_bytes() != (staged / "api_config.h").read_bytes() or
                (staged / "private_config.h").read_text() != "#pragma once\n#define PRIVATE_VALUE 2\n" or
                (source / "api_config.h").exists() or (source / "private_config.h").exists()):
            raise RuntimeError("Split installed-directory public and private header set differs")
        explicit = work / "explicit"
        run(converter, source, "SplitDirectoryHeaders", "--generated-header", "api_config.h",
            "--generated-header", "private_config.h", "--export-header", "include/api.h",
            "--export-header", "api_config.h", "--stage-dir", explicit)
        inferred_named = work / "named"
        run(converter, source, "SplitDirectoryHeaders", "--auto-headers", "--stage-dir", inferred_named)
        for candidate in (explicit, inferred_named):
            if (candidate / "Package.swift").read_bytes() != manifest or any(
                    (candidate / rel).read_bytes() != (staged / rel).read_bytes() for rel in
                    ("api_config.h", "private_config.h", "SwiftPMHeaders/SplitDirectoryHeaders/api.h",
                     "SwiftPMHeaders/SplitDirectoryHeaders/api_config.h")):
                raise RuntimeError("Named or explicit installed-directory conversion differs")
        if run(converter, source, "--print-manifest", stdout=subprocess.PIPE).stdout.encode() != manifest:
            raise RuntimeError("Split installed-directory preview differs")
        if case in {"split-installed-package-metadata", "configured-source-list", "unused-threads-probe"}:
            for name in ("PackageConfig.cmake", "PackageConfigVersion.cmake", "package.pc",
                         "CPackConfig.cmake", "CPackSourceConfig.cmake", "SplitDirectoryTargets.cmake"):
                if (staged / name).exists():
                    raise RuntimeError(f"Build packaging metadata staged as a source: {name}")
            for label, command in (
                ("unproven-metadata", 'file(WRITE "${PROJECT_BINARY_DIR}/unproven.cmake" "# extra")'),
                ("extra-installed-output", 'install(FILES "${PROJECT_BINARY_DIR}/api_config.h" DESTINATION lib/cmake/SplitDirectoryHeaders)'),
                ("wrong-section", 'install(FILES docs/split_answer.3 DESTINATION share/man/man1)'),
            ):
                bad = work / label
                shutil.copytree(source, bad)
                script = bad / "CMakeLists.txt"
                script.write_text(script.read_text() + "\n" + command + "\n")
                rejected = subprocess.run([converter, bad, "--stage-dir", work / (label + "-rejected")],
                                          text=True, capture_output=True, timeout=180)
                if not rejected.returncode or (work / (label + "-rejected")).exists():
                    raise RuntimeError(f"Unproven packaging metadata accepted: {label}")
            print("PASS: split installation verifies packaging metadata without staging it", flush=True)
        if case in {"configured-source-list", "unused-threads-probe"}:
            if (staged / "src/lib/sources.cmake").exists():
                raise RuntimeError("Generated configure script leaked into package")
            bad = work / "script-command"
            shutil.copytree(source, bad)
            script = bad / "src/lib/CMakeLists.txt"
            script.write_text(script.read_text().replace("set(SOURCES api.c)\\n", "set(SOURCES api.c)\\nmessage(STATUS bad)\\n"))
            rejected = subprocess.run([converter, bad, "--stage-dir", work / "script-command-rejected"],
                                      text=True, capture_output=True, timeout=180)
            if not rejected.returncode or (work / "script-command-rejected").exists():
                raise RuntimeError("Unproven executable configure source list accepted")
            print("PASS: generated literal CMake source list matches evaluated sources; executable script rejected", flush=True)
        if case == "unused-threads-probe":
            for label, location, command in (
                ("threads-usage", "CMakeLists.txt", "set_property(TARGET Threads::Threads PROPERTY INTERFACE_LINK_LIBRARIES pthread)"),
                ("threads-link", "src/lib/CMakeLists.txt", "target_link_libraries(SplitDirectoryHeaders PRIVATE Threads::Threads)"),
            ):
                bad = work / label
                shutil.copytree(source, bad)
                script = bad / location
                script.write_text(script.read_text() + "\n" + command + "\n")
                rejected = subprocess.run([converter, bad, "--stage-dir", work / (label + "-rejected")],
                                          text=True, capture_output=True, timeout=180)
                if not rejected.returncode or (work / (label + "-rejected")).exists():
                    raise RuntimeError(f"Unproven Threads ownership accepted: {label}")
            print("PASS: unused native Threads probe verified; linked or nonempty interfaces rejected", flush=True)
        for label, relative, command in (
            ("duplicate", "include/CMakeLists.txt", "install(FILES api.h DESTINATION include)"),
            ("foreign", "src/lib/CMakeLists.txt", 'install(FILES "../../include/api.h" DESTINATION include)'),
            ("optional", "include/CMakeLists.txt", "install(FILES api.h DESTINATION include OPTIONAL)"),
            ("unknown", "src/lib/CMakeLists.txt", 'file(WRITE "${PROJECT_BINARY_DIR}/unknown.h" "#define OTHER 1")'),
            ("second-library", "src/lib/CMakeLists.txt", "add_library(Other STATIC api.c)"),
        ):
            bad = work / label
            shutil.copytree(source, bad)
            script = bad / relative
            script.write_text(script.read_text() + "\n" + command + "\n")
            output = work / (label + "-rejected")
            rejected = subprocess.run([converter, bad, "--stage-dir", output], text=True,
                                      capture_output=True, timeout=180)
            if not rejected.returncode or output.exists():
                raise RuntimeError(f"Unproven split installed-directory ownership accepted: {label}")
        bad = work / "private-export"
        shutil.copytree(source, bad)
        script = bad / "include/CMakeLists.txt"
        script.write_text(script.read_text().replace('"${PROJECT_BINARY_DIR}/api_config.h" DESTINATION include',
                                                     '"${PROJECT_BINARY_DIR}/private_config.h" DESTINATION include'))
        output = work / "private-export-rejected"
        rejected = subprocess.run([converter, bad, "--stage-dir", output], text=True,
                                  capture_output=True, timeout=180)
        if not rejected.returncode or output.exists():
            raise RuntimeError("Private configured output accepted as installed public header")
        print("PASS: split installed-directory exact public/private headers inferred; ambiguous layouts rejected", flush=True)
    if case == "split-installed-headers":
        manifest = (staged / "Package.swift").read_bytes()
        public = staged / "SwiftPMHeaders/SplitHeaders"
        if ({p.name for p in public.iterdir()} != {"api.h", "config.h"} or
                (public / "api.h").read_bytes() != (source / "api.h").read_bytes() or
                (public / "config.h").read_bytes() != (staged / "config.h").read_bytes() or
                (source / "config.h").exists()):
            raise RuntimeError("Split installed public header set differs")
        explicit = work / "explicit"
        run(converter, source, "SplitHeaders", "--generated-header", "config.h",
            "--export-header", "api.h", "--export-header", "config.h", "--stage-dir", explicit)
        unprobed = work / "unprobed"
        run(converter, source, "--omit-standard-flags", "--stage-dir", unprobed)
        for candidate in (explicit, unprobed):
            if (candidate / "Package.swift").read_bytes() != manifest or any(
                    (candidate / relative).read_bytes() != (staged / relative).read_bytes()
                    for relative in ("config.h", "SwiftPMHeaders/SplitHeaders/api.h",
                                     "SwiftPMHeaders/SplitHeaders/config.h")):
                raise RuntimeError("Explicit or inert-probe-free installation differs")
        if run(converter, source, "--print-manifest", stdout=subprocess.PIPE).stdout.encode() != manifest:
            raise RuntimeError("Split install preview differs")
        for label, command in (
            ("duplicate", "install(FILES api.h DESTINATION include)"),
            ("destination", "install(FILES api.h DESTINATION include/different)"),
            ("optional", "install(FILES api.h DESTINATION include OPTIONAL)"),
            ("modified-probe", 'file(APPEND "${CMAKE_CURRENT_BINARY_DIR}/cmake2spm-native-zlib.cmake" "# modified")'),
        ):
            bad = work / label
            shutil.copytree(source, bad)
            cmake_file = bad / "CMakeLists.txt"
            cmake_file.write_text(cmake_file.read_text() + "\n" + command + "\n")
            output = work / (label + "-rejected")
            rejected = subprocess.run([converter, bad, "--stage-dir", output], text=True,
                                      capture_output=True, timeout=180)
            if not rejected.returncode or output.exists():
                raise RuntimeError(f"Unproven split install accepted: {label}")
        print("PASS: split installed public and generated headers inferred; ambiguous installers and modified probe rejected", flush=True)
    if case == "overlapping-header-file-sets":
        contents = (staged / "Package.swift").read_text()
        public = staged / "SwiftPMHeaders/MembershipSDK"
        if (not public.is_dir() or {file.name for file in public.iterdir()} != {"Public.h"} or
                (public / "Public.h").read_bytes() != (source / "include/Public.h").read_bytes() or
                'publicHeadersPath: "SwiftPMHeaders/MembershipSDK"' not in contents):
            raise RuntimeError("Overlapping file sets did not preserve exact public header membership")
        alternate = work / "reverse"
        run(converter, source, "-DREVERSE_FILE_SETS=ON", "--stage-dir", alternate)
        if ((alternate / "Package.swift").read_text() != contents or
                {file.name for file in (alternate / "SwiftPMHeaders/MembershipSDK").iterdir()} != {"Public.h"}):
            raise RuntimeError("Reversed declaration order changed public exports")
        if run(converter, source, "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("Overlapping header preview differs from staged conversion")
        cmake_build = work / "cmake-install-build"
        install = work / "cmake-installed"
        run("cmake", "-S", source, "-B", cmake_build)
        run("cmake", "--build", cmake_build, "--config", "Release")
        run("cmake", "--install", cmake_build, "--config", "Release", "--prefix", install)
        if ({file.name for file in (install / "include").iterdir()} != {"Public.h"} or
                (install / "include/Public.h").read_bytes() != (public / "Public.h").read_bytes()):
            raise RuntimeError("Generated public headers differ from CMake's installed file set")
        bad = work / "different-base"
        shutil.copytree(source, bad)
        cmake = bad / "CMakeLists.txt"
        cmake.write_text(cmake.read_text().replace("BASE_DIRS include FILES include/Public.h include/Private.h",
                                                 "BASE_DIRS . FILES include/Public.h include/Private.h"))
        output = work / "unproven-rejected"
        rejected = subprocess.run([converter, bad, "--stage-dir", output], capture_output=True,
                                  text=True, timeout=180)
        if rejected.returncode == 0 or output.exists():
            raise RuntimeError("Unproven overlapping membership fell back to broad public headers")
        print("PASS: CMake overlapping PUBLIC/PRIVATE membership preserves only installed public headers", flush=True)
    if case == "configured-cpp-source":
        contents = (staged / "Package.swift").read_text()
        if ('sources: ["generated/value.cpp"]' not in contents or 'cxxLanguageStandard: .cxx20' not in contents or
                (source / "generated").exists() or
                (staged / "generated/value.hpp").read_bytes() != (staged / "SwiftPMHeaders/ConfiguredCpp/value.hpp").read_bytes()):
            raise RuntimeError("Configure-generated C++ source or public header differed")
        explicit = work / "explicit"
        run(converter, source, "ConfiguredCpp", "--generated-source", "generated/value.cpp",
            "--generated-header", "generated/value.hpp", "--export-header", "generated/value.hpp",
            "--stage-dir", explicit)
        if (explicit / "Package.swift").read_text() != contents or any(
                (explicit / name).read_bytes() != (staged / name).read_bytes()
                for name in ("generated/value.cpp", "generated/value.hpp", "SwiftPMHeaders/ConfiguredCpp/value.hpp")):
            raise RuntimeError("Explicit and inferred generated C++ packages differ")
        if run(converter, source, "ConfiguredCpp", "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("Generated C++ named preview differs")
        for label, command in (
            ("extra", 'file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/extra.hpp" "/* unlisted */")'),
            ("build-rule", 'add_custom_target(later)\nadd_dependencies(ConfiguredCpp later)'),
            ("shadow", 'file(WRITE "${CMAKE_CURRENT_SOURCE_DIR}/generated/value.cpp" "int shadow;")'),
        ):
            bad = work / label
            shutil.copytree(source, bad)
            cmake_file = bad / "CMakeLists.txt"
            cmake_file.write_text(cmake_file.read_text() + "\n" + command + "\n")
            output = work / (label + "-rejected")
            rejected = subprocess.run([converter, bad, "--stage-dir", output], text=True,
                                      capture_output=True, timeout=180)
            if not rejected.returncode or output.exists():
                raise RuntimeError(f"Unproven generated C++ input accepted: {label}")
        print("PASS: configure-generated C++ source and header inferred and unsafe layouts rejected", flush=True)
    if case == "automatic-localization-exclusion":
        contents = (staged / "Package.swift").read_text()
        relative = "vendor/locales/en.lproj"
        resource = relative + "/Localizable.strings"
        if (f'exclude: ["{relative}"]' not in contents or
                (staged / resource).read_bytes() != (source / resource).read_bytes() or
                (source / "Package.swift").exists()):
            raise RuntimeError("Unreferenced strings were not safely excluded")
        if run(converter, source, "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("Automatic localization preview differs")
        for label, command in (
            ("installed", f'install(FILES "${{CMAKE_CURRENT_SOURCE_DIR}}/{resource}" DESTINATION share/locales)'),
            ("installed-directory", 'install(DIRECTORY vendor/locales DESTINATION share)'),
            ("source", f'target_sources(LocalizedSDK PRIVATE "{resource}")'),
            ("include", 'target_include_directories(LocalizedSDK PRIVATE vendor/locales)'),
            ("opaque", 'install(CODE "message(STATUS NoInstallRun)")'),
        ):
            bad = work / label
            shutil.copytree(source, bad)
            cmake_file = bad / "CMakeLists.txt"
            cmake_file.write_text(cmake_file.read_text() + "\n" + command + "\n")
            protected = run(converter, bad, "--print-manifest", stdout=subprocess.PIPE).stdout
            if f'exclude: ["{relative}"]' in protected:
                raise RuntimeError(f"Referenced or unproven localization excluded: {label}")
        mixed = work / "mixed-localization"
        shutil.copytree(source, mixed)
        (mixed / relative / "runtime.json").write_text("{}\n")
        mixed_manifest = run(converter, mixed, "--print-manifest", stdout=subprocess.PIPE).stdout
        if f'exclude: ["{relative}"]' in mixed_manifest:
            raise RuntimeError("Mixed localization directory was automatically excluded")
        explicit = run(converter, source, "LocalizedSDK", "--headers", "include", "--print-manifest",
                       stdout=subprocess.PIPE).stdout
        if f'exclude: ["{relative}"]' in explicit:
            raise RuntimeError("Explicit header selection unexpectedly inferred a target exclusion")
        print("PASS: automatic localization excludes only unreferenced strings with evaluated CMake evidence", flush=True)
    if case == "multiple-header-filesets":
        contents = (staged / "Package.swift").read_text()
        public = staged / "SwiftPMHeaders/MultiFileSetSDK"
        expected = {"SDK/API.hpp", "SDK/Compat.hpp", "SDK/Config.h"}
        if ({path.relative_to(public).as_posix() for path in public.rglob("*") if path.is_file()} != expected or
                (source / "generated/SDK/Config.h").exists() or
                'publicHeadersPath: "SwiftPMHeaders/MultiFileSetSDK"' not in contents or
                'cxxSettings: [.headerSearchPath("include"), .headerSearchPath("compatibility"), '
                '.headerSearchPath("generated"), .headerSearchPath("private")]' not in contents):
            raise RuntimeError("Multiple HEADERS file sets did not preserve exact public headers and local search paths")
        explicit = work / "explicit"
        run(converter, source, "MultiFileSetSDK", "--generated-header", "generated/SDK/Config.h",
            "--export-header", "include/SDK/API.hpp=SDK/API.hpp",
            "--export-header", "compatibility/SDK/Compat.hpp=SDK/Compat.hpp",
            "--export-header", "generated/SDK/Config.h=SDK/Config.h", "--stage-dir", explicit)
        if (explicit / "Package.swift").read_text() != contents or any(
                (explicit / "SwiftPMHeaders/MultiFileSetSDK" / name).read_bytes() != (public / name).read_bytes()
                for name in expected):
            raise RuntimeError("Explicit and inferred multiple file-set packages differ")
        if run(converter, source, "MultiFileSetSDK", "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("Multiple file-set named preview differs from automatic conversion")
        bad = work / "conflict"
        shutil.copytree(source, bad)
        (bad / "compatibility/SDK/API.hpp").write_text("/* conflicting public destination */\n")
        cmake = bad / "CMakeLists.txt"
        cmake.write_text(cmake.read_text() + "\ntarget_sources(MultiFileSetSDK PUBLIC FILE_SET compatibility_headers "
                         "FILES compatibility/SDK/API.hpp)\n")
        output = work / "conflict-rejected"
        rejected = subprocess.run([converter, bad, "--stage-dir", output], text=True,
                                  capture_output=True, timeout=180)
        if not rejected.returncode or output.exists():
            raise RuntimeError("Conflicting file-set export paths were accepted")
        # A conventional include directory is normally usable as-is. Prefer
        # the explicit file set rather than exposing its unlisted neighbor.
        plain = work / "plain"
        (plain / "include").mkdir(parents=True)
        (plain / "CMakeLists.txt").write_text("""cmake_minimum_required(VERSION 4.5)
project(PlainFileSet LANGUAGES C)
add_library(PlainFileSet STATIC value.c)
target_sources(PlainFileSet PUBLIC FILE_SET headers TYPE HEADERS BASE_DIRS include FILES include/API.h)
""")
        (plain / "include/API.h").write_text("int answer(void);\n")
        (plain / "include/Unlisted.h").write_text("int private_value(void);\n")
        (plain / "value.c").write_text('#include "API.h"\nint answer(void){return 42;}\n')
        plain_stage = work / "plain-staged"
        run(converter, plain, "--stage-dir", plain_stage)
        if {path.name for path in (plain_stage / "SwiftPMHeaders/PlainFileSet").iterdir()} != {"API.h"}:
            raise RuntimeError("Declared PUBLIC file set did not take precedence over ordinary include directory")
        print("PASS: multiple public/private header file sets preserve exact public API and reject collisions", flush=True)
    if case == "public-header-fileset":
        contents = (staged / "Package.swift").read_text()
        public = staged / "SwiftPMHeaders/FileSetSDK"
        expected = {"FileSet/API.hpp", "FileSet/Config.h"}
        if ({path.relative_to(public).as_posix() for path in public.rglob("*") if path.is_file()} != expected or
                (public / "FileSet/Config.h").read_text() != "#pragma once\n#define FILESET_VALUE 40\n" or
                (source / "src/FileSet/Config.h").exists() or
                'publicHeadersPath: "SwiftPMHeaders/FileSetSDK"' not in contents):
            raise RuntimeError("PUBLIC file set lost exact namespaced/generated headers")
        explicit = work / "explicit"
        run(converter, source, "FileSetSDK", "--generated-header", "src/FileSet/Config.h",
            "--export-header", "src/FileSet/API.hpp=FileSet/API.hpp",
            "--export-header", "src/FileSet/Config.h=FileSet/Config.h", "--stage-dir", explicit)
        if (explicit / "Package.swift").read_text() != contents or any(
                (explicit / "SwiftPMHeaders/FileSetSDK" / name).read_bytes() != (public / name).read_bytes()
                for name in expected):
            raise RuntimeError("Explicit and inferred file-set package differ")
        if run(converter, source, "FileSetSDK", "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("Named file-set preview differs from automatic conversion")
        for name, recipe in (("shadow", 'file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/Unknown.h" "/* unlisted */")'),
                             ("order", 'add_custom_target(generator)\nadd_dependencies(FileSetSDK generator)')):
            bad = work / name
            shutil.copytree(source, bad)
            cmake_file = bad / "src/FileSet/CMakeLists.txt"
            cmake_file.write_text(cmake_file.read_text() + "\n" + recipe + "\n")
            output = work / (name + "-rejected")
            rejected = subprocess.run([converter, bad, "--stage-dir", output], text=True,
                                      capture_output=True, timeout=180)
            if not rejected.returncode or output.exists():
                raise RuntimeError("Unproven PUBLIC file-set layout was accepted")
        print("PASS: PUBLIC file set preserves exact generated and source headers and rejects unproven inputs", flush=True)
    if case == "native-implicit-link-libraries":
        contents = (staged / "Package.swift").read_text()
        expected = '.linkedLibrary("m", .when(platforms: [.linux]))'
        if contents.count(expected) != 1:
            raise RuntimeError("Expected inferred native math linkage")
        if run(converter, source, "--preserve-native-link-libraries", "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("Native linker settings preview differs")
        baseline = run(converter, source, "--print-manifest", stdout=subprocess.PIPE).stdout
        if ".linkedLibrary(" in baseline:
            raise RuntimeError("Unrequested implicit link option changed the manifest")
        dedup = run(converter, source, "MathSDK", "--headers", "include", "--preserve-native-link-libraries",
                    "--link-library", "m@linux", "--print-manifest", stdout=subprocess.PIPE).stdout
        if dedup.count('linkedLibrary("m"') != 1:
            raise RuntimeError("Explicit native math setting duplicated")
        toolchain = work / "toolchain.cmake"
        toolchain.write_text("set(CMAKE_SYSTEM_NAME Linux)\n")
        rejected = work / "toolchain-rejected"
        result = subprocess.run([converter, source, "--preserve-native-link-libraries",
                                 f"-DCMAKE_TOOLCHAIN_FILE={toolchain}", "--stage-dir", rejected],
                                capture_output=True, text=True, timeout=180)
        if result.returncode == 0 or rejected.exists() or "ordinary native GNU/Linux C++ toolchain" not in result.stderr:
            raise RuntimeError(f"Unsupported toolchain accepted: {result.stderr}")
        print("PASS: native implicit math link inferred, deduplicated and rejects alternate toolchain")
    if case == "implicit-cxx-standard":
        contents = (staged / "Package.swift").read_text()
        if "cxxLanguageStandard: .gnucxx17" not in contents:
            raise RuntimeError("Expected native Ubuntu CMake compiler's implicit GNU C++17 mode")
        if run(converter, source, "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("Implicit C++ standard preview differs")
        gnu = run(converter, source, "-DCMAKE_CXX_STANDARD=17", "-DCMAKE_CXX_EXTENSIONS=ON",
                  "--print-manifest", stdout=subprocess.PIPE).stdout
        iso = run(converter, source, "-DCMAKE_CXX_STANDARD=17", "-DCMAKE_CXX_EXTENSIONS=OFF",
                  "--print-manifest", stdout=subprocess.PIPE).stdout
        if gnu != contents or iso != contents.replace(".gnucxx17", ".cxx17"):
            raise RuntimeError("CMake's default GNU mode and explicit ISO mode must remain distinct")
        print("PASS: CMake compiler default preserves GNU C++17 without an explicit CXX_STANDARD")
    if case == "independent-binary-products":
        contents = (staged / "Package.swift").read_text()
        if {p["name"] for p in manifest["products"]} != {"One", "Two", "Standalone"}:
            raise RuntimeError("Incorrect independent binary products")
        targets = {t["name"]: [d["byName"][0] for d in t["dependencies"]] for t in manifest["targets"]}
        if targets != {"One": ["number"], "Two": ["number", "bonus"], "Standalone": [], "number": [], "bonus": []}:
            raise RuntimeError(f"Incorrect shared binary graph: {targets}")
        for name in ("number", "bonus"):
            bundle = staged / f"SwiftPMBinaryArtifacts/{name}.artifactbundle"
            if (bundle / "library.a").read_bytes() != (source / f"Vendor/{name}/lib/lib{name}.a").read_bytes():
                raise RuntimeError("Packaged archive is not the original CMake-selected archive")
            if (bundle / "include/module.modulemap").read_text() != f'module {name} {{\n  header "{name}.h"\n  export *\n}}\n':
                raise RuntimeError("Incorrect inferred module map")
        if run(*args[:-2], "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("Independent binary preview differs")
        explicit = work / "explicit"
        run(converter, source, "Two", "Standalone", "One", *args[2:-2], "--stage-dir", explicit)
        if (explicit / "Package.swift").read_text() != contents:
            raise RuntimeError("Explicit and automatic binary product selection differs")
        subset = work / "subset"
        run(converter, source, "One", "Standalone", *args[2:-2], "--stage-dir", subset)
        subset_manifest = dump_manifest(subset)
        if {t["name"] for t in subset_manifest["targets"]} != {"One", "Standalone", "number"}:
            raise RuntimeError("Unselected binary target was retained")
        for kind, diagnostic in (
            ("public", "public header dependency needs explicit mapping"),
            ("local", "require independent ordinary static source libraries"),
            ("shadow", "colliding inferred archive public header names"),
            ("module", "duplicate or colliding inferred binary module"),
            ("overlap", "distinct non-overlapping public header directories"),
        ):
            negative = work / f"binary-negative-{kind}"
            shutil.copytree(source, negative)
            cmake = negative / "CMakeLists.txt"
            if kind == "public":
                cmake.write_text(cmake.read_text().replace("One PRIVATE Vendor::number", "One PUBLIC Vendor::number"))
            elif kind == "local":
                cmake.write_text(cmake.read_text() + "\ntarget_link_libraries(One PRIVATE Two)\n")
            elif kind == "shadow":
                (negative / "Vendor/bonus/include/number.h").write_text("#error unrelated shadow\n")
            elif kind == "overlap":
                nested = negative / "One/include/nested"
                nested.mkdir()
                shutil.copyfile(negative / "Two/include/Two.h", nested / "Two.h")
                cmake.write_text(cmake.read_text().replace("Two PUBLIC Two/include", "Two PUBLIC One/include/nested"))
            else:
                cmake.write_text(cmake.read_text().replace("add_library(Standalone STATIC", "add_library(number STATIC")
                                 .replace("target_include_directories(Standalone PUBLIC", "target_include_directories(number PUBLIC"))
            rejected = work / f"binary-rejected-{kind}"
            result = subprocess.run([converter, negative, *args[2:-2], "--stage-dir", rejected],
                                    text=True, capture_output=True, timeout=180)
            if result.returncode == 0 or rejected.exists() or diagnostic not in result.stderr:
                raise RuntimeError(f"Unproven binary product graph accepted: {result.stderr}")
        print("PASS: independent binary products deduplicate shared imports and preserve direct private link order")
        print("PASS: independent binary products exact preview, explicit selection, subset and rejected graphs")
    if case in FIND_ARCHIVE_CASES:
        contents = (staged / "Package.swift").read_text()
        if '.binaryTarget(name: "number", path: "SwiftPMBinaryArtifacts/number.artifactbundle")' not in contents:
            raise RuntimeError("CMake-resolved imported archive not packaged")
        bundle = staged / "SwiftPMBinaryArtifacts/number.artifactbundle"
        if (bundle / "library.a").read_bytes() != (source / "Vendor/lib/libnumber.a").read_bytes():
            raise RuntimeError("CMake-selected archive differs from the packaged artifact")
        expected_map = 'module number {\n  header "number/types.h"\n  header "number.h"\n  export *\n}\n'
        if (bundle / "include/module.modulemap").read_text() != expected_map:
            raise RuntimeError("Expected generated map for the entire proven C include directory")
        if {p.relative_to(bundle / "include").as_posix() for p in (bundle / "include").rglob("*") if p.is_file()} != {
                "number.h", "number/types.h", "module.modulemap"}:
            raise RuntimeError("Unexpected inferred C include directory contents")
        if (source / "Vendor/include/module.modulemap").exists():
            raise RuntimeError("Original CMake input was modified")
        if run(*args[:-2], "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("find_library staged output differs from preview")
        for name, expected in (
            ("extra", "must contain only C .h headers"),
            ("raw", "found no directly linked imported static archive"),
            ("system", "one ordinary include directory"),
        ):
            negative = work / f"find-negative-{name}"
            shutil.copytree(source, negative)
            cmake_file = negative / "CMakeLists.txt"
            if name == "extra":
                (negative / "Vendor/include/unrelated.cpp").write_text("int unused(void);\n")
            elif name == "raw":
                cmake_file.write_text(cmake_file.read_text().replace("PRIVATE Vendor::number",
                    'PRIVATE "${NUMBER_ARCHIVE}"'))
            else:
                cmake_file.write_text(cmake_file.read_text().replace("SYSTEM FALSE", "SYSTEM TRUE"))
            destination = work / f"find-rejected-{name}"
            rejected = subprocess.run([converter, negative, *args[2:-2], "--stage-dir", destination],
                                      text=True, capture_output=True, timeout=180)
            if rejected.returncode == 0 or destination.exists() or expected not in rejected.stderr:
                raise RuntimeError(f"Unproven include directory or raw archive accepted: {rejected.stderr}")
        if case in UNKNOWN_ARCHIVE_CASES:
            # Conversion must evaluate the ordinary project, not introduce a
            # CMAKE_PROJECT_TOP_LEVEL_INCLUDES hook that changes its branch.
            ordinary = work / "unknown-ordinary-configure"
            shutil.copytree(source, ordinary)
            with (ordinary / "CMakeLists.txt").open("a") as file:
                file.write("\nif(CMAKE_PROJECT_TOP_LEVEL_INCLUDES)\n"
                           ' message(FATAL_ERROR "unexpected inspection hook")\nendif()\n')
            if run(converter, ordinary, *args[2:-2], "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
                raise RuntimeError("UNKNOWN import conversion changed ordinary CMake configuration")
            for name, extra in (
                ("usage", 'target_compile_options(Vendor::number INTERFACE -fno-common)'),
                ("distinct", 'set_property(TARGET Vendor::number PROPERTY IMPORTED_LOCATION_DEBUG "${CMAKE_CURRENT_SOURCE_DIR}/Vendor/lib/libdifferent.a")'),
                ("mapped", 'set_property(TARGET Vendor::number PROPERTY IMPORTED_LOCATION_DEBUG "${NUMBER_ARCHIVE}")\n'
                           'set_property(TARGET Vendor::number PROPERTY MAP_IMPORTED_CONFIG_RELEASE DEBUG)'),
                ("perconfigusage", 'set_property(TARGET Vendor::number PROPERTY IMPORTED_LINK_INTERFACE_LIBRARIES_DEBUG m)'),
                ("shared", 'set_property(TARGET Vendor::number PROPERTY IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/Vendor/lib/libnumber.so")'),
            ):
                negative = work / f"unknown-negative-{name}"
                shutil.copytree(source, negative)
                cmake_file = negative / "CMakeLists.txt"
                cmake_file.write_text(cmake_file.read_text() + "\n" + extra + "\n")
                if name in {"shared", "distinct"}:
                    shutil.copyfile(negative / "Vendor/lib/libnumber.a",
                                    negative / "Vendor/lib" / ("libnumber.so" if name == "shared" else "libdifferent.a"))
                destination = work / f"unknown-rejected-{name}"
                rejected = subprocess.run([converter, negative, *args[2:-2], "-DCMAKE_BUILD_TYPE=Release", "--stage-dir", destination],
                                          text=True, capture_output=True, timeout=180)
                if rejected.returncode == 0 or destination.exists() or "UNKNOWN IMPORTED archive requires an evaluated local archive" not in rejected.stderr:
                    raise RuntimeError(f"Unproven UNKNOWN import accepted: {rejected.stderr}")
        if case == "find-library-configured-archive":
            alternate = [arg for arg in args[:-2] if arg != "-DCMAKE_BUILD_TYPE=Release"]
            if run(*alternate, "-DCMAKE_BUILD_TYPE=Debug", "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
                raise RuntimeError("Configured UNKNOWN import differs between Debug and Release")
            mapped = work / "unknown-implicit-mapping"
            rejected = subprocess.run([*args[:-2], "-DCMAKE_MAP_IMPORTED_CONFIG_RELEASE=Debug",
                                       "--stage-dir", mapped], capture_output=True, text=True, timeout=180)
            if rejected.returncode == 0 or mapped.exists() or "UNKNOWN IMPORTED archive requires an evaluated local archive" not in rejected.stderr:
                raise RuntimeError(f"Unproven implicit configuration mapping accepted: {rejected.stderr}")
            print("PASS: find_library configured UNKNOWN import resolves an identical archive in Debug and Release")
        elif case == "find-library-unknown-archive":
            print("PASS: find_library UNKNOWN import inferred from evaluated archive and complete native C include directory")
        else:
            print("PASS: find_library imported archive inferred from complete native C include directory")
    if case in MULTI_ARCHIVE_CASES:
        contents = (staged / "Package.swift").read_text()
        if 'dependencies: ["Second", "First"]' not in contents or "unsafeFlags" in contents:
            raise RuntimeError("Multiple archive dependencies must retain CMake link order")
        for name in ("First", "Second"):
            bundle = staged / f"SwiftPMBinaryArtifacts/{name}.artifactbundle"
            if f'.binaryTarget(name: "{name}", path: "SwiftPMBinaryArtifacts/{name}.artifactbundle")' not in contents:
                raise RuntimeError("Missing inferred binary target")
            if (bundle / "library.a").read_bytes() != (source / f"Vendor/{name}/lib{name}.a").read_bytes():
                raise RuntimeError("Packaged archive differs from CMake's input")
            if sorted(p.name for p in (bundle / "include").iterdir()) != [name + ".h", "module.modulemap"]:
                raise RuntimeError("The exact declared public headers must be staged")
            info = json.loads((bundle / "info.json").read_text())["artifacts"][name]
            if info["version"] != "1.2.3" or info["variants"][0]["supportedTriples"] != [triple]:
                raise RuntimeError("Wrong native bundle metadata")
        if run(*args[:-2], "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("Multiple inferred archive preview differs")
        if case.endswith("generated-maps"):
            for name in ("First", "Second"):
                if (source / f"Vendor/{name}/headers/module.modulemap").exists():
                    raise RuntimeError("Generated module maps must not mutate the input")
                expected = f'module {name} {{\n  header "{name}.h"\n  export *\n}}\n'
                actual = staged / f"SwiftPMBinaryArtifacts/{name}.artifactbundle/include/module.modulemap"
                if actual.read_text() != expected:
                    raise RuntimeError("Expected a module map naming precisely the declared C header")
            ambiguous = work / "ambiguous-map-source"
            shutil.copytree(source, ambiguous)
            vendor = ambiguous / "Vendor/Second"
            (vendor / "libSecond.a").rename(vendor / "libOther.a")
            cmake_file = ambiguous / "CMakeLists.txt"
            cmake_file.write_text(cmake_file.read_text().replace("add_library(ArchiveSDK STATIC",
                'set_target_properties(Dependency::Second PROPERTIES IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/Vendor/Second/libOther.a")\n'
                'add_library(ArchiveSDK STATIC'))
            rejected_output = work / "ambiguous-map-output"
            rejected = subprocess.run([converter, ambiguous, *args[2:-2], "--stage-dir", rejected_output],
                                      capture_output=True, text=True, timeout=180)
            if (rejected.returncode == 0 or rejected_output.exists() or
                    "matching imported target and archive names" not in rejected.stderr):
                raise RuntimeError("Ambiguous automatic module name accepted")
            print("PASS: generated module maps match exact CMake public file sets without rewriting inputs")
        else:
            for name, expected in (
                ("module", "duplicate or colliding inferred binary module"),
                ("archive", "duplicate inferred archive path"),
                ("header", "colliding inferred archive public header names"),
                ("public", "public header dependency needs explicit mapping"),
            ):
                negative = work / f"archive-negative-{name}"
                shutil.copytree(source, negative)
                project = negative / "CMakeLists.txt"
                cmake = project.read_text()
                if name == "module":
                    (negative / "Vendor/Second/headers/module.modulemap").write_text(
                        'module first { header "Second.h" export * }\n')
                elif name == "archive":
                    project.write_text(cmake.replace('add_library(ArchiveSDK STATIC',
                        'set_target_properties(Dependency::Second PROPERTIES IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/Vendor/First/libFirst.a")\n'
                        'add_library(ArchiveSDK STATIC'))
                elif name == "header":
                    (negative / "Vendor/Second/headers/first.h").write_text("#error shadowed public header\n")
                else:
                    project.write_text(cmake.replace("PRIVATE Dependency::Second", "PUBLIC Dependency::Second"))
                dest = work / f"archive-rejected-{name}"
                rejected = subprocess.run([converter, negative, *args[2:-2], "--stage-dir", dest],
                                          capture_output=True, text=True, timeout=180)
                if rejected.returncode == 0 or expected not in rejected.stderr or dest.exists():
                    raise RuntimeError(f"Unproven inferred archive accepted: {rejected.stderr}")
            # The implementation uses the actual selected graph, not a two-archive
            # limit. Exercise a third genuine archive with another link position.
            three = work / "three-imported"
            shutil.copytree(source, three)
            vendor = three / "Vendor/Third"
            (vendor / "headers").mkdir(parents=True)
            (vendor / "headers/Third.h").write_text("int third_value(void);\n")
            (vendor / "headers/module.modulemap").write_text('module Third { header "Third.h" export * }\n')
            value = vendor / "value.c"
            value.write_text("int third_value(void) { return 0; }\n")
            obj = work / "third.o"
            run("cc", "-fPIC", "-c", value, "-o", obj)
            run("ar", "rcs", vendor / "libThird.a", obj)
            cmake_file = three / "CMakeLists.txt"
            cmake_file.write_text(cmake_file.read_text().replace("First Second)", "First Second Third)")
                                  .replace("Dependency::Second Dependency::First)", "Dependency::Second Dependency::Third Dependency::First)"))
            wrapper = three / "wrapper.c"
            wrapper.write_text(wrapper.read_text().replace("#include <Second.h>", "#include <Second.h>\n#include <Third.h>")
                               .replace("first_value() + second_value()", "first_value() + second_value() + third_value()"))
            three_stage = work / "three-staged"
            run(converter, three, *args[2:-2], "--stage-dir", three_stage)
            generated = (three_stage / "Package.swift").read_text()
            if 'dependencies: ["Second", "Third", "First"]' not in generated or generated.count(".binaryTarget(") != 3:
                raise RuntimeError("Expected all three CMake imports in link order")
            if (three_stage / "SwiftPMBinaryArtifacts/Third.artifactbundle/library.a").read_bytes() != (vendor / "libThird.a").read_bytes():
                raise RuntimeError("Third packaged archive differs from CMake's input")
            print("PASS: multiple direct imported Linux archives retain identity, headers, order and reject collisions")
    if case == "public-configured-diamond":
        contents = (staged / "Package.swift").read_text()
        expected = {"Leaf": [], "Middle": ["Leaf"], "Side": ["Leaf"], "Root": ["Middle", "Side"]}
        def graph(package):
            return {t["name"]: [d["byName"][0] for d in t["dependencies"]]
                    for t in dump_manifest(package)["targets"]}
        if graph(staged) != expected or {p["name"] for p in manifest["products"]} != set(expected):
            raise RuntimeError("PUBLIC configured diamond lost a direct or shared dependency")
        for node, definition in (("leaf", "LEAF_VALUE 40"), ("middle", "MIDDLE_BONUS 0"),
                                 ("side", "SIDE_OFFSET -40"), ("root", "ROOT_OFFSET 2")):
            header = staged / node / "private/config.h"
            if header.read_text() != f"#define {definition}\n" or list((staged / node / "SwiftPMHeaders").rglob("config.h")):
                raise RuntimeError(f"Configured diamond leaked or changed {node}'s generated header")
        if run(converter, source, "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("Diamond preview differs")
        single = work / "single"
        run(converter, source, "Root", "--stage-dir", single)
        if graph(single) != expected or {p["name"] for p in dump_manifest(single)["products"]} != {"Root"}:
            raise RuntimeError("Single PUBLIC diamond root exposed another product or lost its dependencies")
        if run(converter, source, "Root", "--print-manifest", stdout=subprocess.PIPE).stdout != (single / "Package.swift").read_text():
            raise RuntimeError("Diamond root preview differs")
        print("PASS: configured PUBLIC diamond deduplicates the Leaf target and preserves private headers and root-only products")
    if case in PUBLIC_CONFIGURED_CASES:
        contents = (staged / "Package.swift").read_text()
        if ({p["name"]: p["targets"] for p in manifest["products"]} != {"Leaf": ["Leaf"], "Middle": ["Middle"], "Root": ["Root"]} or
                'dependencies: ["Leaf"]' not in contents or 'dependencies: ["Middle"]' not in contents or
                'path: "leaf"' not in contents or 'path: "middle"' not in contents or 'path: "root"' not in contents or
                contents.count('.headerSearchPath("private")') != 3 or
                (staged / "middle/private/config.h").read_text() != "#define MIDDLE_BONUS 0\n" or
                (staged / "leaf/private/config.h").read_text() != "#define LEAF_VALUE 40\n" or
                (staged / "root/private/config.h").read_text() != "#define ROOT_OFFSET 2\n" or
                any(path.name == "config.h" for path in staged.glob("*/SwiftPMHeaders/**/*"))):
            raise RuntimeError("PUBLIC configured graph did not preserve distinct private header inputs")
        if any((source / f"{node}/private/config.h").exists() for node in ("leaf", "middle", "root")):
            raise RuntimeError("PUBLIC configured inference modified original source")
        def configured_snapshot(directory):
            return {file.relative_to(directory): file.read_bytes() for file in directory.rglob("*") if file.is_file()}
        named = work / "named"
        run(converter, source, "Root", "Middle", "Leaf", "--stage-dir", named)
        if configured_snapshot(staged) != configured_snapshot(named) or run(converter, source, "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("PUBLIC configured graph named selection or preview differs")
        subset = work / "subset"
        run(converter, source, "Root", "Middle", "--stage-dir", subset)
        subset_manifest = (subset / "Package.swift").read_text()
        products = dump_manifest(subset)["products"]
        if {p["name"]: p["targets"] for p in products} != {"Root": ["Root"], "Middle": ["Middle"]} or \
                'name: "Leaf"' not in subset_manifest or 'dependencies: ["Leaf"]' not in subset_manifest or \
                (subset / "leaf/SwiftPMHeaders/Leaf/_cmake2spm_umbrella.h").exists():
            raise RuntimeError("Selected PUBLIC products lost their transitive source dependency or published an unselected product")
        if run(converter, source, "Root", "Middle", "--print-manifest", stdout=subprocess.PIPE).stdout != subset_manifest:
            raise RuntimeError("PUBLIC configured subset preview differs")
        single = work / "single"
        run(converter, source, "Root", "--stage-dir", single)
        single_manifest = (single / "Package.swift").read_text()
        products = dump_manifest(single)["products"]
        if ({p["name"]: p["targets"] for p in products} != {"Root": ["Root"]} or
                'dependencies: ["Leaf"]' not in single_manifest or 'dependencies: ["Middle"]' not in single_manifest or
                single_manifest.count('.headerSearchPath("private")') != 3 or
                any((single / f"{node}/SwiftPMHeaders/{name}/_cmake2spm_umbrella.h").exists()
                    for node, name in (("leaf", "Leaf"), ("middle", "Middle")))):
            raise RuntimeError("Single PUBLIC root lost source dependencies or published internal products")
        if run(converter, source, "Root", "--print-manifest", stdout=subprocess.PIPE).stdout != single_manifest:
            raise RuntimeError("PUBLIC configured single-product preview differs")
        # The explicit --auto-headers spelling uses the dedicated single-target
        # CLI path, rather than inferred product selection; package naming is
        # intentionally target-based in that mode.
        single_explicit = run(converter, source, "Root", "--auto-headers", "--print-manifest", stdout=subprocess.PIPE).stdout
        expected = single_manifest.replace('name: "PublicConfiguredCpp"' if case.endswith("cpp20") else 'name: "PublicConfigured"',
                                           'name: "Root"', 1)
        if single_explicit != expected:
            raise RuntimeError("Explicit single-target automatic header discovery differs")
        mutations = {
            "public-generated": lambda text: text.replace('PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/leaf/private"',
                                                               'PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/leaf/private"'),
            "cross-owner": lambda text: text + '\ntarget_include_directories(Root PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/leaf/private")\n',
            "extra": lambda text: text + '\nconfigure_file(leaf/private/config.h.in "${CMAKE_CURRENT_BINARY_DIR}/leaf/private/extra.h" @ONLY)\n',
            "out-of-target": lambda text: text.replace('/leaf/private/config.h"', '/outside/config.h"').replace(
                'PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/leaf/private"', 'PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/outside"'),
        }
        for label, mutate in mutations.items():
            invalid = work / f"invalid-public-configured-{label}"
            shutil.copytree(source, invalid)
            cmake_file = invalid / "CMakeLists.txt"
            cmake_file.write_text(mutate(cmake_file.read_text()))
            output = work / f"rejected-public-configured-{label}"
            for selected in ([], ["Root"]):
                rejected = subprocess.run([converter, invalid, *selected, "--stage-dir", output], capture_output=True, text=True, timeout=180)
                if rejected.returncode == 0 or output.exists():
                    raise RuntimeError(f"Unproven PUBLIC configure graph accepted: {rejected.stderr}")
        print("PASS: PUBLIC configured graph retains target-local private headers; named selection, preview and negative cases")
    if case == "private-configured-graph":
        def private_snapshot(directory):
            return {file.relative_to(directory): file.read_bytes() for file in directory.rglob("*") if file.is_file()}
        contents = (staged / "Package.swift").read_text()
        if ({p["name"]: p["targets"] for p in manifest["products"]} != {"Root": ["Root"]} or
                'dependencies: ["Middle"]' not in contents or 'dependencies: ["Leaf"]' not in contents or
                (staged / "leaf/private/config.h").read_text() != "#define LEAF_VALUE 40\n" or
                (staged / "middle/private/config.h").read_text() != "#define MIDDLE_VALUE 1\n" or
                (staged / "SwiftPMHeaders/Leaf/module.modulemap").read_text() != "module Leaf {}\n" or
                (staged / "SwiftPMHeaders/Middle/module.modulemap").read_text() != "module Middle {}\n"):
            raise RuntimeError("Private configured graph must preserve two generated headers and hidden modules")
        if any((source / f"{node}/private/config.h").exists() for node in ("leaf", "middle")):
            raise RuntimeError("Private configured inference changed the original source")
        explicit = work / "private-configured-explicit"
        run(converter, source, target, "--auto-headers", "--generated-header", "leaf/private/config.h",
            "--generated-header", "middle/private/config.h", "--stage-dir", explicit)
        if private_snapshot(staged) != private_snapshot(explicit) or run(converter, source, target, "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("Default nested private graph differs from explicit staging or preview")
        all_products = work / "all"
        run(converter, source, "--stage-dir", all_products)
        all_manifest = (all_products / "Package.swift").read_text()
        for name in ("Root", "Middle", "Leaf"):
            if f'.library(name: "{name}"' not in all_manifest:
                raise RuntimeError("All-products discovery omitted a configured private dependency product")
        if run(converter, source, "--print-manifest", stdout=subprocess.PIPE).stdout != all_manifest:
            raise RuntimeError("All-products configured graph differs from preview")
        mixed_source = work / "mixed-source"
        shutil.copytree(source, mixed_source)
        recipe = mixed_source / "CMakeLists.txt"
        recipe.write_text(recipe.read_text().replace("target_link_libraries(Root PRIVATE Middle)", "target_link_libraries(Root PUBLIC Middle)"))
        mixed = work / "mixed"
        run(converter, mixed_source, "Root", "--stage-dir", mixed)
        mixed_manifest = (mixed / "Package.swift").read_text()
        if ('products: [.library(name: "Root", targets: ["Root"])]' not in mixed_manifest or
                '.headerSearchPath("SwiftPMPrivateHeaders/Leaf")' not in mixed_manifest or
                (mixed / "leaf/SwiftPMHeaders/Leaf/module.modulemap").read_text() != "module Leaf {}\n" or
                not (mixed / "middle/SwiftPMHeaders/Middle/middle_api.h").is_file() or
                run(converter, mixed_source, "Root", "--print-manifest", stdout=subprocess.PIPE).stdout != mixed_manifest):
            raise RuntimeError("Mixed single PUBLIC/PRIVATE configured graph lost its private leaf or public middle")
        for label in ("public-generated", "unlisted"):
            invalid = work / f"private-configured-{label}"
            shutil.copytree(source, invalid)
            recipe = invalid / "CMakeLists.txt"
            if label == "public-generated":
                recipe.write_text(recipe.read_text().replace("target_link_libraries(Root PRIVATE Middle)", "target_link_libraries(Root PUBLIC Middle)").replace(
                    'PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/middle/private"', 'PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/middle/private"'))
            else:
                with recipe.open("a") as file:
                    file.write('\nconfigure_file(leaf/private/config.h.in "${CMAKE_CURRENT_BINARY_DIR}/leaf/private/extra.h" @ONLY)\n')
            destination = work / f"private-configured-rejected-{label}"
            rejected = subprocess.run([converter, invalid, target, "--stage-dir", destination], capture_output=True, text=True, timeout=180)
            if rejected.returncode == 0 or destination.exists():
                raise RuntimeError(f"Unproven nested private header graph accepted: {rejected.stderr}")
        print("PASS: nested PRIVATE configured graph automatic staging matches explicit; unsupported graphs reject")
    if case == "configured-multi-product":
        def snapshot(directory):
            return {file.relative_to(directory): file.read_bytes()
                    for file in directory.rglob("*") if file.is_file()}
        contents = (staged / "Package.swift").read_text()
        if ({p["name"]: p["targets"] for p in manifest["products"]} !=
                {name: [name] for name in ("Left", "Right", "Plain")} or
                (staged / "left/include/left/configured.h").read_text() != "#define LEFT_CONFIGURED_VALUE 17\n" or
                (staged / "right/include/right/configured.h").read_text() != "#define RIGHT_CONFIGURED_VALUE 23\n"):
            raise RuntimeError("Independent configured products did not preserve their own generated inputs")
        if any((source / f"{name}/include/{name}/configured.h").exists() for name in ("left", "right")):
            raise RuntimeError("Conversion changed the original source tree")
        explicit = work / "configured-explicit"
        run(converter, source, "Left", "Right", "Plain", "--stage-dir", explicit)
        if snapshot(staged) != snapshot(explicit) or run(converter, source, "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("Default configured products differ from named selection or preview")
        subset = work / "configured-left"
        run(converter, source, "Left", "--stage-dir", subset)
        subset_manifest = (subset / "Package.swift").read_text()
        if ('.library(name: "Left"' not in subset_manifest or '.library(name: "Right"' in subset_manifest or
                not (subset / "left/include/left/configured.h").is_file() or
                (subset / "right/include/right/configured.h").exists()):
            raise RuntimeError("Named configured product leaked another product's generated inputs")
        for label, recipe in (
            ("unlisted", 'configure_file(left/configured.h.in "${CMAKE_CURRENT_BINARY_DIR}/left/include/extra.h" @ONLY)\n'),
            ("cross-product", 'target_include_directories(Plain PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/left/include")\n'),
        ):
            invalid = work / f"configured-{label}"
            shutil.copytree(source, invalid)
            with (invalid / "CMakeLists.txt").open("a") as file:
                file.write(recipe)
            destination = work / f"configured-rejected-{label}"
            rejected = subprocess.run([converter, invalid, "--stage-dir", destination],
                                      capture_output=True, text=True, timeout=180)
            if rejected.returncode == 0 or destination.exists():
                raise RuntimeError(f"Unproven configured header graph accepted: {rejected.stderr}")
        print("PASS: default independent configured products retain per-target headers, named selection and fail-closed cross-product proof")
    if case == "unlisted-configured-header":
        manifest = (staged / "Package.swift").read_text()
        relative = "generated/config.h"
        native = work / "native"
        run("cmake", "-S", source, "-B", native)
        if (native / relative).read_bytes() != (staged / relative).read_bytes():
            raise RuntimeError("Inferred header differs from native configure output")
        if list(staged.rglob("cmake2spm-configure-trace.jsonl")) or (source / relative).exists():
            raise RuntimeError("Configure trace leaked or source tree changed")
        for label, options in (
            ("named", [target]),
            ("inferred", [target, "--auto-configured-headers"]),
            ("explicit", [target, "--headers", "include", "--generated-header", relative]),
        ):
            output = work / label
            run(converter, source, *options, "--stage-dir", output)
            if ((output / "Package.swift").read_text() != manifest or
                    (output / relative).read_bytes() != (staged / relative).read_bytes()):
                raise RuntimeError(f"Unlisted configure output differs for {label}")
            if run(converter, source, *options, "--print-manifest", stdout=subprocess.PIPE).stdout != manifest:
                raise RuntimeError(f"Unlisted configure preview differs for {label}")
        for label, recipe in (
            ("duplicate", 'configure_file(config.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/config.h" @ONLY)'),
            ("overwrite", 'file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/config.h" "#define CONFIGURED_ANSWER 43\n")'),
            ("unlisted", 'file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/other.h" "/* unproven */")'),
        ):
            invalid = work / f"invalid-trace-{label}"
            shutil.copytree(source, invalid)
            with (invalid / "CMakeLists.txt").open("a") as file:
                file.write("\n" + recipe + "\n")
            for options in ([], [target, "--auto-configured-headers"]):
                destination = work / f"rejected-trace-{label}"
                result = subprocess.run([converter, invalid, *options, "--stage-dir", destination],
                                        capture_output=True, text=True, timeout=180)
                if result.returncode == 0 or destination.exists():
                    raise RuntimeError(f"Unproven trace output accepted: {label}")
        if {p.relative_to(source): p.read_bytes() for p in source.rglob("*") if p.is_file()} != original:
            raise RuntimeError("Original configure source changed")
        print("PASS: unlisted configured header matches native configure and all selections, invalid outputs rejected")
    if case == "configured-c-source":
        manifest = (staged / "Package.swift").read_text()
        native = work / "native"
        run("cmake", "-S", source, "-B", native)
        for relative in ("generated/sdk.c", "generated/sdk.h"):
            if (staged / relative).read_bytes() != (native / relative).read_bytes() or (source / relative).exists():
                raise RuntimeError("Configure-generated C input differs from native or modified the source")
        if not (staged / "SwiftPMHeaders/ConfiguredSourceSDK/sdk.h").is_file() or (staged / "SwiftPMHeaders/ConfiguredSourceSDK/sdk.c").exists():
            raise RuntimeError("Generated implementation was exported")
        explicit = work / "explicit"
        options = [target, "--generated-source", "generated/sdk.c", "--generated-header", "generated/sdk.h",
                   "--export-header", "generated/sdk.h"]
        run(converter, source, *options, "--stage-dir", explicit)
        if (explicit / "Package.swift").read_text() != manifest:
            raise RuntimeError("Explicit configured source differs")
        if run(converter, source, "--print-manifest", stdout=subprocess.PIPE).stdout != manifest:
            raise RuntimeError("Configured source preview differs")
        invalid = work / "invalid-configured-source"
        shutil.copytree(source, invalid)
        with (invalid / "CMakeLists.txt").open("a") as file:
            file.write('\nfile(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/extra.h" "/* unproven */")\n')
        destination = work / "rejected-configured-source"
        rejected = subprocess.run([converter, invalid, "--stage-dir", destination], text=True, capture_output=True, timeout=180)
        if rejected.returncode == 0 or destination.exists():
            raise RuntimeError("Unproven extra configure-generated input accepted")
        print("PASS: configured C source and public header match native configure and explicit staging")
    if case == "json-c-traced-private-header":
        public = staged / "SwiftPMHeaders/json_c"
        expected = {"arraylist.h", "debug.h", "json.h", "json_c_version.h", "json_config.h", "json_inttypes.h",
                    "json_object.h", "json_object_iterator.h", "json_patch.h", "json_pointer.h", "json_tokener.h",
                    "json_types.h", "json_util.h", "json_visit.h", "linkhash.h", "printbuf.h"}
        def snapshot(directory):
            return {p.relative_to(directory): p.read_bytes() for p in directory.rglob("*") if p.is_file()}
        if ({p.name for p in public.iterdir()} != expected or not (staged / "config.h").is_file() or
                any((public / name).read_bytes() != (staged / name).read_bytes() for name in expected) or
                snapshot(source) != original):
            raise RuntimeError("json-c installed header group or private configuration header mismatch")
        preview = [arg for arg in args if arg not in ("--stage-dir", staged)]
        named, explicit = work / "named", work / "explicit"
        run(*preview, target, "--stage-dir", named)
        manual = [*preview, target, "--module-name", "json_c"]
        for path in ("config.h", "json.h", "json_config.h"):
            manual += ["--generated-header", path]
        for name in sorted(expected):
            manual += ["--export-header", name]
        run(*manual, "--stage-dir", explicit)
        explicit_files = snapshot(explicit)
        explicit_files[Path("Package.swift")] = explicit_files[Path("Package.swift")].replace(b'name: "json_c",', b'name: "json-c",', 1)
        if (explicit_files != snapshot(staged) or snapshot(named) != snapshot(staged) or
                run(*preview, "--print-manifest", stdout=subprocess.PIPE).stdout != (staged / "Package.swift").read_text()):
            raise RuntimeError("json-c installed trace layout differs from explicit or preview")
        for label, recipe in {
            "unlisted": 'file(WRITE "${PROJECT_BINARY_DIR}/unknown.h" "/* unknown */")',
            "mutation": 'file(APPEND "${PROJECT_BINARY_DIR}/config.h" "/* modified */")',
            "other-library": 'add_library(Other STATIC arraylist.c)',
            "opaque-process": 'execute_process(COMMAND "${CMAKE_COMMAND}" -E echo unproven)',
            "child-mutation": 'file(APPEND "${PROJECT_BINARY_DIR}/config.h" "/* child */")',
        }.items():
            invalid = work / f"invalid-{label}"
            shutil.copytree(source, invalid, symlinks=True)
            cmake = invalid / ("doc/CMakeLists.txt" if label == "child-mutation" else "CMakeLists.txt")
            cmake.write_text(cmake.read_text() + "\n" + recipe + "\n")
            output = work / f"rejected-{label}"
            flags = [arg for arg in preview if isinstance(arg, str) and (arg.startswith("-D") or arg.startswith("--omit-"))]
            result = subprocess.run([converter, invalid, target, "--stage-exclude", "tests", "--stage-dir", output, *flags],
                                    capture_output=True, text=True, timeout=180)
            if result.returncode == 0 or output.exists():
                raise RuntimeError("Unproven json-c traced layout accepted: " + label + ": " + result.stderr)
        print("PASS: json-c exact installed public headers and unlisted configure-generated private header")
    if case == "utf8proc-included-data":
        public = staged / "SwiftPMHeaders/utf8proc"
        def snapshot(directory):
            return {p.relative_to(directory): p.read_bytes() for p in directory.rglob("*") if p.is_file()}
        if ({p.name for p in public.iterdir()} != {"utf8proc.h"} or
                (public / "utf8proc.h").read_bytes() != (source / "utf8proc.h").read_bytes() or
                (staged / "utf8proc_data.c").read_bytes() != (source / "utf8proc_data.c").read_bytes() or
                'sources: ["utf8proc.c"]' not in (staged / "Package.swift").read_text() or snapshot(source) != original):
            raise RuntimeError("utf8proc root installed header or included C data differs")
        preview = [arg for arg in args if arg not in ("--stage-dir", staged)]
        explicit = work / "explicit"
        run(*preview, target, "--export-header", "utf8proc.h", "--stage-dir", explicit)
        if snapshot(explicit) != snapshot(staged) or run(*preview, "--print-manifest", stdout=subprocess.PIPE).stdout != (staged / "Package.swift").read_text():
            raise RuntimeError("utf8proc inferred data-source layout differs from explicit or preview")
        print("PASS: utf8proc installed public header and included C data not separately compiled")
    if case == "libcbor-installed-directory":
        public = staged / "SwiftPMHeaders/cbor"
        generated = {"cbor/configuration.h": "cbor/configuration.h", "cbor/cbor_export.h": "src/cbor/cbor_export.h"}
        expected = {"cbor.h": "src/cbor.h", **generated}
        for header in (source / "src/cbor").rglob("*.h"):
            expected[header.relative_to(source / "src").as_posix()] = header.relative_to(source).as_posix()
        def snapshot(directory):
            return {p.relative_to(directory): p.read_bytes() for p in directory.rglob("*") if p.is_file()}
        modulemap = "module cbor {\n" + "".join(f'  header "{name}"\n' for name in sorted(expected)) + "  export *\n}\n"
        if ((public / "module.modulemap").read_text() != modulemap or
                {str(p) for p in snapshot(public)} != (set(expected) | {"module.modulemap"}) or
                any((public / relative).read_bytes() != (staged / origin).read_bytes() for relative, origin in expected.items()) or
                snapshot(source) != original or any((source / origin).exists() for origin in generated.values())):
            raise RuntimeError("libcbor directory installer or generated public header mismatch")
        preview = [arg for arg in args if arg not in ("--stage-dir", staged)]
        explicit, named = work / "explicit", work / "named"
        manual = [*preview, target]
        for path in generated.values():
            manual += ["--generated-header", path]
        for relative, origin in sorted(expected.items()):
            manual += ["--export-header", origin + "=" + relative]
        run(*manual, "--stage-dir", explicit)
        run(*preview, target, "--stage-dir", named)
        manual_files = snapshot(explicit)
        manual_files[Path("Package.swift")] = manual_files[Path("Package.swift")].replace(b'name: "cbor",', b'name: "libcbor",', 1)
        if (manual_files != snapshot(staged) or snapshot(named) != snapshot(staged) or
                run(*preview, "--print-manifest", stdout=subprocess.PIPE).stdout != (staged / "Package.swift").read_text()):
            raise RuntimeError("libcbor directory installed header inference differs from explicit or preview")
        for label, recipe in {
            "extra-filter": "",
            "unlisted-build": 'file(WRITE "${PROJECT_BINARY_DIR}/unknown.h" "/* unproven */")',
            "other-library": 'add_library(Other STATIC cbor.c)',
            "stage-shadow": 'file(WRITE "${CMAKE_CURRENT_SOURCE_DIR}/cbor/cbor_export.h" "/* shadow */")',
        }.items():
            invalid = work / f"invalid-{label}"
            shutil.copytree(source, invalid)
            cmake = invalid / "src/CMakeLists.txt"
            text = cmake.read_text()
            if recipe:
                cmake.write_text(text + "\n" + recipe + "\n")
            else:
                cmake.write_text(text.replace('PATTERN "*.h")', 'PATTERN "*.h" PATTERN "internal" EXCLUDE)'))
            if text == cmake.read_text():
                raise RuntimeError("libcbor invalid directory fixture changed")
            output = work / f"rejected-{label}"
            flags = [arg for arg in preview if isinstance(arg, str) and (arg.startswith("-D") or arg.startswith("--omit-"))]
            result = subprocess.run([converter, invalid, target, "--stage-dir", output, *flags],
                                    capture_output=True, text=True, timeout=180)
            if result.returncode == 0 or output.exists():
                raise RuntimeError("Unproven libcbor directory layout accepted: " + label + ": " + result.stderr)
        print("PASS: libcbor exact installed directory, generated headers and explicit equality")
    if case == "double-conversion-installed":
        public = staged / "SwiftPMHeaders/double_conversion"
        headers = {"bignum.h", "bignum-dtoa.h", "cached-powers.h", "diy-fp.h", "double-conversion.h",
                   "double-to-string.h", "fast-dtoa.h", "fixed-dtoa.h", "ieee.h", "string-to-double.h", "strtod.h", "utils.h"}
        def snapshot(directory):
            return {p.relative_to(directory): p.read_bytes() for p in directory.rglob("*") if p.is_file()}
        if ({p.name for p in public.iterdir()} != {"double-conversion"} or
                {p.name for p in (public / "double-conversion").iterdir()} != headers or
                any((public / "double-conversion" / name).read_bytes() != (source / "double-conversion" / name).read_bytes() for name in headers) or
                snapshot(source) != original):
            raise RuntimeError("double-conversion installed public header namespace was not preserved")
        preview = [arg for arg in args if arg not in ("--stage-dir", staged)]
        explicit = work / "explicit"
        manual = [arg for arg in preview if arg != "--auto-headers"]
        for name in sorted(headers):
            manual += ["--export-header", f"double-conversion/{name}=double-conversion/{name}"]
        run(*manual, "--stage-dir", explicit)
        if snapshot(explicit) != snapshot(staged) or run(*preview, "--print-manifest", stdout=subprocess.PIPE).stdout != (staged / "Package.swift").read_text():
            raise RuntimeError("double-conversion namespaced install differs from explicit or preview")
        flags = [arg for arg in preview if isinstance(arg, str) and arg.startswith("-D")]
        automatic = work / "auto"
        auto = [converter, source, *flags, "--preserve-native-link-libraries"]
        run(*auto, "--stage-dir", automatic)
        expected = snapshot(staged)
        expected[Path("Package.swift")] = expected[Path("Package.swift")].replace(b'name: "double_conversion",', b'name: "double-conversion",', 1)
        if platform.system() == "Darwin":
            expected[Path("Package.swift")] = expected[Path("Package.swift")].replace(b'.linkedLibrary("m", .when(platforms: [.linux]))', b'')
        if expected != snapshot(automatic) or run(*auto, "--print-manifest", stdout=subprocess.PIPE).stdout != (automatic / "Package.swift").read_text():
            raise RuntimeError("double-conversion automatic normalized product differs from named conversion")
        for label, recipe in {
            "wrong-install-path": "",
            "duplicate": 'install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/double-conversion/utils.h" DESTINATION include/double-conversion)',
            "additional-interface": 'target_include_directories(double-conversion PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/double-conversion")',
        }.items():
            invalid = work / f"invalid-{label}"
            shutil.copytree(source, invalid)
            cmake = invalid / "CMakeLists.txt"
            text = cmake.read_text()
            if recipe:
                cmake.write_text(text + "\n" + recipe + "\n")
            else:
                cmake.write_text(text.replace('DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/double-conversion"',
                                              'DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/other"'))
            if text == cmake.read_text():
                raise RuntimeError("double-conversion invalid layout fixture changed")
            output = work / f"rejected-{label}"
            result = subprocess.run([converter, invalid, "--stage-dir", output, *flags],
                                    capture_output=True, text=True, timeout=180)
            if result.returncode == 0 and (output / "SwiftPMHeaders/double_conversion/double-conversion").exists():
                raise RuntimeError("Unproven double-conversion namespace inferred: " + label)
        print("PASS: double-conversion exact installed public namespace and normalized automatic product")
    if case in {"tinyxml2-installed-cpp17", "tinyxml2-installed-cpp20"}:
        public = staged / "SwiftPMHeaders/tinyxml2"
        standard = "20" if case.endswith("20") else "17"
        def snapshot(directory):
            return {p.relative_to(directory): p.read_bytes() for p in directory.rglob("*") if p.is_file()}
        if ({p.name for p in public.iterdir()} != {"tinyxml2.h"} or
                (public / "tinyxml2.h").read_bytes() != (source / "tinyxml2.h").read_bytes() or snapshot(source) != original or
                f"cxxLanguageStandard: .cxx{standard}" not in (staged / "Package.swift").read_text()):
            raise RuntimeError("TinyXML-2 installed public header or C++ mode not preserved")
        preview = [arg for arg in args if arg not in ("--stage-dir", staged)]
        explicit, named = work / "explicit", work / "named"
        run(*preview, target, "--export-header", "tinyxml2.h", "--stage-dir", explicit)
        run(*preview, target, "--stage-dir", named)
        if (snapshot(explicit) != snapshot(named) or snapshot(explicit) != snapshot(staged) or
                run(*preview, "--print-manifest", stdout=subprocess.PIPE).stdout != (staged / "Package.swift").read_text()):
            raise RuntimeError("TinyXML-2 installed root header differs from explicit or preview")
        for label, recipe in {
            "duplicate": 'install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/tinyxml2.h" DESTINATION include/extra)',
            "unlisted": 'file(WRITE "${CMAKE_CURRENT_SOURCE_DIR}/private.hpp" "// not part of target")\ninstall(FILES "${CMAKE_CURRENT_SOURCE_DIR}/private.hpp" DESTINATION include/private)',
            "additional-interface": 'target_include_directories(tinyxml2 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/cmake")',
        }.items():
            invalid = work / f"invalid-{label}"
            shutil.copytree(source, invalid)
            cmake = invalid / "CMakeLists.txt"
            cmake.write_text(cmake.read_text() + "\n" + recipe + "\n")
            output = work / f"rejected-{label}"
            flags = [arg for arg in preview if isinstance(arg, str) and (arg.startswith("-D") or arg.startswith("--omit-"))]
            result = subprocess.run([converter, invalid, target, "--stage-dir", output, *flags],
                                    capture_output=True, text=True, timeout=180)
            if result.returncode == 0 and (output / "SwiftPMHeaders/tinyxml2/tinyxml2.h").exists():
                raise RuntimeError("Unproven TinyXML-2 installed C++ header inferred: " + label)
        print(f"PASS: TinyXML-2 C++{standard} root include converted to exact installed public header")
    if case == "lz4-installed-headers":
        public = staged / "SwiftPMHeaders/lz4_static"
        public_names = {"lz4.h", "lz4hc.h", "lz4frame.h", "lz4file.h", "lz4frame_static.h"}
        def snapshot(directory):
            return {p.relative_to(directory): p.read_bytes() for p in directory.rglob("*") if p.is_file()}
        if ({p.name for p in public.iterdir()} != public_names or
                any((public / name).read_bytes() != (source / "lib" / name).read_bytes() for name in public_names) or
                not (staged / "lib/xxhash.h").is_file() or snapshot(source) != original):
            raise RuntimeError("LZ4 did not preserve the installed headers and their exact local support closure")
        preview = [arg for arg in args if arg not in ("--stage-dir", staged)]
        explicit, named = work / "explicit", work / "named"
        manual = [*preview, target]
        for name in sorted(public_names):
            manual += ["--export-header", "lib/" + name]
        run(*manual, "--stage-dir", explicit)
        run(*preview, target, "--stage-dir", named)
        expected = snapshot(explicit)
        expected[Path("Package.swift")] = expected[Path("Package.swift")].replace(b'name: "lz4_static",', b'name: "LZ4",', 1)
        if (expected != snapshot(named) or expected != snapshot(staged) or
                run(*preview, "--print-manifest", stdout=subprocess.PIPE).stdout != (staged / "Package.swift").read_text()):
            raise RuntimeError("LZ4 installed header inference differs from explicit or preview")
        for label, recipe in {
            "duplicate": 'install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../../lib/lz4.h" DESTINATION include/other)',
            "foreign-header": 'install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../../programs/bench.h" DESTINATION include)',
            "other-library": 'add_library(Other STATIC "${CMAKE_CURRENT_SOURCE_DIR}/../../lib/lz4.c")',
            "other-include": 'target_include_directories(lz4_static PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../programs")',
        }.items():
            invalid = work / f"invalid-{label}"
            shutil.copytree(source, invalid)
            cmake = invalid / "build/cmake/CMakeLists.txt"
            cmake.write_text(cmake.read_text() + "\n" + recipe + "\n")
            output = work / f"rejected-{label}"
            flags = [arg for arg in preview if isinstance(arg, str) and (arg.startswith("-D") or arg.startswith("--omit-"))]
            result = subprocess.run([converter, invalid, target, "--cmake-source", "build/cmake", "--stage-dir", output, *flags],
                                    capture_output=True, text=True, timeout=180)
            # A legacy include-directory layout may still be generated; do
            # not infer a narrower public install group without ownership.
            if result.returncode == 0 and (output / "SwiftPMHeaders/lz4_static").exists():
                raise RuntimeError("Unproven LZ4 install header subset inferred: " + label)
        print("PASS: LZ4 installed public headers and literal support closure preserve private xxHash implementation")
    if case == "cjson-installed-graph":
        def snapshot(directory):
            return {p.relative_to(directory): p.read_bytes() for p in directory.rglob("*") if p.is_file()}
        expected = {"cjson": "cJSON.h", "cjson_utils": "cJSON_Utils.h"}
        def verify_headers(destination, names):
            auxiliary = destination / "SwiftPMHeaders"
            if {p.name for p in auxiliary.iterdir()} != set(names):
                raise RuntimeError("cJSON graph header owners differ")
            for name in names:
                path = auxiliary / name
                if {p.name for p in path.iterdir()} != {expected[name]} or (path / expected[name]).read_bytes() != (source / expected[name]).read_bytes():
                    raise RuntimeError("cJSON graph incorrectly attributed installed headers")
        verify_headers(staged, expected)
        preview = [arg for arg in args if arg not in ("--stage-dir", staged)]
        utils, base = work / "utils", work / "base"
        run(*preview, "cjson_utils", "--stage-dir", utils)
        run(*preview, "cjson", "--stage-dir", base)
        verify_headers(utils, expected)
        verify_headers(base, {"cjson"})
        for names, destination in (([], staged), (["cjson_utils"], utils), (["cjson"], base)):
            if run(*preview, *names, "--print-manifest", stdout=subprocess.PIPE).stdout != (destination / "Package.swift").read_text():
                raise RuntimeError("cJSON graph preview differs from staged selection")
        if (snapshot(source) != original or
                'dependencies: ["cjson"]' not in (utils / "Package.swift").read_text() or
                '.library(name: "cjson",' in (utils / "Package.swift").read_text() or
                'name: "cjson_utils"' in (base / "Package.swift").read_text()):
            raise RuntimeError("cJSON graph selection or source mutation incorrect")
        for label, recipe in {
            "duplicate-install": 'install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/cJSON.h" DESTINATION include/cjson)',
            "duplicate-owner": 'target_sources(cjson PRIVATE cJSON_Utils.h)',
            "missing-install": "",
            "private-link": "",
        }.items():
            invalid = work / f"invalid-{label}"
            shutil.copytree(source, invalid)
            cmake = invalid / "CMakeLists.txt"
            text = cmake.read_text()
            if recipe:
                cmake.write_text(text + "\n" + recipe + "\n")
            elif label == "missing-install":
                cmake.write_text(text.replace('install(FILES cJSON_Utils.h DESTINATION "${CMAKE_INSTALL_FULL_INCLUDEDIR}/cjson")', '# no Utils header install'))
            else:
                cmake.write_text(text.replace('target_link_libraries("${CJSON_UTILS_LIB}" "${CJSON_LIB}")',
                                             'target_link_libraries("${CJSON_UTILS_LIB}" PRIVATE "${CJSON_LIB}")'))
            if text == cmake.read_text():
                raise RuntimeError("cJSON graph negative fixture changed")
            output = work / ("rejected-" + label)
            flags = [arg for arg in preview if isinstance(arg, str) and (arg.startswith("-D") or arg.startswith("--omit-"))]
            result = subprocess.run([converter, invalid, "--stage-dir", output, *flags],
                                    capture_output=True, text=True, timeout=180)
            if result.returncode == 0 and (output / "SwiftPMHeaders/cjson_utils/cJSON_Utils.h").exists():
                raise RuntimeError("Unproven cJSON graph header ownership inferred: " + label)
        print("PASS: cJSON installed public header graph retains exact owners and selected dependency closure")
    if case == "cjson-installed-headers":
        public = staged / "SwiftPMHeaders/cjson"
        def snapshot(directory):
            return {p.relative_to(directory): p.read_bytes() for p in directory.rglob("*") if p.is_file()}
        if ({p.name for p in public.iterdir()} != {"cJSON.h"} or
                (public / "cJSON.h").read_bytes() != (source / "cJSON.h").read_bytes() or
                snapshot(source) != original):
            raise RuntimeError("cJSON inferred header missing, mutated or over-broad")
        preview = [arg for arg in args if arg not in ("--stage-dir", staged)]
        explicit, named = work / "explicit", work / "named"
        run(*preview, target, "--export-header", "cJSON.h", "--stage-dir", explicit)
        run(*preview, target, "--stage-dir", named)
        expected = snapshot(explicit)
        expected[Path("Package.swift")] = expected[Path("Package.swift")].replace(b'name: "cjson",', b'name: "cJSON",', 1)
        if (expected != snapshot(named) or expected != snapshot(staged) or
                run(*preview, "--print-manifest", stdout=subprocess.PIPE).stdout != (staged / "Package.swift").read_text()):
            raise RuntimeError("cJSON inferred installed header differs from explicit or preview")
        prefix = work / "custom-prefix"
        run(*preview, "-DCMAKE_INSTALL_PREFIX=/nonexistent/cmake2spm-prefix", "--stage-dir", prefix)
        if snapshot(prefix) != snapshot(staged):
            raise RuntimeError("cJSON non-default install prefix changed staged output")
        for label, recipe in {
            "duplicate-install": 'install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/cJSON.h" DESTINATION include/other)',
            "other-library": 'add_library(Other STATIC cJSON.c)',
            "out-of-prefix": "",
        }.items():
            invalid = work / f"invalid-{label}"
            shutil.copytree(source, invalid)
            cmake = invalid / "CMakeLists.txt"
            text = cmake.read_text()
            if recipe:
                cmake.write_text(text + "\n" + recipe + "\n")
            else:
                changed = text.replace('DESTINATION "${CMAKE_INSTALL_FULL_INCLUDEDIR}/cjson"',
                                       'DESTINATION "/outside-prefix/include/cjson"')
                if changed == text:
                    raise RuntimeError("cJSON installer fixture changed")
                cmake.write_text(changed)
            output = work / f"rejected-{label}"
            flags = [arg for arg in preview if isinstance(arg, str) and (arg.startswith("-D") or arg.startswith("--omit-"))]
            result = subprocess.run([converter, invalid, target, "--stage-dir", output, *flags],
                                    capture_output=True, text=True, timeout=180)
            # Legacy non-interface conversion may still produce an empty module;
            # no unproven public header must be exposed.
            if result.returncode == 0 and (output / "SwiftPMHeaders/cjson/cJSON.h").exists():
                raise RuntimeError("Unproven cJSON public installation inferred: " + label)
        print("PASS: cJSON installed source header and native link inferred without an interface include path")
    if case == "jansson-installed-headers":
        generated = ["include/jansson.h", "include/jansson_config.h", "private_include/jansson_private_config.h"]
        public = ["src/jansson.h", "include/jansson_config.h"]
        exports = staged / "SwiftPMHeaders" / target
        def snapshot(directory):
            return {p.relative_to(directory): p.read_bytes() for p in directory.rglob("*") if p.is_file()}
        if ({p.name for p in exports.iterdir()} != {Path(p).name for p in public} or
                any((exports / Path(p).name).read_bytes() != (staged / p).read_bytes() for p in public) or
                (staged / generated[0]).read_bytes() != (staged / public[0]).read_bytes() or
                any((source / p).exists() for p in generated) or snapshot(source) != original):
            raise RuntimeError("Jansson mirrored install layout did not preserve public and private headers")
        preview = [arg for arg in args if arg not in ("--stage-dir", staged)]
        explicit = work / "explicit"
        manual = [*preview, target]
        for p in generated:
            manual += ["--generated-header", p]
        for p in public:
            manual += ["--export-header", p]
        run(*manual, "--stage-dir", explicit)
        if (snapshot(explicit) != snapshot(staged) or
                run(*preview, target, "--print-manifest", stdout=subprocess.PIPE).stdout != (staged / "Package.swift").read_text()):
            raise RuntimeError("Jansson inferred header layout differs from explicit staging")
        for label, recipe in {
            "changed-copy": 'file(APPEND "${CMAKE_CURRENT_BINARY_DIR}/include/jansson.h" "/* changed */")',
            "unlisted": 'file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/private_include/unknown.h" "/* unknown */")',
            "missing-install": "",
            "shadow": 'file(MAKE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include")',
            "other-library": 'add_library(Other STATIC src/value.c)',
        }.items():
            invalid = work / f"invalid-{label}"
            shutil.copytree(source, invalid)
            # Disable installation explicitly rather than depending on build membership.
            if label == "missing-install":
                (invalid / "CMakeLists.txt").write_text((invalid / "CMakeLists.txt").read_text().replace(
                    'if (JANSSON_INSTALL)', 'if (FALSE)'))
            else:
                with (invalid / "CMakeLists.txt").open("a") as f:
                    f.write("\n" + recipe + "\n")
            output = work / f"rejected-{label}"
            flags = [arg for arg in preview if isinstance(arg, str) and (arg.startswith("-D") or arg.startswith("--omit-"))]
            result = subprocess.run([converter, invalid, target, "--stage-dir", output, *flags],
                                    capture_output=True, text=True, timeout=180)
            if result.returncode == 0 or output.exists():
                raise RuntimeError("Invalid Jansson mirrored layout accepted: " + label + ": " + result.stderr)
        print("PASS: Jansson exact installed public headers, private configuration, explicit equality and negative layouts")
    if case in {"miniz-installed-headers", "cmark-installed-headers"}:
        is_miniz = case == "miniz-installed-headers"
        expected = ["miniz.h", "miniz_common.h", "miniz_tdef.h", "miniz_tinfl.h", "miniz_zip.h", "miniz_export.h"] if is_miniz else [
            "src/cmark.h", "src/cmark_export.h", "src/cmark_version.h"]
        generated = ["miniz_export.h"] if is_miniz else ["src/cmark_export.h", "src/cmark_version.h"]
        exported = staged / "SwiftPMHeaders" / target
        contents = (staged / "Package.swift").read_text()
        if ({p.name for p in exported.iterdir()} != {Path(p).name for p in expected} or
                any((exported / Path(p).name).read_bytes() != (staged / p).read_bytes() for p in expected) or
                any((source / p).exists() for p in generated) or
                {file.relative_to(source): file.read_bytes() for file in source.rglob("*") if file.is_file()} != original):
            raise RuntimeError("Inferred public install group did not preserve header bytes or changed source")
        explicit = work / "explicit"
        preview = [arg for arg in args if arg not in ("--stage-dir", staged, target)]
        manual = [*preview, target]
        for p in generated:
            manual += ["--generated-header", p]
        for p in expected:
            manual += ["--export-header", p]
        run(*manual, "--stage-dir", explicit)
        def snapshot(directory):
            return {file.relative_to(directory): file.read_bytes() for file in directory.rglob("*") if file.is_file()}
        requested = [] if is_miniz else [target]
        if run(*preview, *requested, "--print-manifest", stdout=subprocess.PIPE).stdout != contents or snapshot(explicit) != snapshot(staged):
            raise RuntimeError("Inferred install header group differs from explicit conversion")
        for label, recipe in {
            "extra-install": 'install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/' + ("miniz.h" if is_miniz else "cmark.h") + '" DESTINATION include)\n',
            "unlisted": 'file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/unknown.inc" "/* unknown */")\n',
            "metadata": 'file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/unlisted.cmake" "# not installed metadata")\n',
            "shadow": 'file(WRITE "${CMAKE_CURRENT_SOURCE_DIR}/' + ("miniz_export.h" if is_miniz else "cmark_export.h") + '" "/* shadow */")\n',
            "other-library": 'add_library(Other STATIC ' + ("miniz.c" if is_miniz else "blocks.c") + ')\n',
        }.items():
            invalid = work / f"invalid-{label}"
            shutil.copytree(source, invalid)
            recipe_file = invalid / ("CMakeLists.txt" if is_miniz else "src/CMakeLists.txt")
            with recipe_file.open("a") as file:
                file.write("\n" + recipe)
            output = work / f"rejected-{label}"
            flags = [arg for arg in preview if isinstance(arg, str) and (arg.startswith("-D") or arg.startswith("--omit-"))]
            selected = [target] if label == "other-library" else requested
            result = subprocess.run([converter, invalid, *selected, "--stage-dir", output, *flags],
                                    capture_output=True, text=True, timeout=180)
            if result.returncode == 0 or output.exists():
                raise RuntimeError("Invalid installed header ownership or inputs accepted: " + result.stderr)
        print(f"PASS: {target} inferred exact public installed headers and configured bytes, explicit equality and negative layouts")
    if case == "miniz-amalgamation":
        contents = (staged / "Package.swift").read_text()
        preview = [arg for arg in args if arg not in ("--stage-dir", staged)]
        def miniz_tree(directory):
            return {file.relative_to(directory): file.read_bytes() for file in directory.rglob("*") if file.is_file()}
        if ('.headerSearchPath("amalgamation")' not in contents or
                'sources: ["amalgamation/miniz.c"]' not in contents or
                'publicHeadersPath: "SwiftPMHeaders/miniz"' not in contents or
                (staged / "amalgamation/miniz.c").stat().st_size <= (source / "miniz.c").stat().st_size or
                (staged / "SwiftPMHeaders/miniz/miniz.h").read_bytes() != (staged / "amalgamation/miniz.h").read_bytes() or
                miniz_tree(source) != original or (staged / "amalgamation/examples").exists()):
            raise RuntimeError("Inferred miniz inputs did not retain exact configure-time source and separate public header")
        named = work / "named"
        explicit = work / "explicit"
        run(*preview, target, "--stage-dir", named)
        run(*preview, target, "--generated-header", "amalgamation/miniz.h", "--generated-source",
            "amalgamation/miniz.c", "--export-header", "amalgamation/miniz.h", "--stage-dir", explicit)
        if (run(*preview, "--print-manifest", stdout=subprocess.PIPE).stdout != contents or
                miniz_tree(staged) != miniz_tree(named) or miniz_tree(staged) != miniz_tree(explicit)):
            raise RuntimeError("Automatic miniz output differs from explicit staging or preview")
        for label, recipe in {
            "unlisted": '\nfile(WRITE "${CMAKE_CURRENT_BINARY_DIR}/amalgamation/extra.h" "/* unknown */")\n',
            "utility": '\nadd_dependencies(miniz create_zip)\n',
            "shadow": '\nfile(MAKE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/amalgamation")\n',
        }.items():
            invalid = work / f"invalid-miniz-{label}"
            shutil.copytree(source, invalid)
            with (invalid / "CMakeLists.txt").open("a") as file:
                file.write(recipe)
            output = work / f"rejected-miniz-{label}"
            r = subprocess.run([converter, invalid, "--stage-dir", output,
                                *[arg for arg in preview if isinstance(arg, str) and (arg.startswith("-D") or arg == "--omit-standard-flags")]],
                               capture_output=True, text=True, timeout=180)
            if r.returncode == 0 or output.exists():
                raise RuntimeError(f"Unproven configured C source layout accepted: {r.stderr}")
        print("PASS: miniz configured C and public header automatically inferred; exact explicit bytes and negative layouts verified")
    if case == "libyaml-configure-trace":
        contents = (staged / "Package.swift").read_text()
        preview = [arg for arg in args if arg not in ("--stage-dir", staged)]
        if (run(*preview, "--print-manifest", stdout=subprocess.PIPE).stdout != contents or
                'publicHeadersPath: "include"' not in contents or "config.h" in contents or
                not (staged / "include/config.h").is_file() or (source / "include/config.h").exists() or
                list(staged.rglob("cmake2spm-configure-trace.jsonl"))):
            raise RuntimeError("Libyaml configure trace did not infer the unlisted header correctly")
        explicit = work / "explicit"
        explicit_args = [arg for arg in preview if arg != "--auto-configured-headers"]
        run(*explicit_args, "--headers", "include", "--generated-header", "include/config.h", "--stage-dir", explicit)
        def contents_of(directory):
            return {file.relative_to(directory): file.read_bytes() for file in directory.rglob("*") if file.is_file()}
        if contents_of(explicit) != contents_of(staged) or contents_of(source) != original:
            raise RuntimeError("Inferred libyaml differs from explicit staging or modified original source")
        for label, extra in (("ordinary", []), ("named", [target])):
            output = work / label
            args_without_target = [arg for arg in preview if arg not in (target, "--auto-configured-headers")]
            run(*args_without_target, *extra, "--stage-dir", output)
            if contents_of(output) != contents_of(staged):
                raise RuntimeError("Default libyaml inference differs from explicit trace proof")
            if run(*args_without_target, *extra, "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
                raise RuntimeError("Default libyaml preview differs from explicit trace proof")
        print("PASS: ordinary libyaml discovery needs no target or header option")
        for label, recipe in {
            "unlisted": '\nfile(WRITE "${CMAKE_CURRENT_BINARY_DIR}/include/unknown.h" "/* unknown */")\n',
            "duplicate": '\nconfigure_file(cmake/config.h.in "${CMAKE_CURRENT_BINARY_DIR}/include/config.h")\n',
            "overwrite": '\nfile(WRITE "${CMAKE_CURRENT_BINARY_DIR}/include/config.h" "/* overwritten */")\n',
        }.items():
            invalid = work / f"invalid-yaml-{label}"
            shutil.copytree(source, invalid)
            with (invalid / "CMakeLists.txt").open("a") as file:
                file.write(recipe)
            output = work / f"rejected-yaml-{label}"
            for extra in ([target, "--auto-configured-headers"], []):
                rejected = subprocess.run([converter, invalid, *extra, "--stage-dir", output,
                                          *[arg for arg in preview if isinstance(arg, str) and arg.startswith("-D")]],
                                          capture_output=True, text=True, timeout=180)
                if rejected.returncode == 0 or output.exists():
                    raise RuntimeError(f"Unproven configure trace input accepted: {rejected.stderr}")
        multi = work / "invalid-yaml-multiple-owners"
        shutil.copytree(source, multi)
        with (multi / "CMakeLists.txt").open("a") as file:
            file.write("\nadd_library(Other STATIC src/api.c)\ntarget_include_directories(Other PUBLIC include)\n")
        for extra in ([], [target]):
            output = work / "rejected-yaml-multiple-owners"
            rejected = subprocess.run([converter, multi, *extra, "--stage-dir", output,
                                      *[arg for arg in preview if isinstance(arg, str) and arg.startswith("-D")]],
                                      capture_output=True, text=True, timeout=180)
            if rejected.returncode == 0 or output.exists():
                raise RuntimeError(f"Default trace accepted ambiguous header ownership: {rejected.stderr}")
        print("PASS: real libyaml unlisted configure_file header inferred; preview, explicit staging and negative cases verified")
    if case == "libogg-configured-headers":
        contents = (staged / "Package.swift").read_text()
        preview = [arg for arg in args if arg not in ("--stage-dir", staged)]
        if (run(*preview, "--print-manifest", stdout=subprocess.PIPE).stdout != contents or
                'publicHeadersPath: "include"' not in contents or "config_types.h" in contents or
                not (staged / "include/ogg/config_types.h").is_file() or (source / "include/ogg/config_types.h").exists()):
            raise RuntimeError("libogg did not infer its merged source/build include directory and configured header")
        explicit = work / "explicit"
        explicit_args = [arg for arg in preview if arg != "--auto-configured-headers"]
        run(*explicit_args, "--headers", "include", "--generated-header", "include/ogg/config_types.h", "--stage-dir", explicit)
        if ({file.relative_to(explicit): file.read_bytes() for file in explicit.rglob("*") if file.is_file()} !=
                {file.relative_to(staged): file.read_bytes() for file in staged.rglob("*") if file.is_file()}):
            raise RuntimeError("Automatic libogg output differs from explicit staging")
        if original != {file.relative_to(source): file.read_bytes() for file in source.rglob("*") if file.is_file()}:
            raise RuntimeError("Conversion modified the original libogg source")
        ordinary = work / "ordinary"
        ordinary_args = [arg for arg in preview if arg not in (target, "--auto-configured-headers")]
        run(*ordinary_args, "--stage-dir", ordinary)
        if ({file.relative_to(ordinary): file.read_bytes() for file in ordinary.rglob("*") if file.is_file()} !=
                {file.relative_to(staged): file.read_bytes() for file in staged.rglob("*") if file.is_file()}):
            raise RuntimeError("Default libogg discovery differs from explicit configure-header inference")
        print("PASS: ordinary libogg discovery needs no target or configure-header option")
        print("PASS: real libogg automatically inferred configured header and merged public includes; explicit staging matches")
    if case == "configured-header-build-include":
        preview = [arg for arg in args if arg not in ("--stage-dir", staged)]
        if (run(*preview, "--print-manifest", stdout=subprocess.PIPE).stdout != (staged / "Package.swift").read_text() or
                (staged / "private/configured.h").read_text() != "#define CONFIGURED_ANSWER 42\n" or
                (source / "private/configured.h").exists() or (source / "utility-ran").exists() or
                (staged / "utility-ran").exists()):
            raise RuntimeError("Build-only configured header must be mirrored without executing the utility")
        print("PASS: configured-header-build-include preview and exact staged input match; utility not executed")
    if case == "build-header-utility":
        manifest = (staged / "Package.swift").read_text()
        header = "generated/version.h"
        native = work / "native"
        run("cmake", "-S", source, "-B", native)
        run("cmake", "--build", native, "--target", "GeneratedSDK")
        if (native / header).read_bytes() != (staged / header).read_bytes():
            raise RuntimeError("Staged generated header differs from native CMake")
        base = [converter, source, target, "--headers", "include"]
        explicit = work / "explicit"
        run(*base, "--build-header", "generate_version=generated/version.h", "--stage-dir", explicit)
        if ((explicit / "Package.swift").read_text() != manifest or
                (explicit / header).read_bytes() != (staged / header).read_bytes()):
            raise RuntimeError("Explicit and inferred header utility outputs differ")
        preview = run(*base, "--build-header-utility", "generate_version", "--print-manifest",
                      stdout=subprocess.PIPE).stdout
        if preview != manifest:
            raise RuntimeError("Header utility preview differs")
        for label, options in (("no-opt-in", []), ("wrong-utility", ["--build-header-utility", "missing"]),
                               ("wrong-output", ["--build-header", "generate_version=generated/missing.h"])):
            destination = work / label
            rejected = subprocess.run([*base, *options, "--stage-dir", destination],
                                      capture_output=True, text=True, timeout=180)
            if rejected.returncode == 0 or destination.exists():
                raise RuntimeError(f"Unproven utility accepted: {label}")
        if {p.relative_to(source): p.read_bytes() for p in source.rglob("*") if p.is_file()} != original:
            raise RuntimeError("Header utility modified the original input source")
        mutating = work / "mutating-source"
        shutil.copytree(source, mutating)
        with (mutating / "generate.cmake").open("a") as file:
            file.write('file(WRITE "${CMAKE_CURRENT_LIST_DIR}/unexpected" "changed")\n')
        destination = work / "mutating-rejected"
        rejected = subprocess.run([converter, mutating, target, "--headers", "include", "--build-header-utility",
                                   "generate_version", "--stage-dir", destination],
                                  capture_output=True, text=True, timeout=180)
        if (rejected.returncode == 0 or destination.exists() or (mutating / "unexpected").exists() or
                "changed source files or CMake File API metadata" not in rejected.stderr):
            raise RuntimeError("Header utility source mutation was not isolated and rejected")
        print("PASS: named build header utility output matches native CMake and explicit staging")
    if case == "libpng-build-header-utility":
        contents = (staged / "Package.swift").read_text()
        configured = (staged / "pnglibconf.h").read_bytes()
        prefix = (staged / "pngprefix.h").read_bytes()
        exports = staged / "SwiftPMHeaders/PNG"
        if (not re.search(rb"#define PNG_ZLIB_VERNUM 0x[0-9a-fA-F]+", configured) or not prefix or
                (exports / "pnglibconf.h").read_bytes() != configured or
                {file.name for file in exports.iterdir()} != {"png.h", "pngconf.h", "pnglibconf.h"} or
                '.linkedLibrary("z"), .linkedLibrary("m")' not in contents or "unsafeFlags" in contents):
            raise RuntimeError("Real AWK header output and native links must be preserved, not the fallback")
        preview = [arg for arg in args if arg not in ("--stage-dir", staged)]
        for generator in ("Ninja", "Unix Makefiles"):
            if run(*preview, "--print-manifest", stdout=subprocess.PIPE,
                   env=dict(os.environ, CMAKE_GENERATOR=generator)).stdout != contents:
                raise RuntimeError(f"Actual libpng header utility preview differs with {generator}")
        inferred = work / "libpng-inferred-utility"
        inferred_args = [arg for arg in preview if not str(arg).startswith("--build-header=")]
        inferred_args += ["--build-header-utility=png_genfiles"]
        run(*inferred_args, "--stage-dir", inferred)
        if ({file.relative_to(inferred): file.read_bytes() for file in inferred.rglob("*") if file.is_file()} !=
                {file.relative_to(staged): file.read_bytes() for file in staged.rglob("*") if file.is_file()}):
            raise RuntimeError("Inferred libpng utility outputs differ from the explicit staged package")
        if run(*inferred_args, "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("Inferred libpng utility preview differs from the explicit manifest")
        print("PASS: libpng named utility infers both generated headers and matches explicit staging exactly")
        for label, rejected_args, diagnostic in (
            ("missing-header", [arg for arg in preview if arg != "--build-header=png_genfiles=pngprefix.h"],
             "Generated input is not an explicitly staged header or C source"),
            ("wrong-utility", ["--build-header=png_genprebuilt=pnglibconf.h" if arg == "--build-header=png_genfiles=pnglibconf.h" else arg for arg in preview],
             "direct add_dependencies target"),
        ):
            destination = work / f"libpng-built-rejected-{label}"
            rejected = subprocess.run([*rejected_args, "--stage-dir", destination],
                                      capture_output=True, text=True, timeout=180)
            if rejected.returncode == 0 or destination.exists() or diagnostic not in rejected.stderr:
                raise RuntimeError(f"libpng build-header missing proof unexpectedly accepted: {rejected.stderr}")
        after = {file.relative_to(source): file.read_bytes() for file in source.rglob("*") if file.is_file()}
        if after != original:
            raise RuntimeError("Header utility modified the original libpng project")
        print("PASS: real libpng AWK utility graph executes only explicit header generation; missing proof rejected")
    if case == "libpng-configured-header-utility":
        contents = (staged / "Package.swift").read_text()
        if ('.linkedLibrary("z"), .linkedLibrary("m")' not in contents or "unsafeFlags" in contents or
                '.define("PNG_INTEL_SSE_OPT", to: "0")' not in contents or "/usr/" in contents):
            raise RuntimeError("Expected native libpng sources, explicit hardware mode and system linkage")
        configured = (source / "scripts/pnglibconf.h.prebuilt").read_bytes()
        exports = staged / "SwiftPMHeaders/PNG"
        if ((staged / "pnglibconf.h").read_bytes() != configured or
                (exports / "pnglibconf.h").read_bytes() != configured or
                {file.name for file in exports.iterdir()} != {"png.h", "pngconf.h", "pnglibconf.h"}):
            raise RuntimeError("libpng's configured header or exact public header set changed")
        preview = [arg for arg in args if arg not in ("--stage-dir", staged)]
        if run(*preview, "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("libpng preview differs from staged manifest")
        for label, removed, diagnostic in (
            ("undeclared-utility", "--prebuilt-header=png_genfiles=pnglibconf.h", "Unsupported non-link build dependency"),
            ("unstaged-header", "--generated-header=pnglibconf.h", "Prebuilt header must already exist"),
        ):
            destination = work / f"libpng-rejected-{label}"
            rejected = subprocess.run([*[arg for arg in preview if arg != removed], "--stage-dir", destination],
                                      capture_output=True, text=True, timeout=180)
            if rejected.returncode == 0 or destination.exists() or diagnostic not in rejected.stderr:
                raise RuntimeError(f"libpng missing proof unexpectedly accepted: {rejected.stderr}")
        after = {file.relative_to(source): file.read_bytes() for file in source.rglob("*") if file.is_file()}
        if after != original:
            raise RuntimeError("Conversion modified the original libpng project")
        print("PASS: pinned libpng configured header and named utility provenance preserved; missing proof rejected")
    if case == "libspng-native-zlib":
        contents = (staged / "Package.swift").read_text()
        if ('.linkedLibrary("z"), .linkedLibrary("m")' not in contents or
                '.define("SPNG_STATIC")' not in contents or '.gnu99' not in contents or
                "unsafeFlags" in contents or "/usr/" in contents):
            raise RuntimeError("libspng must keep the native library order, static definition and C99 mode")
        if {p["name"]: p["targets"] for p in manifest["products"]} != {"spng_static": ["spng_static"]}:
            raise RuntimeError("Unexpected real libspng product graph")
        preview = [arg for arg in args if arg not in ("--stage-dir", staged)]
        if run(*preview, "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("libspng automatic preview differs from staged manifest")
        selected = [converter, source, "spng_static", "--print-manifest",
                    *[arg for arg in args[4:] if arg not in ("-DSPNG_SHARED=OFF", "-DBUILD_EXAMPLES=OFF")]]
        if run(*selected, stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("Selecting the static target must match discovery with shared/example targets disabled")
        for name, fragment in (("unknown", "${MATH_LIBRARY} custom"),
                               ("duplicate", "${MATH_LIBRARY} -lm")):
            negative = work / f"reject-libspng-{name}"
            shutil.copytree(source, negative)
            cmake_file = negative / "CMakeLists.txt"
            before = cmake_file.read_text()
            changed = before.replace("PRIVATE ${MATH_LIBRARY}", "PRIVATE " + fragment)
            if changed == before:
                raise RuntimeError("The pinned libspng link input changed")
            cmake_file.write_text(changed)
            destination = work / f"reject-libspng-output-{name}"
            rejected = subprocess.run([converter, negative, "--stage-dir", destination, *args[4:]],
                                      capture_output=True, text=True, timeout=180)
            if rejected.returncode == 0 or destination.exists() or "Unsupported imported CMake dependency" not in rejected.stderr:
                raise RuntimeError(f"Unproven libspng link input accepted: {rejected.stderr}")
        after = {file.relative_to(source): file.read_bytes()
                 for file in source.rglob("*") if file.is_file()}
        if after != original:
            raise RuntimeError("libspng conversion modified the upstream source")
        print("PASS: unmodified pinned libspng automatic zlib/math manifest and preview match")
    if case == "native-zlib":
        contents = (staged / "Package.swift").read_text()
        if contents.count('.linkedLibrary("z")') != 1 or "unsafeFlags" in contents or "/usr/" in contents:
            raise RuntimeError("Expected a single portable native zlib setting")
        if {p["name"]: p["targets"] for p in manifest["products"]} != {"ZlibSDK": ["ZlibSDK"]}:
            raise RuntimeError("Unexpected zlib product graph")
        preview = [arg for arg in args if arg not in ("--stage-dir", staged)]
        if run(*preview, "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("Native zlib staged and preview manifest differ")
        for name, change in (
            ("public", ("target_link_libraries(ZlibSDK PRIVATE", "target_link_libraries(ZlibSDK PUBLIC")),
            ("custom-def", ("add_library(ZlibSDK STATIC", "set_target_properties(ZLIB::ZLIB PROPERTIES INTERFACE_COMPILE_DEFINITIONS CUSTOM_ZLIB=1)\nadd_library(ZlibSDK STATIC")),
        ):
            rejected_source = work / f"reject-{name}"
            shutil.copytree(source, rejected_source)
            cmake_file = rejected_source / "CMakeLists.txt"
            cmake_file.write_text(cmake_file.read_text().replace(*change))
            destination = work / f"reject-output-{name}"
            rejected = subprocess.run([converter, rejected_source, "--stage-dir", destination, *args[4:]],
                                      text=True, capture_output=True, timeout=180)
            if rejected.returncode == 0 or destination.exists() or "Unsupported imported CMake dependency" not in rejected.stderr:
                raise RuntimeError(f"Unproven automatic native zlib accepted: {rejected.stderr}")
        # A selected static library may coexist with ordinary shared
        # libraries and executables. CMake's generated build-tree rpath
        # changes with the temporary configure directory, not the graph.
        shared_source = work / "with-shared-and-executable"
        shutil.copytree(source, shared_source)
        (shared_source / "example.c").write_text("int main(void) { return 0; }\n")
        (shared_source / "unrelated.txt.in").write_text("ordinary configure\n")
        with (shared_source / "CMakeLists.txt").open("a") as file:
            file.write('\nconfigure_file(unrelated.txt.in "${CMAKE_CURRENT_BINARY_DIR}/unrelated.txt" @ONLY)\n'
                       "add_library(shared SHARED compression.c)\n"
                       "target_include_directories(shared PRIVATE include)\n"
                       "target_link_libraries(shared PRIVATE ZLIB::ZLIB)\n"
                       "add_executable(example example.c)\n"
                       "target_link_libraries(example PRIVATE shared)\n")
        selected = [converter, shared_source, "ZlibSDK", "--print-manifest", *args[4:]]
        if run(*selected, stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("Shared/executable build rpath changed selected static manifest")
        with (shared_source / "CMakeLists.txt").open("a") as file:
            file.write("\nif(CMAKE_PROJECT_TOP_LEVEL_INCLUDES)\n"
                       " set_target_properties(example PROPERTIES BUILD_RPATH /cmake2spm-unproven-rpath)\nendif()\n")
        rejected = subprocess.run(selected, capture_output=True, text=True, timeout=180)
        if rejected.returncode == 0 or "Normal CMake target graph differs" not in rejected.stderr:
            raise RuntimeError(f"Hook-dependent rpath accepted: {rejected.stderr}")
        # The inspection hook must not alter the evaluated original project.
        hook_source = work / "reject-hook-dependent"
        shutil.copytree(source, hook_source)
        with (hook_source / "CMakeLists.txt").open("a") as file:
            file.write("\nif(CMAKE_PROJECT_TOP_LEVEL_INCLUDES)\n"
                       " target_compile_definitions(ZlibSDK PRIVATE HOOK_CHANGED=1)\nendif()\n")
        hook_output = work / "reject-hook-output"
        rejected = subprocess.run([converter, hook_source, "--stage-dir", hook_output, *args[4:]],
                                  text=True, capture_output=True, timeout=180)
        if rejected.returncode == 0 or hook_output.exists() or "Normal CMake target graph differs from the native zlib probe replay" not in rejected.stderr:
            raise RuntimeError(f"Hook-dependent native zlib graph accepted: {rejected.stderr}")
        # An imported location can change without changing a static library's
        # File API graph. Refuse a hook that hides the original custom archive.
        location_source = work / "reject-hook-location"
        shutil.copytree(source, location_source)
        (location_source / "libcustom.a").write_bytes(b"!<arch>\n")
        with (location_source / "CMakeLists.txt").open("a") as file:
            file.write("\nif(NOT CMAKE_PROJECT_TOP_LEVEL_INCLUDES)\n"
                       " set_target_properties(ZLIB::ZLIB PROPERTIES IMPORTED_LOCATION_RELEASE "
                       '\"${CMAKE_CURRENT_SOURCE_DIR}/libcustom.a\")\nendif()\n')
        location_output = work / "reject-location-output"
        rejected = subprocess.run([converter, location_source, "--stage-dir", location_output, *args[4:]],
                                  text=True, capture_output=True, timeout=180)
        if rejected.returncode == 0 or location_output.exists() or "Unsupported imported CMake dependency" not in rejected.stderr:
            raise RuntimeError(f"Hook-dependent imported zlib location accepted: {rejected.stderr}")
        # Force CMake to resolve an unrelated archive with the same imported
        # target name. The converter must not substitute the native zlib.
        rejected_source = work / "reject-custom"
        shutil.copytree(source, rejected_source)
        (rejected_source / "custom").mkdir()
        (rejected_source / "custom/zlib.h").write_text('#define ZLIB_VERSION "1.0.0"\n')
        (rejected_source / "custom/libz.a").write_bytes(b"!<arch>\n")
        rejected_output = work / "reject-custom-output"
        rejected = subprocess.run([converter, rejected_source, "--stage-dir", rejected_output,
                                   f"-DZLIB_INCLUDE_DIR={rejected_source / 'custom'}",
                                   f"-DZLIB_LIBRARY_RELEASE={rejected_source / 'custom/libz.a'}"],
                                  text=True, capture_output=True, timeout=180)
        if rejected.returncode == 0 or rejected_output.exists() or "Unsupported imported CMake dependency" not in rejected.stderr:
            raise RuntimeError(f"Custom zlib was silently replaced: {rejected.stderr}")
        # An alternate Debug archive must also be rejected when the
        # selected configuration uses the native Release library.
        debug_source = work / "reject-debug-zlib"
        shutil.copytree(rejected_source, debug_source)
        cmake_file = debug_source / "CMakeLists.txt"
        cmake_file.write_text(cmake_file.read_text().replace("add_library(ZlibSDK STATIC",
            'set_property(TARGET ZLIB::ZLIB APPEND PROPERTY IMPORTED_CONFIGURATIONS DEBUG)\n'
            'set_target_properties(ZLIB::ZLIB PROPERTIES IMPORTED_LOCATION_DEBUG "${CMAKE_CURRENT_SOURCE_DIR}/custom/libz.a")\n'
            'add_library(ZlibSDK STATIC'))
        debug_output = work / "reject-debug-output"
        rejected = subprocess.run([converter, debug_source, "--stage-dir", debug_output, *args[4:]],
                                  text=True, capture_output=True, timeout=180)
        if rejected.returncode == 0 or debug_output.exists() or "Unsupported imported CMake dependency" not in rejected.stderr:
            raise RuntimeError(f"Alternate Debug zlib was silently replaced: {rejected.stderr}")
        print("PASS: automatic native zlib preview matches and custom/PUBLIC imports are rejected")
    if case in MIXED_CASES:
        if any((tree / "version/generator-ran.txt").exists() for tree in (source, staged)):
            raise RuntimeError("CMake version generator unexpectedly ran")

        def dependencies(t):
            return {next(iter(entry.values()))[0] for entry in t["dependencies"]}

        got = {t["name"]: (t["type"], dependencies(t)) for t in manifest["targets"]}
        expected_graph = {
            "ExampleSDK": ("regular", {"sdk_core", "sdk_metrics"}),
            "sdk_core": ("regular", {"sdk_json", "RemoteNumber"}),
            "sdk_json": ("regular", {"cjson"}),
            "sdk_metrics": ("regular", set()),
            "cjson": ("regular", set()),
            "RemoteNumber": ("binary", set()),
        }
        if got != expected_graph:
            raise RuntimeError(f"Unexpected SDK target graph: {got}")
    if case == "mixed-sdk-private-cpp":
        text = (staged / "Package.swift").read_text()
        for setting in ('.headerSearchPath("config/include")', '.define("SDK_PRIVATE_OFFSET", to: "3")'):
            if text.count(setting) != 1:
                raise RuntimeError(f"Missing or repeated private C++ setting: {setting}")
    if case in MULTI_PRODUCT_CASES:
        automatic = case != "multi-product-selected"
        implementation = "Hidden_cmake2spm_impl" if automatic else "Hidden"
        expected_graph = {
            "RootA": ["Shared"], "RootB": ["Shared"],
            "Shared": [implementation], implementation: [],
        }
        if automatic:
            expected_graph["Hidden"] = [implementation]
        if case in NESTED_CPP_CASES:
            expected_graph[implementation] = ["Detail_cmake2spm_impl"]
            expected_graph["Detail_cmake2spm_impl"] = []
            expected_graph["Detail"] = ["Detail_cmake2spm_impl"]
        actual_graph = {node["name"]: [dep["byName"][0] for dep in node["dependencies"]]
                        for node in manifest["targets"]}
        if actual_graph != expected_graph:
            raise RuntimeError(f"Unexpected multi-product target graph: {actual_graph}")
        products = {name: [name] for name in ("RootA", "RootB", "Shared")}
        if automatic:
            products["Hidden"] = ["Hidden"]
        if case in NESTED_CPP_CASES:
            products["Detail"] = ["Detail"]
            if (staged / "detail/SwiftPMHeaders/Detail/module.modulemap").read_text() != "module Detail_cmake2spm_impl {}\n":
                raise RuntimeError("Nested implementation module map exposes headers")
        if {node["name"]: node["targets"] for node in manifest["products"]} != products:
            raise RuntimeError("Unexpected multi-product product list")
        if (staged / "hidden/SwiftPMHeaders/Hidden/module.modulemap").read_text() != f"module {implementation} {{}}\n":
            raise RuntimeError("The private implementation exposes its headers")
        if case in CPP_PRODUCT_CASES:
            facade = staged / "SwiftPMPrivateProducts/Hidden"
            if not (facade / "shim.cpp").is_file() or "requires cplusplus" not in (facade / "include/module.modulemap").read_text():
                raise RuntimeError("Expected a C++ facade and C++ module map")
            if f"cxxLanguageStandard: .cxx{case[-2:]}" not in (staged / "Package.swift").read_text():
                raise RuntimeError("The generated manifest did not preserve the C++ standard")
            if case in LINUX_MATH_CASES:
                manifest_text = (staged / "Package.swift").read_text()
                if manifest_text.count('.linkedLibrary("m")') != 1:
                    raise RuntimeError("Expected exactly one native math link")
                for block in manifest_text.split("        .target(\n")[1:]:
                    expected = f'name: "{implementation}"' in block
                    if ('.linkedLibrary("m")' in block) != expected:
                        raise RuntimeError(f"Math link not confined to the implementation: {block}")
    if case == "public-source-sdk":
        graph = {node["name"]: [dep["byName"][0] for dep in node["dependencies"]]
                 for node in manifest["targets"]}
        if graph != {"SDK": ["Transform"], "Transform": ["Value"], "Value": []}:
            raise RuntimeError(f"Unexpected PUBLIC source SDK graph: {graph}")
        if {node["name"]: node["targets"] for node in manifest["products"]} != {
                name: [name] for name in graph}:
            raise RuntimeError("Unexpected PUBLIC source SDK products")
        if any(node["path"] == "." for node in manifest["targets"]):
            raise RuntimeError("Expected narrow target paths for the PUBLIC source SDK")
    if case in PRIVATE_SOURCE_CASES:
        auto = case.endswith("-auto")
        impl = lambda name: name + "_cmake2spm_impl" if auto else name
        graph = {node["name"]: [dep["byName"][0] for dep in node["dependencies"]]
                 for node in manifest["targets"]}
        expected = {"SDK": [impl("Transform")], impl("Transform"): [impl("Detail")], impl("Detail"): []}
        products = {"SDK": ["SDK"]}
        if auto:
            for name in ("Transform", "Detail"):
                expected[name] = [impl(name)]
                products[name] = [name]
        if graph != expected or {p["name"]: p["targets"] for p in manifest["products"]} != products:
            raise RuntimeError(f"Unexpected PRIVATE source product graph: {graph}")
        for name in ("Transform", "Detail"):
            scope = staged / name.lower() / "SwiftPMHeaders" / name / "module.modulemap"
            if scope.read_text() != f"module {impl(name)} {{}}\n":
                raise RuntimeError(f"PRIVATE implementation exposes {name} headers")
        if (staged / "sdk/SwiftPMPrivateHeaders/Detail").exists():
            raise RuntimeError("Nested PRIVATE header escaped")
    if case in {"multiple-fetchcontent", "automatic-fetchcontent"}:
        graph = {node["name"]: [d["byName"][0] for d in node["dependencies"]]
                 for node in manifest["targets"]}
        if graph != {"Alpha": ["cjson"], "Beta": ["cjson"], "cjson": []}:
            raise RuntimeError(f"Expected one shared fetched source target: {graph}")
        if {p["name"]: p["targets"] for p in manifest["products"]} != {"Alpha": ["Alpha"], "Beta": ["Beta"]}:
            raise RuntimeError("Fetched source must remain an internal target")
        if (staged / "SwiftPMHeaders/cjson/module.modulemap").read_text() != "module cjson {}\n":
            raise RuntimeError("PRIVATE cJSON headers are exposed")
        if (staged / "Package.swift").read_text().count('SwiftPMFetchContent/json_vendor/cJSON.c') != 1:
            raise RuntimeError("Expected one cJSON implementation")
        preview_args = [x for x in args if x not in ("--stage-dir", staged)]
        preview = run(*preview_args, "--print-manifest", stdout=subprocess.PIPE)
        if preview.stdout != (staged / "Package.swift").read_text():
            raise RuntimeError("Automatic product selection preview differs from staged output")
        explicit = work / "explicit"
        explicit_args = list(args)
        explicit_args[explicit_args.index("--stage-dir") + 1] = explicit
        if case == "automatic-fetchcontent":
            explicit_args.append("--auto-fetchcontent")
        run(*explicit_args[:2], "Alpha", "Beta", *explicit_args[2:])
        if (explicit / "Package.swift").read_bytes() != (staged / "Package.swift").read_bytes():
            raise RuntimeError("Explicit products differ from automatically discovered products")
        if (explicit / "SwiftPMFetchContent/json_vendor/cJSON.c").read_bytes() != (
                staged / "SwiftPMFetchContent/json_vendor/cJSON.c").read_bytes():
            raise RuntimeError("Fetched source differs across conversions")
        if (source / "SwiftPMFetchContent").exists() or (source / "Package.swift").exists():
            raise RuntimeError("Conversion modified the original project")
        print(f"PASS: {case} automatic and explicit product selection agree", flush=True)
        if case == "automatic-fetchcontent":
            real_temp = work / "real-temp"
            real_temp.mkdir()
            alias_temp = work / "alias-temp"
            alias_temp.symlink_to(real_temp, target_is_directory=True)
            alias_preview = run(converter, source, "--print-manifest",
                                env={**os.environ, "TMPDIR": str(alias_temp)},
                                stdout=subprocess.PIPE).stdout
            if alias_preview != (staged / "Package.swift").read_text():
                raise RuntimeError("Automatic FetchContent resolution changed with an aliased temporary directory")
            print("PASS: automatic-fetchcontent canonicalizes an aliased temporary build directory", flush=True)

        # Stage an already available checkout without asking CMake to download
        # it again. The fetched target must remain the same private target.
        offline_input = work / "offline-input"
        shutil.copytree(source, offline_input)
        offline_dep = offline_input / "SwiftPMFetchContent/json_vendor"
        shutil.copytree(staged / "SwiftPMFetchContent/json_vendor", offline_dep)
        original_digest = hashlib.sha256((offline_dep / "cJSON.c").read_bytes()).hexdigest()
        offline = work / "offline"
        offline_args = [converter, offline_input,
                        "--fetchcontent-source", "json_vendor=SwiftPMFetchContent/json_vendor",
                        "-DCMAKE_POLICY_VERSION_MINIMUM=3.5", "-DCMAKE_BUILD_TYPE=SwiftPM",
                        "--omit-flag=-fvisibility=hidden"]
        if case == "automatic-fetchcontent":
            offline_args = offline_args[:4]
        run(*offline_args, "--stage-dir", offline)
        offline_files = {file.relative_to(offline): file.read_bytes()
                         for file in offline.rglob("*") if file.is_file()}
        if offline_files != acquired_files:
            raise RuntimeError("Local and acquired FetchContent staged trees differ")
        offline_preview = run(*offline_args[:2], "Alpha", "Beta", *offline_args[2:],
                              "--print-manifest", stdout=subprocess.PIPE)
        if offline_preview.stdout != (offline / "Package.swift").read_text():
            raise RuntimeError("Local FetchContent explicit preview differs")
        if ((offline_input / "Package.swift").exists()
                or hashlib.sha256((offline_dep / "cJSON.c").read_bytes()).hexdigest() != original_digest):
            raise RuntimeError("Offline source staging modified the input")
        invalid_options = (
            (["--auto-fetchcontent", "--stage-dir", work / "conflicting-fetch"], "mutually exclusive"),
            ([], "requires staged or preview conversion"),
        )
        for extra, expected in invalid_options:
            rejected = subprocess.run([*offline_args, *extra], capture_output=True,
                                      text=True, timeout=30)
            if rejected.returncode == 0 or expected not in rejected.stderr:
                raise RuntimeError(f"Expected local FetchContent options rejection: {expected}")
        if (work / "conflicting-fetch").exists():
            raise RuntimeError("Conflicting FetchContent options created output")
        print(f"PASS: {case} local source and acquired source stage identically", flush=True)
    if case == "multiple-fetchcontent-cpp20":
        graph = {node["name"]: [d["byName"][0] for d in node["dependencies"]]
                 for node in manifest["targets"]}
        if graph != {"Alpha": ["pugixml_static"], "Beta": ["pugixml_static"], "pugixml_static": []}:
            raise RuntimeError(f"Expected one shared fetched C++ library: {graph}")
        if {p["name"]: p["targets"] for p in manifest["products"]} != {"Alpha": ["Alpha"], "Beta": ["Beta"]}:
            raise RuntimeError("Fetched C++ dependency must be internal")
        if (staged / "SwiftPMHeaders/pugixml_static/module.modulemap").read_text() != "module pugixml_static {}\n":
            raise RuntimeError("PRIVATE pugixml headers are exposed")
        contents = (staged / "Package.swift").read_text()
        if contents.count("SwiftPMFetchContent/pugi_vendor/src/pugixml.cpp") != 1 or ".cxx20" not in contents:
            raise RuntimeError("Expected one C++20 pugixml implementation")
        pugi_target = contents.split('name: "pugixml_static"', 1)[1]
        if contents.count('.linkedLibrary("m")') != 1 or '.linkedLibrary("m")' not in pugi_target:
            raise RuntimeError("Expected the declared Unix native math link on pugixml")
        offline_input = work / "offline-input"
        shutil.copytree(source, offline_input)
        shutil.copytree(staged / "SwiftPMFetchContent/pugi_vendor",
                        offline_input / "SwiftPMFetchContent/pugi_vendor")
        offline_args = [converter, offline_input, "Alpha", "Beta", "--fetchcontent-source",
                        "pugi_vendor=SwiftPMFetchContent/pugi_vendor", *args[5:]]
        offline = work / "offline"
        run(*offline_args, "--stage-dir", offline)
        offline_files = {file.relative_to(offline): file.read_bytes()
                         for file in offline.rglob("*") if file.is_file()}
        if offline_files != acquired_files:
            raise RuntimeError("C++ FetchContent downloaded and local staging differ")
        print("PASS: multiple-fetchcontent-cpp20 automatic and explicit local source staging agree", flush=True)
    if case == "configured-fetchcontent":
        graph = {node["name"]: [dep["byName"][0] for dep in node["dependencies"]]
                 for node in manifest["targets"]}
        if graph != {"JSONSDK": ["cjson"], "XMLSDK": ["pugixml_static"],
                     "cjson": [], "pugixml_static": []}:
            raise RuntimeError(f"Unexpected mixed fetched source graph: {graph}")
        if {p["name"]: p["targets"] for p in manifest["products"]} != {
                "JSONSDK": ["JSONSDK"], "XMLSDK": ["XMLSDK"]}:
            raise RuntimeError("Fetched source targets must remain internal")
        contents = (staged / "Package.swift").read_text()
        if ".cxx17" not in contents or contents.count(".linkedLibrary(\"m\")") != 2:
            raise RuntimeError("Expected preserved C++17 and separate native libm linkage for each fetched target")
        for dep in ("cjson", "pugixml_static"):
            if (staged / f"SwiftPMHeaders/{dep}/module.modulemap").read_text() != f"module {dep} {{}}\n":
                raise RuntimeError(f"Private fetched API exposed: {dep}")
        preview_args = [x for x in args if x not in ("--stage-dir", staged)]
        preview = run(*preview_args, "--print-manifest", stdout=subprocess.PIPE)
        if preview.stdout != contents:
            raise RuntimeError("Configured automatic preview differs")
        offline_input = work / "offline-input"
        shutil.copytree(source, offline_input)
        for name in ("json_vendor", "pugi_vendor"):
            shutil.copytree(staged / "SwiftPMFetchContent" / name,
                            offline_input / "SwiftPMFetchContent" / name)
        offline = work / "offline"
        offline_args = [converter, offline_input, "JSONSDK", "XMLSDK",
                        "--fetchcontent-source", "json_vendor=SwiftPMFetchContent/json_vendor",
                        "--fetchcontent-source", "pugi_vendor=SwiftPMFetchContent/pugi_vendor",
                        *args[4:]]
        run(*offline_args, "--stage-dir", offline)
        offline_files = {file.relative_to(offline): file.read_bytes()
                         for file in offline.rglob("*") if file.is_file()}
        if offline_files != acquired_files:
            raise RuntimeError("Configured normal acquisition and explicit local replay differ")
        print("PASS: configured-fetchcontent automatic preview and explicit two-source replay agree", flush=True)
    if case in {"fetchcontent-source-subdir", "normal-pinned-git-subdir"}:
        if case == "normal-pinned-git-subdir" and any(path.name == ".git" for path in staged.rglob("*")):
            raise RuntimeError("Git metadata escaped nested source staging")
        graph = {node["name"]: [d["byName"][0] for d in node["dependencies"]]
                 for node in manifest["targets"]}
        if graph != {"HashSDK": ["xxhash"], "xxhash": []}:
            raise RuntimeError(f"Unexpected source-subdirectory target graph: {graph}")
        if {p["name"]: p["targets"] for p in manifest["products"]} != {"HashSDK": ["HashSDK"]}:
            raise RuntimeError("xxHash must remain an internal compilation target")
        if (staged / "SwiftPMHeaders/xxhash/module.modulemap").read_text() != "module xxhash {}\n":
            raise RuntimeError("PRIVATE xxHash headers are exposed")
        contents = (staged / "Package.swift").read_text()
        preview_args = [x for x in args if x not in ("--stage-dir", staged)]
        if run(*preview_args, "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("Source-subdirectory automatic preview differs")
        explicit = work / "explicit"
        run(converter, source, "--auto-fetchcontent", "--stage-dir", explicit, *args[4:])
        offline_input = work / "offline-input"
        shutil.copytree(source, offline_input)
        shutil.copytree(staged / "SwiftPMFetchContent/hash_vendor",
                        offline_input / "SwiftPMFetchContent/hash_vendor")
        offline = work / "offline"
        run(converter, offline_input, "--fetchcontent-source", "hash_vendor=SwiftPMFetchContent/hash_vendor",
            "--stage-dir", offline, *args[4:])
        for variant in (explicit, offline):
            if {file.relative_to(variant): file.read_bytes() for file in variant.rglob("*") if file.is_file()} != acquired_files:
                raise RuntimeError("Source-subdirectory staged trees differ")
        if (source / "SwiftPMFetchContent").exists() or (source / "Package.swift").exists():
            raise RuntimeError("Source-subdirectory conversion modified original source")
        print(f"PASS: {case} automatic preview and explicit acquisition/local replay agree", flush=True)
    if case == "nested-fetchcontent-source-subdir":
        graph = {node["name"]: [d["byName"][0] for d in node["dependencies"]]
                 for node in manifest["targets"]}
        if graph != {"NestedSDK": ["TinyValue"], "TinyValue": []}:
            raise RuntimeError(f"Unexpected nested source-subdirectory graph: {graph}")
        if {p["name"]: p["targets"] for p in manifest["products"]} != {"NestedSDK": ["NestedSDK"]}:
            raise RuntimeError("TinyValue must remain internal")
        if (staged / "SwiftPMHeaders/TinyValue/module.modulemap").read_text() != "module TinyValue {}\n":
            raise RuntimeError("PRIVATE TinyValue API is exposed")
        default = work / "default"
        run(converter, source, "--stage-dir", default)
        default_files = {file.relative_to(default): file.read_bytes()
                         for file in default.rglob("*") if file.is_file()}
        if default_files != acquired_files:
            raise RuntimeError("Nested local default and explicit source output differ")
        preview_args = [x for x in args if x not in ("--stage-dir", staged)]
        if run(*preview_args, "--print-manifest", stdout=subprocess.PIPE).stdout != (staged / "Package.swift").read_text():
            raise RuntimeError("Nested local source-subdirectory preview differs")
        print("PASS: nested-fetchcontent-source-subdir default and explicit local staging agree", flush=True)
    if case in {"fetched-system-includes", "fetched-multitarget-gmock"}:
        graph = {node["name"]: [d["byName"][0] for d in node["dependencies"]]
                 for node in manifest["targets"]}
        expected_graph = {"TestSDK": ["gtest"], "gtest": []}
        if case == "fetched-multitarget-gmock":
            expected_graph.update({"TestSDK": ["gmock", "gtest"], "gmock": ["gtest"]})
        if graph != expected_graph:
            raise RuntimeError(f"Unexpected fetched SYSTEM root graph: {graph}")
        if {p["name"]: p["targets"] for p in manifest["products"]} != {"TestSDK": ["TestSDK"]}:
            raise RuntimeError("gtest must remain internal")
        contents = (staged / "Package.swift").read_text()
        if "unsafeFlags" in contents or ".cxx17" not in contents:
            raise RuntimeError("SYSTEM include conversion must not use unsafeFlags")
        if contents.count('.linkedLibrary("m")') != 1 or '.linkedLibrary("m")' not in contents.split('name: "gtest"', 1)[1]:
            raise RuntimeError("Expected native Unix math linkage on the fetched gtest target")
        for name in ("gtest", "gmock") if case == "fetched-multitarget-gmock" else ("gtest",):
            if (staged / f"SwiftPMHeaders/{name}/module.modulemap").read_text() != f"module {name} {{}}\n":
                raise RuntimeError(f"PRIVATE {name} API is exposed")
        preview_args = [x for x in args if x not in ("--stage-dir", staged)]
        if run(*preview_args, "--print-manifest", stdout=subprocess.PIPE).stdout != contents:
            raise RuntimeError("Fetched SYSTEM include automatic preview differs")
        rejected_dir = work / "no-system-optin"
        rejected = subprocess.run([converter, source, "--stage-dir", rejected_dir,
                                   *[arg for arg in args[4:] if arg != "--treat-fetched-system-includes-as-normal"]],
                                  capture_output=True, text=True, timeout=180)
        if (rejected.returncode == 0 or "External or system include directories are not supported" not in rejected.stderr
                or rejected_dir.exists()):
            raise RuntimeError(f"Fetched SYSTEM include changed semantics without opt-in: {rejected.stderr}")
        print(f"PASS: {case} rejects silent semantics changes and preview matches", flush=True)
        if case == "fetched-multitarget-gmock":
            def snapshot(directory):
                return {file.relative_to(directory): file.read_bytes()
                        for file in directory.rglob("*") if file.is_file()}
            expected = snapshot(staged)
            explicit = work / "explicit"
            run(converter, source, "TestSDK", "--auto-fetchcontent", "--stage-dir", explicit, *args[4:])
            offline_input = work / "offline-input"
            shutil.copytree(source, offline_input)
            shutil.copytree(staged / "SwiftPMFetchContent", offline_input / "SwiftPMFetchContent")
            offline = work / "offline"
            run(converter, offline_input, "TestSDK", "--fetchcontent-source",
                "gtest_vendor=SwiftPMFetchContent/gtest_vendor", "--stage-dir", offline, *args[4:])
            if snapshot(explicit) != expected or snapshot(offline) != expected:
                raise RuntimeError("GMock multi-target source acquisition and local replay differ")
            print("PASS: fetched-multitarget-gmock explicit and offline source trees match", flush=True)
    if case in PUBLIC_FETCH_CASES:
        graph = {node["name"]: [dep["byName"][0] for dep in node["dependencies"]]
                 for node in manifest["targets"]}
        cpp = case in PUBLIC_CPP_FETCH_CASES
        dependency = "pugixml_static" if cpp else "cjson"
        vendor = "pugi_vendor" if cpp else "json_vendor"
        expected_graph = {"Alpha": [dependency], "Beta": ["Alpha"], dependency: []}
        if case != "public-source-fetchcontent":
            expected_graph.update({"Gamma": ["Beta"], "Delta": ["Alpha"], "Omega": ["Gamma", "Delta"]})
        if case == "mixed-public-fetchcontent-cpp20":
            expected_graph.update({"Beta": ["Alpha", dependency], "Omega": ["Gamma", dependency, "Delta"]})
        if graph != expected_graph:
            raise RuntimeError(f"Unexpected local PUBLIC / fetched PRIVATE graph: {graph}")
        selected = sorted(name for name in expected_graph if name != dependency)
        if {p["name"]: p["targets"] for p in manifest["products"]} != {name: [name] for name in selected}:
            raise RuntimeError("Fetched library must remain internal")
        if (staged / f"SwiftPMHeaders/{dependency}/module.modulemap").read_text() != f"module {dependency} {{}}\n":
            raise RuntimeError("Fetched library unexpectedly exports headers")
        if cpp and f".cxx{case[-2:]}" not in (staged / "Package.swift").read_text():
            raise RuntimeError("Local PUBLIC C++ graph did not preserve its language standard")
        if cpp:
            contents = (staged / "Package.swift").read_text()
            if contents.count('.linkedLibrary("m")') != 1 or '.linkedLibrary("m")' not in contents.split('name: "pugixml_static"', 1)[1]:
                raise RuntimeError("Expected native Unix math linkage on the shared fetched C++ target")
        preview = run(converter, source, "--print-manifest", *args[4:], stdout=subprocess.PIPE)
        if preview.stdout != (staged / "Package.swift").read_text():
            raise RuntimeError("Local PUBLIC graph preview differs")
        def tree(directory):
            return {f.relative_to(directory): f.read_bytes() for f in directory.rglob("*") if f.is_file()}
        expected = tree(staged)
        explicit = work / "explicit"
        run(converter, source, *selected, "--auto-fetchcontent", "--stage-dir", explicit, *args[4:])
        if tree(explicit) != expected:
            raise RuntimeError("Local PUBLIC graph automatic and explicit FetchContent differ")
        offline_input = work / "offline-input"
        shutil.copytree(source, offline_input)
        shutil.copytree(staged / "SwiftPMFetchContent", offline_input / "SwiftPMFetchContent")
        offline = work / "offline"
        run(converter, offline_input, *selected, "--fetchcontent-source",
            f"{vendor}=SwiftPMFetchContent/{vendor}", "--stage-dir", offline, *args[4:])
        if tree(offline) != expected:
            raise RuntimeError("Local PUBLIC graph offline replay differs")
        print(f"PASS: {case} preview and explicit/offline staging match", flush=True)
        original = (source / "CMakeLists.txt").read_text()
        mutations = (
            original.replace("target_link_libraries(Beta PUBLIC Alpha", "target_link_libraries(Beta PRIVATE Alpha"),
            original + "\ntarget_compile_definitions(Alpha PUBLIC EXPORTED=1)\n",
            original.replace("target_include_directories(Beta PUBLIC beta/include)",
                             "target_include_directories(Beta PUBLIC beta/include PRIVATE alpha/include)")
        )
        if case != "public-source-fetchcontent":
            mutations += (original.replace("target_include_directories(Omega PUBLIC omega/include)",
                                           "target_include_directories(Omega PUBLIC omega/include PRIVATE alpha/include)"),)
        if case == "mixed-public-fetchcontent-cpp20":
            mutations += (original.replace("target_link_libraries(Beta PUBLIC Alpha PRIVATE pugixml::static)",
                                           "target_link_libraries(Beta PUBLIC Alpha pugixml::static)"),)
        for n, body in enumerate(mutations):
            variant = work / f"public-local-negative-{n}"
            shutil.copytree(source, variant)
            (variant / "CMakeLists.txt").write_text(body)
            out = work / f"public-local-rejected-{n}"
            rejected = subprocess.run([converter, variant, "--auto-fetchcontent", "--stage-dir", out, *args[4:]],
                                      text=True, capture_output=True, timeout=180)
            if rejected.returncode == 0 or "proven local PUBLIC C/C++ product link" not in rejected.stderr or out.exists():
                raise RuntimeError(f"Unproven local PUBLIC graph accepted: {rejected.stderr}")
        print(f"PASS: {case} rejects unproven local links and exported definitions", flush=True)
    if case == "multiple-targets-fetchcontent":
        graph = {node["name"]: [dep["byName"][0] for dep in node["dependencies"]] for node in manifest["targets"]}
        if graph != {"Inner": [], "Outer": ["Inner"], "SDK": ["Outer"]} or \
                {p["name"]: p["targets"] for p in manifest["products"]} != {"SDK": ["SDK"]}:
            raise RuntimeError(f"Unexpected same-source target graph: {graph}")
        for name in ("Inner", "Outer"):
            if (staged / f"SwiftPMHeaders/{name}/module.modulemap").read_text() != f"module {name} {{}}\n":
                raise RuntimeError(f"Private fetched target exposed: {name}")
        preview = run(converter, source, "--fetchcontent-source", "tiny_vendor=vendor/tiny",
                      "--print-manifest", stdout=subprocess.PIPE)
        if preview.stdout != (staged / "Package.swift").read_text():
            raise RuntimeError("Multiple fetched targets preview differs")
        variant = work / "duplicate-source"
        shutil.copytree(source, variant)
        cmake = variant / "vendor/tiny/outer/CMakeLists.txt"
        cmake.write_text(cmake.read_text() + "\ntarget_sources(Outer PRIVATE ../inner/src/Inner.c)\n")
        rejected_dir = work / "rejected"
        rejected = subprocess.run([converter, variant, "--fetchcontent-source", "tiny_vendor=vendor/tiny",
                                   "--stage-dir", rejected_dir], capture_output=True, text=True, timeout=60)
        if rejected.returncode == 0 or "Overlapping source files across linked targets" not in rejected.stderr or rejected_dir.exists():
            raise RuntimeError(f"Duplicate fetched source ownership accepted: {rejected.stderr}")
        print("PASS: multiple-targets-fetchcontent preview matches and overlapping sources rejected", flush=True)
    if case == "normal-pinned-git":
        graph = {node["name"]: [dep["byName"][0] for dep in node["dependencies"]]
                 for node in manifest["targets"]}
        if graph != {"Alpha": ["cjson"], "Beta": ["cjson"], "cjson": []} or \
                {p["name"]: p["targets"] for p in manifest["products"]} != {"Alpha": ["Alpha"], "Beta": ["Beta"]}:
            raise RuntimeError(f"Unexpected normal Git source graph: {graph}")
        if any(path.name == ".git" for path in staged.rglob("*")):
            raise RuntimeError("Git metadata escaped staging")
        if (staged / "SwiftPMHeaders/cjson/module.modulemap").read_text() != "module cjson {}\n":
            raise RuntimeError("Private Git source headers escaped")
        def tree(directory):
            return {f.relative_to(directory): f.read_bytes() for f in directory.rglob("*") if f.is_file()}
        expected = tree(staged)
        preview = run(converter, source, "--print-manifest", stdout=subprocess.PIPE)
        if preview.stdout != (staged / "Package.swift").read_text():
            raise RuntimeError("Normal Git preview differs")
        explicit = work / "explicit"
        run(converter, source, "Alpha", "Beta", "--auto-fetchcontent", "--stage-dir", explicit)
        offline_input = work / "offline-input"
        shutil.copytree(source, offline_input)
        shutil.copytree(staged / "SwiftPMFetchContent", offline_input / "SwiftPMFetchContent")
        offline = work / "offline"
        run(converter, offline_input, "Alpha", "Beta", "--fetchcontent-source",
            "json_vendor=SwiftPMFetchContent/json_vendor", "--stage-dir", offline)
        if tree(explicit) != expected or tree(offline) != expected:
            raise RuntimeError("Normal Git acquisition and explicit/local replay trees differ")
        print("PASS: normal-pinned-git preview and exact explicit/offline source trees agree", flush=True)
        original = (source / "CMakeLists.txt").read_text()
        variants = (
            (original.replace("c859b25da02955fef659d658b8f324b5cde87be3", "v1.7.19"),
             "Git requires one HTTPS Git URL and a full commit SHA"),
            (original.replace('GIT_SUBMODULES "" GIT_SUBMODULES_RECURSE FALSE', ''),
             "Git requires explicit GIT_SUBMODULES"),
            (original + '\nfile(APPEND "${json_vendor_SOURCE_DIR}/cJSON.h" "\n/* modified checkout */\n")\n',
             "FetchContent Git checkout differs from the pinned, clean source tree"),
        )
        for index, (body, diagnostic) in enumerate(variants):
            variant = work / f"git-negative-{index}"
            shutil.copytree(source, variant)
            (variant / "CMakeLists.txt").write_text(body)
            output = work / f"git-rejected-{index}"
            rejected = subprocess.run([converter, variant, "--stage-dir", output], text=True, capture_output=True, timeout=180)
            if rejected.returncode == 0 or diagnostic not in rejected.stderr or output.exists():
                raise RuntimeError(f"Expected rejected normal Git source: {rejected.stderr}")
        print("PASS: normal-pinned-git rejects noncommit, implicit submodules, and modified checkout", flush=True)
    if manifest_only:
        print(f"PASS: {case} generated a readable SwiftPM manifest at {staged / 'Package.swift'}")
        return

    if case == "c-adder":
        # Exercise the README quick start against the real bundled CAdder input.
        # Keep running the explicit conversion above for the independent consumer.
        quick = work / "quick-start"
        quick.mkdir()
        output = quick / "CAdder"
        run(converter, EXAMPLES / example, "--stage-exclude", "Package.swift", "--stage-dir", output)
        run("swift", "build", "--package-path", output)
        print("PASS: README CAdder quick start builds without targeting or header flags", flush=True)

    # Prove that the consumer needs neither CMake nor the raw archive it linked.
    # Remove the actual selected CMake entry point, including nested projects.
    cmake_source = Path(args[args.index("--cmake-source") + 1]) if "--cmake-source" in args else Path(".")
    (staged / cmake_source / "CMakeLists.txt").unlink()
    if case in MIXED_CASES:
        shutil.rmtree(staged / "SwiftPMFetchContent" / "number_asset")
    blocker = work / "no-cmake"
    blocker.mkdir()
    (blocker / "cmake").write_text("#!/bin/sh\nexit 99\n")
    (blocker / "cmake").chmod(0o755)
    env = {**os.environ, "PATH": str(blocker) + os.pathsep + os.environ["PATH"]}
    if case in PUBLIC_FETCH_CASES:
        cpp = case in PUBLIC_CPP_FETCH_CASES
        vendor = "pugi_vendor" if cpp else "json_vendor"
        expected_diagnostic = "cannot find 'pugi' in scope" if cpp else "cannot find 'cJSON_Version' in scope"
        for mode in ("staged", "offline"):
            directory = work / mode
            if mode == "offline":
                (directory / "CMakeLists.txt").unlink()
            (directory / f"SwiftPMFetchContent/{vendor}/CMakeLists.txt").unlink()
            consumer = work / (mode + "-consumer")
            shutil.copytree(EXAMPLES / Path(example).parent / "Consumer", consumer)
            package = consumer / "Package.swift"
            text = package.read_text().replace('"../staged"', f'"../{mode}"').replace('package: "staged"', f'package: "{mode}"')
            if cpp:
                text = text.replace(".cxx17", f".cxx{case[-2:]}")
            package.write_text(text)
            for config in ("debug", "release"):
                for executable in ("SwiftConsumer", "CppConsumer" if cpp else "CConsumer", "AlphaConsumer"):
                    run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
            rejected = subprocess.run(
                ["swift", "build", "--package-path", consumer, "--target", "SwiftConsumer",
                 "-Xswiftc", "-DCHECK_PRIVATE_API"], env=env, text=True, capture_output=True, timeout=180)
            if rejected.returncode == 0 or expected_diagnostic not in rejected.stdout + rejected.stderr:
                raise RuntimeError(f"Private fetched API escaped through a PUBLIC local link: {rejected.stderr}")
        print(f"PASS: {case} generated, built and ran independent consumers in Debug and Release without CMake")
        return
    if case in {"fetched-system-includes", "fetched-multitarget-gmock"}:
        (staged / "SwiftPMFetchContent/gtest_vendor/CMakeLists.txt").unlink()
        (staged / "SwiftPMFetchContent/gtest_vendor/googletest/CMakeLists.txt").unlink()
        if case == "fetched-multitarget-gmock":
            (staged / "SwiftPMFetchContent/gtest_vendor/googlemock/CMakeLists.txt").unlink()
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / Path(example).parent / "Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CppConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        rejected = subprocess.run(
            ["swift", "build", "--package-path", consumer, "--target", "SwiftConsumer",
             "-Xswiftc", "-DCHECK_PRIVATE_API"], env=env, text=True, capture_output=True, timeout=180)
        if rejected.returncode == 0 or "cannot find 'testing' in scope" not in rejected.stdout + rejected.stderr:
            raise RuntimeError(f"Unexpected private GoogleTest API: {rejected.stderr}")
        print(f"PASS: {case} generated, built and ran independent consumers in Debug and Release without CMake")
        return
    if case == "normal-pinned-git":
        (staged / "SwiftPMFetchContent/json_vendor/CMakeLists.txt").unlink()
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "23-normal-pinned-git" / "Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        rejected = rejected_swift_build(["swift", "build", "--package-path", consumer, "--target", "SwiftConsumer",
                                   "-Xswiftc", "-DCHECK_PRIVATE_API"], env=env, text=True, capture_output=True, timeout=180)
        if rejected.returncode == 0 or "cannot find 'cJSON_Version' in scope" not in rejected.stdout + rejected.stderr:
            raise RuntimeError("Private Git dependency API leaked")
        print("PASS: normal-pinned-git generated, built and ran independent consumers in Debug and Release without CMake")
        return
    if case == "multiple-targets-fetchcontent":
        for path in ("vendor/tiny/CMakeLists.txt", "vendor/tiny/inner/CMakeLists.txt", "vendor/tiny/outer/CMakeLists.txt"):
            (staged / path).unlink()
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "21-multiple-targets-fetchcontent" / "Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        rejected = rejected_swift_build(["swift", "build", "--package-path", consumer, "--target", "SwiftConsumer",
                                   "-Xswiftc", "-DCHECK_PRIVATE_API"], env=env, text=True, capture_output=True, timeout=180)
        if rejected.returncode == 0 or "cannot find 'outer_value' in scope" not in rejected.stdout + rejected.stderr:
            raise RuntimeError(f"Fetched internal API escaped: {rejected.stderr}")
        print("PASS: multiple-targets-fetchcontent generated, built and ran independent consumers in Debug and Release without CMake")
        return
    if case == "nested-fetchcontent-source-subdir":
        for mode in ("staged", "default"):
            tree = work / mode
            if mode == "default":
                (tree / "CMakeLists.txt").unlink()
            (tree / "vendor/tiny/cmake/CMakeLists.txt").unlink()
            (tree / "vendor/tiny/cmake/lib/CMakeLists.txt").unlink()
            consumer = work / (mode + "-consumer")
            shutil.copytree(EXAMPLES / "14-nested-fetchcontent-source-subdir" / "Consumer", consumer)
            package = consumer / "Package.swift"
            package.write_text(package.read_text().replace('"../staged"', f'"../{mode}"')
                               .replace('package: "staged"', f'package: "{mode}"'))
            for config in ("debug", "release"):
                for executable in ("SwiftConsumer", "CConsumer"):
                    run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
            rejected = subprocess.run(
                ["swift", "build", "--package-path", consumer, "--target", "SwiftConsumer",
                 "-Xswiftc", "-DCHECK_PRIVATE_API"], env=env, text=True, capture_output=True, timeout=180)
            if rejected.returncode == 0 or "cannot find 'tiny_value' in scope" not in rejected.stdout + rejected.stderr:
                raise RuntimeError(f"Unexpected private TinyValue API: {rejected.stderr}")
        invalid = work / "custom-binary-dir"
        shutil.copytree(source, invalid)
        (invalid / "vendor/tiny/cmake/CMakeLists.txt").write_text("add_subdirectory(lib unrelated)\n")
        output = work / "rejected-custom-dir"
        rejected = subprocess.run([converter, invalid, "--stage-dir", output,
                                   "--fetchcontent-source", "tiny_vendor=vendor/tiny"],
                                  capture_output=True, text=True, timeout=60)
        if (rejected.returncode == 0 or "expected build directory" not in rejected.stderr or output.exists()):
            raise RuntimeError(f"Custom nested build directory was accepted: {rejected.stderr}")
        print("PASS: nested-fetchcontent-source-subdir rejects non-corresponding binary directory", flush=True)
        print("PASS: nested-fetchcontent-source-subdir generated, built and ran independent consumers in Debug and Release without CMake")
        return
    if case in {"fetchcontent-source-subdir", "normal-pinned-git-subdir"}:
        for mode in ("staged", "offline"):
            tree = work / mode
            if mode == "offline":
                (tree / "CMakeLists.txt").unlink()
            (tree / "SwiftPMFetchContent/hash_vendor/cmake_unofficial/CMakeLists.txt").unlink()
            consumer = work / (mode + "-consumer")
            shutil.copytree(EXAMPLES / Path(example).parent / "Consumer", consumer)
            package = consumer / "Package.swift"
            package.write_text(package.read_text().replace('"../staged"', f'"../{mode}"')
                               .replace('package: "staged"', f'package: "{mode}"'))
            for config in ("debug", "release"):
                for executable in ("SwiftConsumer", "CConsumer"):
                    run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
            rejected = subprocess.run(
                ["swift", "build", "--package-path", consumer, "--target", "SwiftConsumer",
                 "-Xswiftc", "-DCHECK_PRIVATE_API"], env=env, text=True, capture_output=True, timeout=180)
            if rejected.returncode == 0 or "cannot find 'XXH32' in scope" not in rejected.stdout + rejected.stderr:
                raise RuntimeError(f"Unexpected private xxHash API: {rejected.stderr}")
        for name, subdir in (("parent", "../cmake_unofficial"), ("absolute", "/tmp")):
            invalid = work / f"invalid-subdir-{name}"
            shutil.copytree(source, invalid)
            cmake = invalid / "CMakeLists.txt"
            cmake.write_text(cmake.read_text().replace("SOURCE_SUBDIR cmake_unofficial", "SOURCE_SUBDIR " + subdir))
            output = work / f"rejected-subdir-{name}"
            rejected = subprocess.run([converter, invalid, "--auto-fetchcontent", "--stage-dir", output, *args[4:]],
                                      capture_output=True, text=True, timeout=180)
            if (rejected.returncode == 0 or "canonical relative SOURCE_SUBDIR" not in " ".join(rejected.stderr.split())
                    or output.exists() or "[download" in rejected.stdout + rejected.stderr):
                raise RuntimeError(f"Unsafe SOURCE_SUBDIR was not rejected before acquisition: {rejected.stderr}")
        print(f"PASS: {case} rejects parent and absolute source subdirectories", flush=True)
        print(f"PASS: {case} generated, built and ran independent consumers in Debug and Release without CMake")
        return
    if case == "configured-fetchcontent":
        for mode in ("staged", "offline"):
            tree = work / mode
            if mode == "offline":
                (tree / "CMakeLists.txt").unlink()
            for name in ("json_vendor", "pugi_vendor"):
                (tree / "SwiftPMFetchContent" / name / "CMakeLists.txt").unlink()
            consumer = work / (mode + "-consumer")
            shutil.copytree(EXAMPLES / "12-configured-fetchcontent" / "Consumer", consumer)
            package = consumer / "Package.swift"
            package.write_text(package.read_text().replace('"../staged"', f'"../{mode}"')
                               .replace('package: "staged"', f'package: "{mode}"'))
            for config in ("debug", "release"):
                for executable in ("SwiftConsumer", "CppConsumer", "SwiftXMLConsumer", "CppXMLConsumer"):
                    run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
            for flag, expected in (("CHECK_PRIVATE_JSON", "cannot find 'cJSON_Version' in scope"),
                                   ("CHECK_PRIVATE_XML", "cannot find 'pugi' in scope")):
                rejected = subprocess.run(
                    ["swift", "build", "--package-path", consumer, "--target", "SwiftConsumer",
                     "-Xswiftc", "-D" + flag], env=env, text=True, capture_output=True, timeout=180)
                if rejected.returncode == 0 or expected not in rejected.stdout + rejected.stderr:
                    raise RuntimeError(f"Unexpected private API availability: {rejected.stderr}")
        print("PASS: configured-fetchcontent generated, built and ran independent consumers in Debug and Release without CMake")
        return
    if case == "multiple-fetchcontent-cpp20":
        for mode in ("staged", "offline"):
            tree = work / mode
            if mode == "offline":
                (tree / "CMakeLists.txt").unlink()
            (tree / "SwiftPMFetchContent/pugi_vendor/CMakeLists.txt").unlink()
            consumer = work / (mode + "-consumer")
            shutil.copytree(EXAMPLES / "10-multiple-fetchcontent-cpp" / "Consumer", consumer)
            package = consumer / "Package.swift"
            package.write_text(package.read_text().replace('"../staged"', f'"../{mode}"')
                               .replace('package: "staged"', f'package: "{mode}"'))
            for config in ("debug", "release"):
                for executable in ("SwiftConsumer", "CppConsumer"):
                    run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
            rejected = subprocess.run(
                ["swift", "build", "--package-path", consumer, "--target", "SwiftConsumer",
                 "-Xswiftc", "-DCHECK_PRIVATE_API"], env=env, text=True, capture_output=True, timeout=180)
            if rejected.returncode == 0 or "cannot find 'pugi' in scope" not in rejected.stdout + rejected.stderr:
                raise RuntimeError(f"pugixml API is unexpectedly public: {rejected.stdout}{rejected.stderr}")
        print("PASS: multiple-fetchcontent-cpp20 generated, built and ran independent consumers in Debug and Release without CMake")
        return
    if case in {"multiple-fetchcontent", "automatic-fetchcontent"}:
        (staged / "SwiftPMFetchContent/json_vendor/CMakeLists.txt").unlink()
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / Path(example).parent / "Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        rejected = subprocess.run(
            ["swift", "build", "--package-path", consumer, "--target", "SwiftConsumer",
             "-Xswiftc", "-DCHECK_PRIVATE_API"], env=env, text=True, capture_output=True, timeout=180)
        if rejected.returncode == 0 or "cannot find 'cJSON_Version' in scope" not in rejected.stdout + rejected.stderr:
            raise RuntimeError("cJSON API is unexpectedly public")
        (offline / "CMakeLists.txt").unlink()
        (offline / "SwiftPMFetchContent/json_vendor/CMakeLists.txt").unlink()
        offline_consumer = work / "OfflineConsumer"
        shutil.copytree(EXAMPLES / Path(example).parent / "Consumer", offline_consumer)
        package = offline_consumer / "Package.swift"
        package.write_text(package.read_text().replace('"../staged"', '"../offline"')
                           .replace('package: "staged"', 'package: "offline"'))
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", offline_consumer, "-c", config, executable, env=env)
        print(f"PASS: {case} local source package builds without CMake", flush=True)
        # Verify the supported subset rejects PUBLIC outward links, project-owned
        # interlinks, and public includes directly naming the fetched source.
        original = (source / "CMakeLists.txt").read_text()
        variants = (
            (original.replace("target_link_libraries(Alpha PRIVATE cjson)", "target_link_libraries(Alpha PUBLIC cjson)"),
             "proven direct PRIVATE"),
            (original + "\ntarget_link_libraries(Beta PRIVATE Alpha)\n", "independent project-owned static libraries"),
            (original.replace('target_include_directories(Alpha PUBLIC alpha/include PRIVATE "${json_vendor_SOURCE_DIR}")',
                              'target_include_directories(Alpha PUBLIC "${json_vendor_SOURCE_DIR}")'),
             "cannot publish a fetched source include directory"),
        )
        for index, (body, expected) in enumerate(variants):
            variant = work / f"invalid-fetch-{index}"
            shutil.copytree(source, variant)
            (variant / "CMakeLists.txt").write_text(body)
            output = work / f"rejected-{index}"
            invalid_args = list(args)
            invalid_args[1] = variant
            invalid_args[invalid_args.index("--stage-dir") + 1] = output
            rejected = subprocess.run(invalid_args, text=True, capture_output=True, timeout=180)
            proof_rejected = case == "automatic-fetchcontent" and (
                "Normal CMake target graph differs" in rejected.stderr)
            if rejected.returncode == 0 or (expected not in rejected.stderr and not proof_rejected) or output.exists():
                raise RuntimeError(f"Expected rejected FetchContent graph: {expected}")
        if case == "automatic-fetchcontent":
            for index, (body, expected) in enumerate((
                (original + "\nif(CMAKE_PROJECT_TOP_LEVEL_INCLUDES OR FETCHCONTENT_FULLY_DISCONNECTED)\n"
                 " target_compile_definitions(Alpha PRIVATE HOOK_CHANGED=1)\nendif()\n",
                 "Normal CMake target graph differs"),
                ("\n".join(line for line in original.splitlines() if "URL_HASH SHA256=" not in line) + "\n",
                 "requires a single HTTPS URL and a SHA256 URL_HASH"),
            )):
                variant = work / f"invalid-normal-{index}"
                shutil.copytree(source, variant)
                (variant / "CMakeLists.txt").write_text(body)
                output = work / f"normal-rejected-{index}"
                rejected = subprocess.run([converter, variant, "--stage-dir", output],
                                          capture_output=True, text=True, timeout=180)
                if rejected.returncode == 0 or expected not in rejected.stderr or output.exists():
                    raise RuntimeError(f"Expected unsafe normal acquisition rejection: {expected}: {rejected.stderr}")
            installed_input = work / "installed-dependency"
            shutil.copytree(source, installed_input)
            installed = installed_input / "installed"
            installed.mkdir()
            (installed / "json_vendorConfig.cmake").write_text(
                "add_library(cjson INTERFACE IMPORTED)\nset(json_vendor_FOUND TRUE)\n")
            installed_cmake = original.replace(
                "FetchContent_Declare(json_vendor",
                'set(json_vendor_DIR "${CMAKE_CURRENT_LIST_DIR}/installed")\nFetchContent_Declare(json_vendor').replace(
                "eacfd23f92900fe1f8ccd988c1662f30454562\n)",
                "eacfd23f92900fe1f8ccd988c1662f30454562\n    FIND_PACKAGE_ARGS CONFIG\n)")
            (installed_input / "CMakeLists.txt").write_text(installed_cmake)
            output = work / "installed-rejected"
            rejected = subprocess.run([converter, installed_input, "--stage-dir", output],
                                      capture_output=True, text=True, timeout=180)
            if (rejected.returncode == 0 or "Unsupported imported CMake dependency: cjson" not in rejected.stderr
                    or "[download" in rejected.stdout + rejected.stderr or output.exists()):
                raise RuntimeError(f"Installed dependency resolution was changed: {rejected.stderr}")
            print("PASS: automatic-fetchcontent rejects changed normal graph, unpinned acquisition and installed dependency substitution", flush=True)
        print(f"PASS: {case} rejects unsupported graphs without creating output", flush=True)
        print(f"PASS: {case} generated, built and ran independent consumers in Debug and Release without CMake")
        return
    if case in PRIVATE_SOURCE_CASES:
        for folder in ("sdk", "transform", "detail"):
            shutil.rmtree(staged / folder / "include")
        names = ["Consumer", "CombinedConsumer"] if auto else ["Consumer"]
        for name in names:
            consumer = work / name
            shutil.copytree(EXAMPLES / "08-private-source-sdk" / name, consumer)
            for config in ("debug", "release"):
                for executable in ("SwiftConsumer", "CConsumer"):
                    run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        rejected = subprocess.run(
            ["swift", "build", "--package-path", work / "Consumer", "--target", "SwiftConsumer",
             "-Xswiftc", "-DCHECK_PRIVATE_API"], env=env, text=True, capture_output=True, timeout=180)
        if rejected.returncode == 0 or "cannot find 'transform_answer' in scope" not in rejected.stdout + rejected.stderr:
            raise RuntimeError("PRIVATE SDK consumer unexpectedly exposes Transform API")
        print(f"PASS: {case} generated, built and ran independent consumers in Debug and Release without CMake")
        return
    if case == "materialx-core-fileset":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "51-materialx-core-fileset/Consumer", consumer)
        for config in ("debug", "release"):
            run("swift", "run", "--package-path", consumer, "-c", config, "CppConsumer", env=env)
        print("PASS: MaterialXCore builds and runs an independent C++ SwiftPM consumer in Debug and Release")
        return
    if case == "native-threads-deep":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "75-native-threads-source-graph/ConsumerDeep", consumer)
        all_consumer = work / "all/Consumer"
        shutil.copytree(EXAMPLES / "75-native-threads-source-graph/ConsumerAllDeep", all_consumer)
        for config in ("debug", "release"):
            for executable in ("CppConsumer", "SwiftConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
                run("swift", "run", "--package-path", all_consumer, "-c", config, executable, env=env)
        print("PASS: deep native Threads selected and automatic products execute independent C++ and Swift consumers without CMake")
        return
    if case in {"native-threads-source-graph", "native-threads-nonleaf"}:
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "75-native-threads-source-graph/Consumer", consumer)
        all_consumer = work / "all/Consumer"
        shutil.copytree(EXAMPLES / "75-native-threads-source-graph/ConsumerAll", all_consumer)
        for config in ("debug", "release"):
            for executable in ("CppConsumer", "SwiftConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
                run("swift", "run", "--package-path", all_consumer, "-c", config, executable, env=env)
        print(f"PASS: {case} executes independent C++ and Swift consumers without CMake")
        return
    if case == "multiple-native-threads":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "74-multiple-native-threads/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("CppConsumer", "SwiftConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: independent native Threads products run two C++ workers via C++ and Swift consumers without CMake")
        return
    if case in {"native-private-threads", "native-private-threads-subdir", "native-private-threads-links"}:
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "72-native-private-threads/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("CppConsumer", "SwiftConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: native PRIVATE Threads C++ and Swift consumers execute the worker without CMake")
        return
    if case == "spdlog-native-threads":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / example / "Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("CppConsumer", "SwiftConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: spdlog compiled logging on a native thread via independent C++ and Swift consumers without CMake")
        return
    if case in {"libuv-linux-links", "libuv-module-header"}:
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / example / "Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        if case == "libuv-module-header":
            targetless_consumer = work / "targetless/Consumer"
            shutil.copytree(EXAMPLES / example / "Consumer", targetless_consumer)
            for config in ("debug", "release"):
                for executable in ("SwiftConsumer", "CConsumer"):
                    run("swift", "run", "--package-path", targetless_consumer, "-c", config, executable, env=env)
            print("PASS: targetless libuv Swift and C event loops run timers in Debug and Release without CMake")
        print("PASS: libuv direct Swift and C event loops run timers in Debug and Release without CMake")
        return
    if case in {"libxml2-namespaced-headers", "libxml2-automatic-headers", "libxml2-native-threads"}:
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / example / "Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        if case == "libxml2-native-threads":
            auto_consumer = work / "automatic/Consumer"
            shutil.copytree(EXAMPLES / example / "Consumer", auto_consumer)
            for config in ("debug", "release"):
                for executable in ("SwiftConsumer", "CConsumer"):
                    run("swift", "run", "--package-path", auto_consumer, "-c", config, executable, env=env)
            print("PASS: automatic threaded libxml2 direct Swift and C XML parsing without CMake")
        print("PASS: libxml2 direct Swift and C XML parsing and XPath evaluation without CMake")
        return
    if case in {"cares-diagnostics", "cares-automatic-headers"}:
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / ("66-cares-automatic-headers" if case == "cares-automatic-headers" else
                                    "61-cares-diagnostics") / "Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: c-ares offline DNS message round-trip in Swift and C Debug and Release without CMake")
        return
    if case == "libdeflate-diagnostics":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "60-libdeflate-diagnostics/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: libdeflate direct Swift and C compression round-trip in Debug and Release without CMake")
        return
    if case in {"libjpeg-turbo-configured-headers", "libjpeg-turbo-public-prelude"}:
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / ("59-public-header-prelude" if case == "libjpeg-turbo-public-prelude" else
                                    "58-libjpeg-turbo-configured-headers") / "Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        if case == "libjpeg-turbo-public-prelude":
            print("PASS: libjpeg-turbo direct Swift import and JPEG round-trip in Debug and Release without CMake")
        else:
            print("PASS: libjpeg-turbo independent Swift and C JPEG round-trip via C bridge without CMake")
        return
    if case == "expat-installed-local-flags":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "57-expat-installed-local-flags/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: Expat local Swift and C consumers parse XML in Debug and Release without CMake")
        return
    if case == "local-compiler-flags":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "56a-local-compiler-flags/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        versioned = work / "Versioned"
        shutil.copytree(staged, versioned)
        run("git", "-C", versioned, "init", "-q")
        run("git", "-C", versioned, "add", ".")
        run("git", "-C", versioned, "-c", "user.name=Fixture", "-c", "user.email=fixture@example.invalid",
            "commit", "-q", "-m", "Fixture")
        run("git", "-C", versioned, "tag", "1.0.0")
        dependency = work / "VersionConsumer"
        (dependency / "Sources/Consumer").mkdir(parents=True)
        (dependency / "Sources/Consumer/main.swift").write_text("import LocalFlags\nprecondition(flag_answer() == 42)\n")
        (dependency / "Package.swift").write_text(
            "// swift-tools-version: 5.9\nimport PackageDescription\n" +
            'let package = Package(name: "VersionConsumer", dependencies: [.package(url: ' +
            json.dumps(versioned.as_uri()) + ', exact: "1.0.0")], targets: [.executableTarget(name: "Consumer", ' +
            'dependencies: [.product(name: "LocalFlags", package: "Versioned")])])\n')
        rejected = rejected_swift_build(["swift", "build", "--package-path", dependency], env=env,
                                  capture_output=True, text=True, timeout=180)
        if not rejected.returncode or "contains unsafe build flags" not in rejected.stderr:
            raise RuntimeError("Versioned dependency restriction was not confirmed: " + rejected.stderr)
        print("PASS: local Swift/C consumers build in both configurations; versioned dependency rejects unsafe flags")
        return
    if case in {"split-installed-directories", "split-installed-package-metadata", "configured-source-list", "unused-threads-probe"}:
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / ("65-unused-threads-probe" if case == "unused-threads-probe" else
                                    "64-configured-source-list" if case == "configured-source-list" else
                                    "63-split-installed-package-metadata" if case == "split-installed-package-metadata" else
                                    "62-split-installed-directories") / "Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print(f"PASS: {case} independent Swift and C consumers without CMake")
        return
    if case == "split-installed-headers":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "55-split-installed-headers/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: split installed headers independent Swift and C consumers without CMake")
        return
    if case == "overlapping-header-file-sets":
        for folder in ("staged", "reverse"):
            package = work / folder
            if folder == "reverse":
                (package / "CMakeLists.txt").unlink()
            consumer = work / ("Consumer-" + folder)
            shutil.copytree(EXAMPLES / "56-overlapping-header-file-sets/Consumer", consumer)
            if folder == "reverse":
                manifest = consumer / "Package.swift"
                manifest.write_text(manifest.read_text().replace("../staged", "../reverse")
                                    .replace('package: "staged"', 'package: "reverse"'))
            for config in ("debug", "release"):
                for executable in ("SwiftConsumer", "CConsumer"):
                    run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
            rejected = subprocess.run(
                ["swift", "build", "--package-path", consumer, "--target", "SwiftConsumer",
                 "-Xswiftc", "-DCHECK_PRIVATE_API"], env=env, capture_output=True, text=True, timeout=180)
            if rejected.returncode == 0 or "cannot find 'MEMBERSHIP_PRIVATE_VALUE' in scope" not in rejected.stderr + rejected.stdout:
                raise RuntimeError(f"Private-only file-set header was exposed: {rejected.stderr}")
        print("PASS: both overlapping file-set declaration orders build C and Swift consumers without CMake; private API rejected")
        return
    if case == "configured-cpp-source":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "54-configured-cpp-source/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CppConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: configure-generated C++ independent Swift and C++ consumers without CMake")
        return
    if case == "automatic-localization-exclusion":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "53-automatic-localization-exclusion/Consumer", consumer)
        for config in ("debug", "release"):
            run("swift", "run", "--package-path", consumer, "-c", config, "Consumer", env=env)
        print("PASS: automatically excluded localization remains in the package and the consumer runs without CMake")
        return
    if case == "multiple-header-filesets":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "52-multiple-header-filesets/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CppConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: multiple header file-set independent Swift/C++ consumers in Debug and Release without CMake")
        return
    if case == "public-header-fileset":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "50-public-header-fileset/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CppConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: PUBLIC file-set independent Swift/C++ consumers in Debug and Release without CMake")
        return
    if case == "native-implicit-link-libraries":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "31-native-implicit-link-libraries/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: inferred native math linkage supports Swift and C consumers without CMake")
        return
    if case == "implicit-cxx-standard":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "30-implicit-cxx-standard/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CppConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: implicit C++ standard supports Swift and C++ consumers without CMake")
        return
    if case == "independent-binary-products":
        shutil.rmtree(staged / "Vendor")
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "29-independent-binary-products/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: independent binary products build combined Swift and C consumers without CMake or original archives")
        return
    if case in FIND_ARCHIVE_CASES:
        shutil.rmtree(staged / "Vendor")
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "28-find-library-native-archive/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: native find_library artifact builds C and Swift consumers without CMake or raw archive")
        return
    if case in MULTI_ARCHIVE_CASES:
        shutil.rmtree(staged / "Vendor")
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "27-multiple-inferred-archives/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: independent Swift and C consumers link both inferred artifacts without CMake or raw archives")
        return
    if case == "public-configured-diamond":
        native_consumer = work / "NativeConsumer"
        shutil.copytree(EXAMPLES / "38a-public-configured-diamond/Consumer", native_consumer)
        run("cmake", "-S", native_consumer, "-B", work / "native", f"-DSDK_SOURCE={source}")
        run("cmake", "--build", work / "native", "--target", "NativeConsumer")
        run(work / "native/NativeConsumer")
        for selection in ("staged", "single"):
            if selection == "single":
                (work / selection / "CMakeLists.txt").unlink()
            consumer = work / ("Consumer" + selection.capitalize())
            shutil.copytree(EXAMPLES / "38a-public-configured-diamond/Consumer", consumer)
            package = consumer / "Package.swift"
            package.write_text(package.read_text().replace("../staged", "../" + selection).replace('package: "staged"', f'package: "{selection}"'))
            for config in ("debug", "release"):
                for executable in ("SwiftConsumer", "CConsumer"):
                    run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
            rejected = rejected_swift_build(["swift", "build", "--package-path", consumer, "--target", "SwiftConsumer",
                                       "-Xswiftc", "-DCHECK_PRIVATE_CONFIG"], env=env, text=True, capture_output=True, timeout=180)
            if rejected.returncode == 0 or "cannot find 'SIDE_OFFSET' in scope" not in rejected.stderr + rejected.stdout:
                raise RuntimeError("Private configured diamond macro escaped the public module")
        print("PASS: PUBLIC configured diamond native CMake and C/Swift consumers observe a single Leaf counter in Debug and Release")
        return
    if case in PUBLIC_CONFIGURED_CASES:
        consumer = work / "Consumer"
        cpp = case.endswith("cpp20")
        shutil.copytree(EXAMPLES / "38-public-configured-graph" / ("ConsumerCpp" if cpp else "Consumer"), consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CppConsumer" if cpp else "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        for selection in ("subset", "single"):
            destination = work / selection
            (destination / "CMakeLists.txt").unlink()
            selected_consumer = work / ("Consumer" + selection.capitalize())
            shutil.copytree(EXAMPLES / "38-public-configured-graph" / ("ConsumerCpp" if cpp else "Consumer"), selected_consumer)
            package = selected_consumer / "Package.swift"
            package.write_text(package.read_text().replace("../staged", "../" + selection).replace('package: "staged"', f'package: "{selection}"'))
            for config in ("debug", "release"):
                for executable in ("SwiftConsumer", "CppConsumer" if cpp else "CConsumer"):
                    run("swift", "run", "--package-path", selected_consumer, "-c", config, executable, env=env)
        rejected = rejected_swift_build(["swift", "build", "--package-path", consumer, "--target", "SwiftConsumer",
                                   "-Xswiftc", "-DCHECK_PRIVATE_CONFIG"], env=env, capture_output=True, text=True, timeout=180)
        if rejected.returncode == 0 or "cannot find 'LEAF_VALUE' in scope" not in rejected.stderr + rejected.stdout:
            raise RuntimeError("Configured implementation macro escaped the public Swift module")
        print("PASS: PUBLIC configured graph independent Swift and native consumers; private macros remain hidden")
        return
    if case == "private-configured-graph":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "36-private-configured-graph/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: nested PRIVATE configured headers build independent C and Swift consumers without CMake")
        (work / "all/CMakeLists.txt").unlink()
        all_consumer = work / "ConsumerAll"
        shutil.copytree(EXAMPLES / "36-private-configured-graph/ConsumerAll", all_consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", all_consumer, "-c", config, executable, env=env)
        print("PASS: all configured private graph products build combined C and Swift consumers")
        (work / "mixed/CMakeLists.txt").unlink()
        mixed_consumer = work / "ConsumerMixed"
        shutil.copytree(EXAMPLES / "36-private-configured-graph/ConsumerMixed", mixed_consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", mixed_consumer, "-c", config, executable, env=env)
        print("PASS: mixed PUBLIC/PRIVATE single-root configured graph exposes only the public middle headers")
        return
    if case == "configured-multi-product":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "35-configured-multi-product/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: independent configured products build combined C and Swift consumers without CMake")
        return
    if case == "configured-c-source":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "39a-configured-c-source/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: configured C source independent Swift and C consumers without CMake")
        return
    if case in {"libcbor-installed-directory", "utf8proc-included-data", "json-c-traced-private-header"}:
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / example / "Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print(f"PASS: {case} independent C and Swift consumers without CMake")
        return
    if case == "double-conversion-installed":
        for folder in ("staged", "auto"):
            consumer = work / ("Consumer-" + folder)
            shutil.copytree(EXAMPLES / "46-double-conversion-installed/Consumer", consumer)
            package = consumer / "Package.swift"
            package.write_text(package.read_text().replace("../staged", "../" + folder).replace('package: "staged"', 'package: "' + folder + '"'))
            for config in ("debug", "release"):
                for executable in ("SwiftConsumer", "CppConsumer"):
                    run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: double-conversion independent Swift and C++ consumers without CMake")
        return
    if case in {"tinyxml2-installed-cpp17", "tinyxml2-installed-cpp20"}:
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "45-tinyxml2-installed-headers/Consumer", consumer)
        if case.endswith("20"):
            package = consumer / "Package.swift"
            package.write_text(package.read_text().replace(".cxx17", ".cxx20"))
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CppConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: TinyXML-2 independent Swift C++ interop and native C++ consumers without CMake")
        return
    if case == "lz4-installed-headers":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "43-lz4-installed-headers/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: LZ4 independent C and Swift consumers without CMake")
        return
    if case == "cjson-installed-graph":
        for folder in ("staged", "utils", "base"):
            consumer = work / ("Consumer-" + folder)
            example_folder = "42-cjson-installed-headers" if folder == "base" else "44-cjson-installed-graph"
            shutil.copytree(EXAMPLES / example_folder / "Consumer", consumer)
            package = consumer / "Package.swift"
            package.write_text(package.read_text().replace("../staged", "../" + folder).replace('package: "staged"', 'package: "' + folder + '"'))
            for config in ("debug", "release"):
                for executable in ("SwiftConsumer", "CConsumer"):
                    run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: cJSON installed header graph independent C and Swift consumers without CMake")
        return
    if case == "cjson-installed-headers":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "42-cjson-installed-headers/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: cJSON independent C and Swift consumers without CMake")
        return
    if case == "jansson-installed-headers":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "41-jansson-installed-headers/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: Jansson independent C and Swift consumers without CMake")
        return
    if case in {"miniz-amalgamation", "miniz-installed-headers", "cmark-installed-headers"}:
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / ("40-cmark-installed-headers/Consumer" if case == "cmark-installed-headers" else "39-miniz-amalgamation/Consumer"), consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print(f"PASS: {case} independent C and Swift consumers without CMake")
        return
    if case == "libyaml-configure-trace":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "37-libyaml/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: real libyaml configure-trace header C and Swift consumers without CMake")
        return
    if case == "libogg-configured-headers":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "34-libogg/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: real libogg auto-configured header C and Swift consumers without CMake")
        return
    if case == "unlisted-configured-header":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "37a-unlisted-configured-header/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: unlisted configure header independent C and Swift consumers without CMake")
        return
    if case in {"configured-header-build-include", "build-header-utility"}:
        consumer = work / "Consumer"
        fixture = "36-build-header-utility" if case == "build-header-utility" else "33-configured-header-build-include"
        shutil.copytree(EXAMPLES / fixture / "Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print(f"PASS: {case} independent C and Swift consumers without CMake")
        return
    if case in {"libpng-configured-header-utility", "libpng-build-header-utility"}:
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "32-libpng/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        if case == "libpng-configured-header-utility":
            print("PASS: real libpng independent Swift and C consumers verify PNG pixels in Debug and Release without CMake")
        else:
            print("PASS: libpng built-header utility independent Swift and C consumers verify PNG pixels in Debug and Release without CMake")
        return
    if case == "libspng-native-zlib":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "26-libspng/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: real libspng independent Swift and C consumers verify PNG pixels in Debug and Release without CMake")
        return
    if case == "native-zlib":
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "25-native-zlib/Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config, executable, env=env)
        print("PASS: native-zlib independent Swift and C consumers round-trip compressed data in Debug and Release")
        return
    if case == "public-source-sdk":
        # Prove the staged public headers, not the original include directories,
        # provide the transitive API for both native and Swift consumers.
        for folder in ("sdk", "transform", "value"):
            shutil.rmtree(staged / folder / "include")
        consumer = work / "Consumer"
        shutil.copytree(EXAMPLES / "07-public-source-sdk" / "Consumer", consumer)
        for config in ("debug", "release"):
            for executable in ("SwiftConsumer", "CConsumer"):
                run("swift", "run", "--package-path", consumer, "-c", config,
                    executable, env=env)
        print(f"PASS: {case} generated, built and ran independent consumers in Debug and Release without CMake")
        return
    if case in MULTI_PRODUCT_CASES:
        names = ["PublicConsumer"]
        if automatic:
            names += ["HiddenConsumer", "CombinedConsumer"]
        if case in NESTED_CPP_CASES:
            names += ["DetailConsumer", "NestedConsumer"]
            for folder in ("roota", "rootb", "shared", "hidden", "detail"):
                shutil.rmtree(staged / folder / "include")
        cpp = case in CPP_PRODUCT_CASES
        example_dir = "06-multi-product-cpp" if cpp else "05-multi-product"
        native_executable = "CppConsumer" if cpp else "CConsumer"
        for name in names:
            consumer = work / name
            shutil.copytree(EXAMPLES / example_dir / name, consumer)
            if cpp and case.endswith("17"):
                manifest_file = consumer / "Package.swift"
                manifest_file.write_text(manifest_file.read_text().replace(".cxx20", ".cxx17"))
            for config in ("debug", "release"):
                for executable in ("SwiftConsumer", native_executable):
                    flags = []
                    if name == "PublicConsumer" and executable == "SwiftConsumer" and automatic:
                        flags = ["-Xswiftc", "-DREQUIRE_UNSELECTED_FACADE_HIDDEN"]
                    run("swift", "run", "--package-path", consumer, "-c", config,
                        *flags, executable, env=env)
        # The explicit-selection package may expose an empty transitive
        # Clang module called Hidden. canImport alone is not API visibility.
        # Deliberately try to call its private function, and require the
        # specific compiler diagnostic (not an arbitrary build failure).
        rejected = subprocess.run(
            ["swift", "build", "--package-path", work / "PublicConsumer", "--target", "SwiftConsumer",
             "-Xswiftc", "-DCHECK_PRIVATE_API"],
            env=env, text=True, capture_output=True, timeout=180)
        if rejected.returncode == 0 or "cannot find 'hidden_offset' in scope" not in rejected.stderr + rejected.stdout:
            raise RuntimeError(f"Expected private API to be inaccessible in {case}: {rejected.stderr}{rejected.stdout}")
        if case in NESTED_CPP_CASES:
            for name in ("PublicConsumer", "HiddenConsumer", "CombinedConsumer"):
                rejected = subprocess.run(
                    ["swift", "build", "--package-path", work / name, "--target", "SwiftConsumer",
                     "-Xswiftc", "-DCHECK_PRIVATE_DETAIL_API"],
                    env=env, text=True, capture_output=True, timeout=180)
                if rejected.returncode == 0 or "cannot find 'detail_offset' in scope" not in rejected.stderr + rejected.stdout:
                    raise RuntimeError(f"Expected nested private API to be inaccessible: {rejected.stderr}{rejected.stdout}")
        print(f"PASS: {case} generated, built and ran independent consumers in Debug and Release without CMake")
        return
    consumer = work / "Consumer"
    if case == "c-adder":
        shutil.copytree(EXAMPLES / "01-c-adder" / "Consumer", consumer)
    elif case == "runtime-data":
        shutil.copytree(EXAMPLES / "04-runtime-data" / "Consumer", consumer)
    else:
        app = consumer / "Sources" / "Consumer"
        app.mkdir(parents=True)
        (app / "main.swift").write_text(f"import {target}\nprecondition({assertion})\n")
        (consumer / "Package.swift").write_text(f"""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "ExampleConsumer",
    dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "Consumer",
        dependencies: [.product(name: "{target}", package: "staged")])])
""")
    cwd = None
    if case == "runtime-data":
        cwd = work / "unrelated-directory"
        cwd.mkdir()
    for config in ("debug", "release"):
        result = run("swift", "run", "--package-path", consumer, "-c", config, "Consumer",
                     stdout=subprocess.PIPE, env=env, cwd=cwd)
        if case in {"c-adder", "runtime-data"} and result.stdout.strip() != "42":
            raise RuntimeError(f"{target} returned {result.stdout!r}, expected 42")
    print(f"PASS: {case} generated, built and ran in Debug and Release without CMake")


def snapshot_files(case, work):
    staged = work / ("CAdder" if case == "c-adder" else "staged")
    files = {"Package.swift": staged / "Package.swift"}
    if case in {"private-interface-source-leaves", "private-interface-xxhash-leaves", "private-interface-source-graph", "private-interface-shared-source", "nested-private-interface-source"}:
        modules = {"nested-private-interface-source": ("HashFacade", "JsonFacade", "JsonParser", "cjson", "xxhash"),
                   "private-interface-shared-source": ("HashFacade", "JsonFacade", "JsonParser", "cjson", "xxhash"),
                   "private-interface-source-graph": ("HashFacade", "JsonFacade", "JsonParser", "cjson", "xxhash"),
                   "private-interface-xxhash-leaves": ("xxhash", "Offset"),
                   "private-interface-source-leaves": ("First", "Second", "Third")}[case]
        for module in modules:
            relative = f"SwiftPMHeaders/{module}/module.modulemap"
            files[relative] = staged / relative
    if case in {"executable-source-chain", "executable-source-chain-all", "executable-source-chain-cpp"}:
        for module in ("One", "Two", "Three", "Four"):
            relative = f"SwiftPMHeaders/{module}/module.modulemap"
            files[relative] = staged / relative
    if case == "executable-xxhash-chain":
        for module in ("Lib1", "Lib2", "Lib3", "Lib4", "Lib5", "xxhash"):
            relative = f"SwiftPMHeaders/{module}/module.modulemap"
            files[relative] = staged / relative
    if case == "modular-cpp":
        relative = "SwiftPMHeaders/math_engine/module.modulemap"
        files[relative] = staged / relative
    if case == "libcbor-installed-directory":
        files["SwiftPMHeaders/cbor/module.modulemap"] = staged / "SwiftPMHeaders/cbor/module.modulemap"
    if case == "unlisted-configured-header":
        files["generated/config.h"] = staged / "generated/config.h"
    if case == "configured-c-source":
        for relative in ("generated/sdk.c", "generated/sdk.h"):
            files[relative] = staged / relative
    if case == "public-configured-diamond":
        files["single/Package.swift"] = work / "single/Package.swift"
        for node, name in (("leaf", "Leaf"), ("middle", "Middle"), ("side", "Side"), ("root", "Root")):
            for basename in ("module.modulemap", "_cmake2spm_umbrella.h"):
                relative = f"{node}/SwiftPMHeaders/{name}/{basename}"
                files[relative] = staged / relative
            relative = f"{node}/private/config.h"
            files[relative] = staged / relative
            if name != "Root":
                relative = f"single/{node}/SwiftPMHeaders/{name}/module.modulemap"
                files[relative] = work / relative
    if case == "double-conversion-installed" and platform.system() == "Linux":
        files["auto-linux/Package.swift"] = work / "auto/Package.swift"
    if case == "cjson-installed-graph":
        files["utils/Package.swift"] = work / "utils/Package.swift"
        files["base/Package.swift"] = work / "base/Package.swift"
    if case in PUBLIC_CONFIGURED_CASES:
        files["subset/Package.swift"] = work / "subset/Package.swift"
        files["subset/leaf/SwiftPMHeaders/Leaf/module.modulemap"] = work / "subset/leaf/SwiftPMHeaders/Leaf/module.modulemap"
        files["single/Package.swift"] = work / "single/Package.swift"
        for node, name in (("leaf", "Leaf"), ("middle", "Middle")):
            relative = f"single/{node}/SwiftPMHeaders/{name}/module.modulemap"
            files[relative] = work / relative
        for node, name in (("leaf", "Leaf"), ("middle", "Middle"), ("root", "Root")):
            for basename in ("module.modulemap", "_cmake2spm_umbrella.h"):
                relative = f"{node}/SwiftPMHeaders/{name}/{basename}"
                files[relative] = staged / relative
            relative = f"{node}/private/config.h"
            files[relative] = staged / relative
    if case == "libjpeg-turbo-public-prelude":
        for relative in ("SwiftPMHeaders/jpeg_static/_cmake2spm_public.h", "SwiftPMHeaders/jpeg_static/module.modulemap"):
            files[relative] = staged / relative
    if case == "native-threads-deep":
        files["all/Package.swift"] = work / "all/staged/Package.swift"
        for node, name in (("A", "WorkerA"), ("B", "WorkerB"), ("C", "WorkerC")):
            relative = f"{node}/SwiftPMHeaders/{name}/module.modulemap"
            files["all/" + relative] = work / "all/staged" / relative
        for name in ("WorkerA", "WorkerB"):
            for relative in (f"SwiftPMPrivateProducts/{name}/include/module.modulemap",
                             f"SwiftPMPrivateProducts/{name}/include/_cmake2spm_umbrella.h",
                             f"SwiftPMPrivateProducts/{name}/shim.cpp"):
                files["all/" + relative] = work / "all/staged" / relative
            relative = f"SwiftPMHeaders/{name}/module.modulemap"
            files[relative] = staged / relative
    if case in {"native-threads-source-graph", "native-threads-nonleaf"}:
        files["all/Package.swift"] = work / "all/staged/Package.swift"
        for relative in ("A/SwiftPMHeaders/WorkerA/module.modulemap", "B/SwiftPMHeaders/WorkerB/module.modulemap",
                         "B/SwiftPMHeaders/WorkerB/_cmake2spm_umbrella.h", "SwiftPMPrivateProducts/WorkerA/include/module.modulemap",
                         "SwiftPMPrivateProducts/WorkerA/include/_cmake2spm_umbrella.h", "SwiftPMPrivateProducts/WorkerA/shim.cpp"):
            files["all/" + relative] = work / "all/staged" / relative
        files["SwiftPMHeaders/WorkerA/module.modulemap"] = staged / "SwiftPMHeaders/WorkerA/module.modulemap"
    if case == "libxml2-native-threads":
        files["automatic/Package.swift"] = work / "automatic/staged/Package.swift"
    if case == "libuv-module-header":
        files["include/module.modulemap"] = staged / "include/module.modulemap"
        files["targetless/Package.swift"] = work / "targetless/staged/Package.swift"
        files["targetless/include/module.modulemap"] = work / "targetless/staged/include/module.modulemap"
    if case == "expat-installed-local-flags":
        relative = "SwiftPMHeaders/expat/module.modulemap"
        files[relative] = staged / relative
    if case in {"split-installed-directories", "split-installed-package-metadata", "configured-source-list", "unused-threads-probe"}:
        for relative in ("api_config.h", "private_config.h",
                         "SwiftPMHeaders/SplitDirectoryHeaders/api.h",
                         "SwiftPMHeaders/SplitDirectoryHeaders/api_config.h"):
            files[relative] = staged / relative
    if case == "split-installed-headers":
        for relative in ("config.h", "SwiftPMHeaders/SplitHeaders/api.h", "SwiftPMHeaders/SplitHeaders/config.h"):
            files[relative] = staged / relative
    if case == "overlapping-header-file-sets":
        relative = "SwiftPMHeaders/MembershipSDK/Public.h"
        files[relative] = staged / relative
    if case == "configured-cpp-source":
        for relative in ("generated/value.cpp", "SwiftPMHeaders/ConfiguredCpp/value.hpp"):
            files[relative] = staged / relative
    if case == "multiple-header-filesets":
        relative = "SwiftPMHeaders/MultiFileSetSDK/SDK/Config.h"
        files[relative] = staged / relative
    if case == "public-header-fileset":
        relative = "SwiftPMHeaders/FileSetSDK/FileSet/Config.h"
        files[relative] = staged / relative
    if case == "libyaml-configure-trace":
        files["config.h"] = staged / "include/config.h"
    if case == "private-configured-graph":
        files["all/Package.swift"] = work / "all/Package.swift"
        files["mixed/Package.swift"] = work / "mixed/Package.swift"
        for node, name in (("leaf", "Leaf"), ("middle", "Middle"), ("root", "Root")):
            relative = f"mixed/{node}/SwiftPMHeaders/{name}/module.modulemap"
            files[relative] = work / relative
        for name in ("Leaf", "Middle"):
            relative = f"SwiftPMHeaders/{name}/module.modulemap"
            files[relative] = staged / relative
    if case == "independent-binary-products":
        for name in ("number", "bonus"):
            relative = f"SwiftPMBinaryArtifacts/{name}.artifactbundle/include/module.modulemap"
            files[relative] = staged / relative
    if case in FIND_ARCHIVE_CASES:
        relative = "SwiftPMBinaryArtifacts/number.artifactbundle/include/module.modulemap"
        files[relative] = staged / relative
    if case == "multiple-inferred-linux-generated-maps":
        for name in ("First", "Second"):
            relative = f"SwiftPMBinaryArtifacts/{name}.artifactbundle/include/module.modulemap"
            files[relative] = staged / relative
    if case == "build-header-utility":
        files["generated/version.h"] = staged / "generated/version.h"
    if case == "runtime-data":
        files["Resources.swift"] = staged / "SwiftPMResources" / "Resources.swift"
    if case in {"fetched-system-includes", "fetched-multitarget-gmock"}:
        for name in ("gtest", "gmock") if case == "fetched-multitarget-gmock" else ("gtest",):
            relative = f"SwiftPMHeaders/{name}/module.modulemap"
            files[relative] = staged / relative
    if case == "multiple-targets-fetchcontent":
        for name in ("Inner", "Outer"):
            relative = f"SwiftPMHeaders/{name}/module.modulemap"
            files[relative] = staged / relative
    if case == "nested-fetchcontent-source-subdir":
        relative = "SwiftPMHeaders/TinyValue/module.modulemap"
        files[relative] = staged / relative
    if case in {"fetchcontent-source-subdir", "normal-pinned-git-subdir"}:
        relative = "SwiftPMHeaders/xxhash/module.modulemap"
        files[relative] = staged / relative
    if case == "configured-fetchcontent":
        for name in ("cjson", "pugixml_static"):
            relative = f"SwiftPMHeaders/{name}/module.modulemap"
            files[relative] = staged / relative
    if case == "multiple-fetchcontent-cpp20":
        relative = "SwiftPMHeaders/pugixml_static/module.modulemap"
        files[relative] = staged / relative
    if case in {"multiple-fetchcontent", "automatic-fetchcontent", "normal-pinned-git"} | (PUBLIC_FETCH_CASES - PUBLIC_CPP_FETCH_CASES):
        relative = "SwiftPMHeaders/cjson/module.modulemap"
        files[relative] = staged / relative
    if case in PUBLIC_CPP_FETCH_CASES:
        relative = "SwiftPMHeaders/pugixml_static/module.modulemap"
        files[relative] = staged / relative
    if case in PRIVATE_SOURCE_CASES:
        for name in ("SDK", "Transform", "Detail"):
            relative = f"{name.lower()}/SwiftPMHeaders/{name}/module.modulemap"
            files[relative] = staged / relative
        if case.endswith("-auto"):
            for name in ("Transform", "Detail"):
                for suffix in ("shim.c", "include/module.modulemap"):
                    relative = f"SwiftPMPrivateProducts/{name}/{suffix}"
                    files[relative] = staged / relative
    if case == "public-source-sdk":
        for name in ("SDK", "Transform", "Value"):
            relative = f"{name.lower()}/SwiftPMHeaders/{name}/module.modulemap"
            files[relative] = staged / relative
    if case in CPP_PRODUCT_CASES:
        for name in ("SwiftPMPrivateProducts/Hidden/include/module.modulemap",
                     "SwiftPMPrivateProducts/Hidden/shim.cpp"):
            files[name] = staged / name
    if case in NESTED_CPP_CASES:
        for name in ("SwiftPMPrivateProducts/Detail/include/module.modulemap",
                     "SwiftPMPrivateProducts/Detail/shim.cpp"):
            files[name] = staged / name
    return files


def sync_snapshots(cases, update):
    # Copy only the declared generated files, never a whole staged package.
    index = read_snapshot_index()
    for case, work in cases:
        for name, generated in snapshot_files(case, work).items():
            snapshot = snapshot_directory(case, index) / name
            if update:
                snapshot.parent.mkdir(parents=True, exist_ok=True)
                snapshot.write_bytes(generated.read_bytes())
                if name not in index[case]["files"]:
                    index[case]["files"].append(name)
                    index[case]["files"].sort()
            elif name not in index[case]["files"] or not snapshot.is_file() or snapshot.read_bytes() != generated.read_bytes():
                raise RuntimeError(
                    f"Generated {case}/{name} differs from {snapshot.relative_to(ROOT)}. "
                    "Inspect the changes and rerun with --update-snapshots on a supported platform."
                )
        if not update:
            print(f"PASS: {case} generated files match committed snapshots")
    if update:
        INDEX_PATH.write_text(json.dumps(index, indent=2, sort_keys=True) + "\n", encoding="utf-8")


def verify_checked_in_packages(cases):
    """Build direct examples from their checked-in manifest, without CMake."""
    index = read_snapshot_index()
    for case, work in cases:
        if not index[case].get("directBuild", False):
            continue
        package = work / "checked-in"
        shutil.copytree(snapshot_directory(case, index), package,
                        ignore=shutil.ignore_patterns(".build", ".swiftpm"))
        blocker = work / "checked-in-no-cmake"
        blocker.mkdir()
        script = blocker / "cmake"
        script.write_text("#!/bin/sh\nexit 99\n")
        script.chmod(0o755)
        env = {**os.environ, "PATH": str(blocker) + os.pathsep + os.environ["PATH"]}
        for config in ("debug", "release"):
            run("swift", "build", "--package-path", package, "--scratch-path",
                work / "checked-in-build", "-c", config, env=env)
        print(f"PASS: {case} checked-in Package.swift builds without CMake")


def archive_verified_examples(cases, destination):
    # Keep the artifact layout aligned with the committed generated files.
    # Only include examples actually verified by the runner on this platform.
    destination.mkdir()
    for case, work in cases:
        for name, generated in snapshot_files(case, work).items():
            if generated.is_symlink() or not generated.is_file():
                raise RuntimeError(f"Expected a regular generated file for {case}/{name}")
            target = destination / case / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(generated, target)
    print("PASS: archived verified generated example files", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--case", choices=CASES, action="append", help="Run only this example; repeatable.")
    parser.add_argument("--workers", type=positive_int, default=1,
                        help="Verify independent cases concurrently (default: 1).")
    parser.add_argument("--build-jobs", type=positive_int,
                        help="Limit SwiftPM and CMake build concurrency per case.")
    parser.add_argument("--output", type=Path, help="Save inputs and generated packages in a new directory.")
    parser.add_argument("--artifacts", type=Path,
                        help="Copy checked generated files to a new artifact directory.")
    parser.add_argument("--manifest-only", action="store_true", help="Generate and parse without building.")
    parser.add_argument("--converter", type=Path,
                        default=Path(os.environ.get("CMAKE2SPM_BIN", ROOT / "build" / "cmake2spm")))
    snapshots = parser.add_mutually_exclusive_group()
    snapshots.add_argument("--check-snapshots", action="store_true",
                           help="Compare verified generated files with committed snapshots.")
    snapshots.add_argument("--update-snapshots", action="store_true",
                           help="Refresh committed snapshots after successful consumer builds.")
    options = parser.parse_args()
    if options.workers > 1 and options.build_jobs is None:
        parser.error("--workers > 1 requires --build-jobs to bound compiler concurrency")
    configure_build_jobs(options.build_jobs)
    sys.stdout.reconfigure(line_buffering=True)
    if set(read_snapshot_index()) != set(CASES):
        parser.error("Every verification case must have an example-local entry in examples/snapshots.json")
    if options.artifacts:
        if not options.check_snapshots:
            parser.error("--artifacts requires --check-snapshots")
        if options.artifacts.exists() or options.artifacts.is_symlink():
            parser.error("--artifacts must name a new directory")
    if options.manifest_only and (options.check_snapshots or options.update_snapshots):
        parser.error("snapshot verification and updates require consumer builds")
    if options.case and MIXED_CASES.intersection(options.case) and platform.system() != "Darwin" and not options.manifest_only:
        parser.error("mixed-sdk execution requires macOS; use --manifest-only to inspect it on Linux")
    if options.case and LINUX_ONLY_CASES.intersection(options.case) and platform.system() != "Linux":
        parser.error("the selected example requires Linux")
    if options.case and {"libpng-configured-header-utility", "libpng-build-header-utility"}.intersection(options.case) and platform.machine() != "x86_64":
        parser.error("the libpng snapshot requires native x86_64 Linux")
    converter = options.converter.resolve()

    def selected(root):
        verified = []
        for case in dict.fromkeys(options.case or CASES):
            if case in MIXED_CASES and not options.manifest_only and platform.system() != "Darwin":
                print(f"SKIP: {case} runtime requires macOS")
                continue
            if case in LINUX_ONLY_CASES and platform.system() != "Linux":
                print(f"SKIP: {case} requires Linux")
                continue
            if case in {"libpng-configured-header-utility", "libpng-build-header-utility"} and platform.machine() != "x86_64":
                print(f"SKIP: {case} snapshot requires x86_64 Linux")
                continue
            work = root / case
            work.mkdir()
            verified.append((case, work))
        verify_selected(verify, verified, converter, options.manifest_only, options.workers, options.build_jobs)
        if options.check_snapshots or options.update_snapshots:
            sync_snapshots(verified, options.update_snapshots)
            verify_checked_in_packages(verified)
        if options.artifacts:
            archive_verified_examples(verified, options.artifacts.resolve())

    if options.output:
        root = options.output.resolve()
        root.mkdir()
        selected(root)
    else:
        with tempfile.TemporaryDirectory(prefix="cmake2spm-examples-") as tmp:
            selected(Path(tmp).resolve())


if __name__ == "__main__":
    main()
