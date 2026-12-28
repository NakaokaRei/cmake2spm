"""Convert a parent and pinned CMake-only dependency into one source package."""
from contextlib import redirect_stderr, redirect_stdout
from email.utils import parsedate_to_datetime
from hashlib import sha256
import io
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
import urllib.request

URL = "https://codeload.github.com/DaveGamble/cJSON/tar.gz/refs/tags/v1.7.19"
DIGEST = "7fa616e3046edfa7a28a32d5f9eacfd23f92900fe1f8ccd988c1662f30454562"


def snapshot(root):
    return {path.relative_to(root): path.read_bytes() for path in root.rglob("*") if path.is_file()}


def transient_fixture_download_delay(stderr):
    """Return a bounded retry delay only for a confirmed pinned fixture HTTP error."""
    if not all(marker in stderr for marker in (
            "Each download failed!", "status_code: 22",
            "cmake2spm: cmake failed")):
        return None
    failed_urls = re.findall(r"error: downloading '([^']+)' failed", stderr)
    allowed = {
        "https://raw.githubusercontent.com/NakaokaRei/cmake2spm/78a34812b9871d1975038b848811c007245dde96/tests/fixtures/nested-fetchcontent/mid.tar.gz",
        "https://raw.githubusercontent.com/NakaokaRei/cmake2spm/8d77d578f016c544caa9cf20d6169b311dc30654/tests/fixtures/nested-fetchcontent/twin.tar.gz",
    }
    if not failed_urls or any(url not in allowed for url in failed_urls):
        return None
    if re.search(r"(?i)hash mismatch|hash verification failed|checksum mismatch", stderr):
        return None
    errors = re.findall(r"The requested URL returned error:\s*(\d{3})", stderr)
    if not errors or any(code not in {"429", "502", "503", "504"} for code in errors):
        return None
    # Do not retry before the server allows it, or wait beyond a bounded
    # integration-test retry window. An HTTP-date Retry-After is left alone.
    headers = re.findall(r"(?im)^\s*retry-after:\s*(\S[^\r\n]*)$", stderr)
    if any(not value.strip().isdigit() for value in headers):
        return None
    delay = max([45, *(int(value.strip()) for value in headers)])
    if delay > 120:
        return None
    # Repeated 503s from the pinned archive endpoint carried a five-minute
    # Expires header. Allow the advertised lifetime to elapse before the one
    # retry. This is a bounded best effort, not a guarantee of recovery.
    if set(errors) == {"503"}:
        dates = re.findall(r"(?im)^\s*date:[ \t]*(\S[^\r\n]*)$", stderr)
        expiries = re.findall(r"(?im)^\s*expires:[ \t]*(\S[^\r\n]*)$", stderr)
        if len(dates) == len(expiries) == 1:
            try:
                issued = parsedate_to_datetime(dates[0].strip())
                expires = parsedate_to_datetime(expiries[0].strip())
                lifetime = (expires - issued).total_seconds()
            except (TypeError, ValueError, OverflowError):
                lifetime = 0
            if 0 < lifetime <= 300:
                delay = max(delay, int(lifetime) + 5)
    return delay


def run_pinned_stage(command, source, output, original, *, runner=subprocess.run, sleep=time.sleep):
    """Retry a positive nested HTTPS fixture once; never change pins or accept failure."""
    assert not output.exists() and not output.is_symlink() and snapshot(source) == original
    for attempt in range(2):
        result = runner(command, capture_output=True, text=True, timeout=150)
        print(result.stdout, end="", flush=True)
        print(result.stderr, end="", file=sys.stderr, flush=True)
        if result.returncode == 0:
            return
        delay = transient_fixture_download_delay(result.stderr)
        if (attempt != 0 or delay is None or output.exists() or output.is_symlink()
                or snapshot(source) != original):
            result.check_returncode()
        print(f"Retrying pinned HTTPS fixture after {delay} seconds", flush=True)
        sleep(delay)


def verify_pinned_stage_retry(work):
    """Local controlled failures prove exact URL/status, retry cap, and clean-state checks."""
    work.mkdir()
    source = work / "source"
    source.mkdir()
    fixture = source / "CMakeLists.txt"
    fixture.write_text("original\n")
    output = work / "stage"
    original = snapshot(source)
    cmd = ["fixture", "--stage-dir", str(output)]
    failure = ("Each download failed!\n"
               "error: downloading 'https://raw.githubusercontent.com/NakaokaRei/cmake2spm/78a34812b9871d1975038b848811c007245dde96/tests/fixtures/nested-fetchcontent/mid.tar.gz' failed\n"
               "status_code: 22\n"
               "  retry-after: 60\n"
               "  The requested URL returned error: 503\n"
               "cmake2spm: cmake failed\n")

    def exercise(log, *, second_success=False, expected_delays=(), mutate=None):
        calls, delays = [], []
        def runner(command, **options):
            assert command == cmd and options == dict(capture_output=True, text=True, timeout=150)
            calls.append(command)
            if len(calls) == 1 and mutate is not None:
                mutate()
            success = second_success and len(calls) == 2
            return subprocess.CompletedProcess(command, 0 if success else 1, "", "" if success else log)
        stdout, stderr = io.StringIO(), io.StringIO()
        try:
            # Controlled failures should not appear as actual download errors in CI logs.
            with redirect_stdout(stdout), redirect_stderr(stderr):
                run_pinned_stage(cmd, source, output, original, runner=runner, sleep=delays.append)
        except subprocess.CalledProcessError:
            assert not second_success or len(calls) == 1
        else:
            assert second_success and len(calls) == 2
        assert delays == list(expected_delays), delays
        assert len(calls) == 1 + len(delays), calls
        assert stdout.getvalue().count("Retrying pinned HTTPS fixture") == len(delays)
        assert log in stderr.getvalue()
        if output.exists():
            output.rmdir()
        fixture.write_text("original\n")

    exercise(failure, second_success=True, expected_delays=(60,))
    exercise(failure, expected_delays=(60,))
    cached_failure = (failure + "  date: Fri, 25 Dec 2026 13:59:48 GMT\n"
                      "  expires: Fri, 25 Dec 2026 14:04:48 GMT\n")
    exercise(cached_failure, second_success=True, expected_delays=(305,))
    exercise(cached_failure, expected_delays=(305,))
    exercise(cached_failure.replace("14:04:48", "14:59:48"),
             second_success=True, expected_delays=(60,))
    exercise(cached_failure.replace("error: 503", "error: 429"), second_success=True, expected_delays=(60,))
    exercise(cached_failure.replace("Fri, 25 Dec 2026 14:04:48 GMT", "invalid"),
             second_success=True, expected_delays=(60,))
    exercise(cached_failure.replace("retry-after: 60", "retry-after: 3600"))
    exercise(failure.replace("error: 503", "error: 429").replace("retry-after: 60", "retry-after: 0"),
             second_success=True, expected_delays=(45,))
    exercise(failure.replace("retry-after: 60\n", ""), second_success=True, expected_delays=(45,))
    exercise(failure.replace("error: 503", "error: 404"))
    exercise(failure.replace("retry-after: 60", "retry-after: 3600"))
    exercise(failure.replace("retry-after: 60", "retry-after: Wed, 21 Oct 2026 07:28:00 GMT"))
    exercise(failure + "hash verification failed\n")
    exercise(failure.replace("raw.githubusercontent.com/NakaokaRei/cmake2spm", "example.com"))
    exercise(failure.replace("78a34812b9871d1975038b848811c007245dde96", "master"))
    exercise(failure.replace("mid.tar.gz", "unrelated.tar.gz"))
    exercise(failure.replace("78a34812b9871d1975038b848811c007245dde96/tests/fixtures/nested-fetchcontent/mid.tar.gz",
                             "8d77d578f016c544caa9cf20d6169b311dc30654/tests/fixtures/nested-fetchcontent/twin.tar.gz"),
             second_success=True, expected_delays=(60,))
    exercise(failure + "error: downloading 'https://example.com/archive.tar.gz' failed\n")
    exercise("unsupported CMake target\n")
    exercise(failure, mutate=output.mkdir)
    exercise(failure, mutate=lambda: fixture.write_text("changed\n"))
    print("PASS: pinned HTTPS fixture retries only bounded transient download failures", flush=True)



def block_cmake(work):
    blocked = work / "bin"
    blocked.mkdir()
    (blocked / "cmake").write_text("#!/bin/sh\necho 'Unexpected CMake invocation' >&2\nexit 99\n")
    (blocked / "cmake").chmod(0o755)
    return dict(os.environ, PATH=str(blocked) + os.pathsep + os.environ["PATH"],
               https_proxy="http://127.0.0.1:9", http_proxy="http://127.0.0.1:9",
               all_proxy="http://127.0.0.1:9", no_proxy="")


def verify(work):
    parent = work / "parent"
    (parent / "include").mkdir(parents=True)
    vendor = parent / "vendor"
    vendor.mkdir()

    archive = work / "cjson.tar.gz"
    with urllib.request.urlopen(URL, timeout=60) as response:
        archive.write_bytes(response.read(20_000_001))
    if sha256(archive.read_bytes()).hexdigest() != DIGEST:
        raise RuntimeError("Pinned cJSON archive checksum mismatch")
    with tarfile.open(archive) as source:
        source.extractall(vendor, filter="data")

    (parent / "CMakeLists.txt").write_text(f"""cmake_minimum_required(VERSION 4.2)
project(JsonWrapper LANGUAGES C)
include(FetchContent)
FetchContent_Declare(json_vendor URL "{URL}" URL_HASH SHA256={DIGEST})
FetchContent_MakeAvailable(json_vendor)
add_library(JsonWrapper STATIC wrapper.c)
target_include_directories(JsonWrapper PUBLIC include PRIVATE "${{json_vendor_SOURCE_DIR}}")
target_link_libraries(JsonWrapper PRIVATE cjson)
""")
    (parent / "include" / "wrapper.h").write_text("int wrapper_answer(void);\n")
    (parent / "assets").mkdir()
    (parent / "assets/defaults.json").write_text("{\"value\":42}\n")
    (parent / "wrapper.c").write_text(r"""#include "wrapper.h"
#include "cJSON.h"

int wrapper_answer(void) {
    cJSON *root = cJSON_Parse("{\"answer\":42}");
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, "answer");
    const int answer = cJSON_IsNumber(item) ? item->valueint : -1;
    cJSON_Delete(root);
    return answer;
}
""")
    fixture = snapshot(parent)
    pack = work / "staged"
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build" / "cmake2spm"))
    command = [converter, str(parent), "JsonWrapper", "--headers", "include",
               "-DBUILD_SHARED_LIBS=OFF", "-DENABLE_CJSON_TEST=OFF", "-DENABLE_CUSTOM_COMPILER_FLAGS=OFF",
               "-DCMAKE_BUILD_TYPE=SwiftPM", "-DCMAKE_POLICY_VERSION_MINIMUM=3.5", "--omit-flag=-fvisibility=hidden",
               "--resource-dir", "assets"]
    spec = "json_vendor=vendor/cJSON-1.7.19"

    def reject(specification, expected, *extra):
        output = work / "rejected"
        result = subprocess.run([*command, "--fetchcontent-source", specification, "--stage-dir", str(output), *extra],
                                capture_output=True, text=True)
        if result.returncode == 0 or expected not in result.stderr or output.exists():
            raise RuntimeError(f"Expected {expected!r} without staged output:\n{result.stdout}\n{result.stderr}")

    reject("json_vendor=../outside", "requires a relative, in-project source directory")
    reject("json_vendor=vendor/missing", "requires an existing source subdirectory")
    reject(spec, "cannot be combined with -DFETCHCONTENT_ overrides", "-DFETCHCONTENT_FULLY_DISCONNECTED=OFF")
    recipe_path = parent / "CMakeLists.txt"
    recipe = recipe_path.read_text()
    recipe_path.write_text(recipe.replace("target_link_libraries(JsonWrapper PRIVATE cjson)", ""))
    reject(spec, "must reach at least one static target")
    recipe_path.write_text(recipe.replace("URL_HASH SHA256=", 'BINARY_DIR "${CMAKE_BINARY_DIR}/decoy" URL_HASH SHA256='))
    reject(spec, "does not match the staged source and expected build directory")
    recipe_path.write_text(recipe)
    subprocess.run([*command, "--fetchcontent-source", spec, "--stage-dir", str(pack)], check=True)
    if snapshot(parent) != fixture:
        raise RuntimeError("FetchContent conversion modified the original checkout")
    manifest = (pack / "Package.swift").read_text()
    if ('dependencies: ["cjson"]' not in manifest or 'sources: ["vendor/cJSON-1.7.19/cJSON.c"]' not in manifest
            or 'products: [.library(name: "JsonWrapper", targets: ["JsonWrapper"]), .library(name: "JsonWrapperResources", targets: ["JsonWrapperResources"])]' not in manifest
            or "file://" in manifest or str(work) in manifest or ".binaryTarget(" in manifest):
        raise RuntimeError("Generated manifest must contain a private portable cJSON source target")
    if (pack / "vendor" / "cJSON-1.7.19" / "Package.swift").exists():
        raise RuntimeError("The fetched library must not require its own Package.swift")

    archived_source = pack / "vendor" / "cJSON-1.7.19"
    expected_cjson = (archived_source / "cJSON.c").read_bytes()
    shutil.rmtree(vendor)
    fresh = snapshot(parent)
    auto_command = [*command, "--auto-fetchcontent", "--stage-dir", str(work / "auto")]

    def reject_auto(contents, expected, *extra):
        recipe_path.write_text(contents)
        result = subprocess.run([*auto_command, *extra], capture_output=True, text=True, timeout=150)
        if result.returncode == 0 or expected not in result.stderr or (work / "auto").exists():
            raise RuntimeError(f"Expected {expected!r} without automatic staged output:\n{result.stdout}\n{result.stderr}")

    reject_auto(recipe, "cannot be combined with CMake acquisition", "-DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=some-provider.cmake")
    reject_auto(recipe.replace(f" URL_HASH SHA256={DIGEST}", ""), "requires a single HTTPS URL and a SHA256 URL_HASH")
    reject_auto(recipe.replace(f'URL "{URL}"', 'GIT_REPOSITORY "https://github.com/DaveGamble/cJSON.git"'),
                "Git requires one HTTPS Git URL and a full commit SHA")
    reject_auto(recipe.replace("URL_HASH SHA256=", 'BINARY_DIR "${CMAKE_BINARY_DIR}/decoy" URL_HASH SHA256='),
                "requires fresh default FetchContent paths")
    reject_auto(recipe.replace(f"URL_HASH SHA256={DIGEST}", f"URL_HASH SHA256={DIGEST} URL_HASH SHA256={DIGEST}"),
                "cannot use duplicate declaration keys")
    reject_auto(recipe.replace(DIGEST, "0" * 64), "Hash mismatch", "-DCMAKE_MESSAGE_LOG_LEVEL=VERBOSE")
    recipe_path.write_text(recipe)
    subprocess.run(auto_command, check=True, timeout=150)
    if snapshot(parent) != fresh:
        raise RuntimeError("Automatic conversion modified the original checkout")
    auto = work / "auto"
    automatic_source = auto / "SwiftPMFetchContent" / "json_vendor"
    if (automatic_source / "cJSON.c").read_bytes() != expected_cjson:
        raise RuntimeError("Automatically acquired source differs from the pinned cJSON snapshot")
    if (auto / "Package.swift").read_text() != manifest.replace(
            "vendor/cJSON-1.7.19", "SwiftPMFetchContent/json_vendor"):
        raise RuntimeError("Automatic and manual conversion must emit equivalent source manifests")
    shutil.rmtree(parent)
    for package, dep in ((pack, archived_source), (auto, automatic_source)):
        (package / "CMakeLists.txt").unlink()
        (dep / "CMakeLists.txt").unlink()
    env = block_cmake(work)
    consumer = work / "consumer"
    app = consumer / "Sources" / "Smoke"
    app.mkdir(parents=True)
    consumer_recipe = """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke",
    dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "Smoke", dependencies: [
        .product(name: "JsonWrapper", package: "staged"),
        .product(name: "JsonWrapperResources", package: "staged")
    ])])
"""
    (app / "main.swift").write_text(r'''import Foundation
import JsonWrapper
import JsonWrapperResources
precondition(wrapper_answer() == 42)
let defaults = Resources.directory!.appendingPathComponent("assets/defaults.json")
let config = try String(contentsOf: defaults, encoding: .utf8)
precondition(config == "{\"value\":42}\n")
''')
    for package in (pack, auto):
        (consumer / "Package.swift").write_text(consumer_recipe.replace("staged", package.name))
        for configuration in ("debug", "release"):
            subprocess.run(["swift", "run", "--package-path", str(consumer),
                            "--scratch-path", str(work / f"build-{package.name}"), "-c", configuration, "Smoke"],
                           env=env, check=True)
    print("PASS: manual and automatic FetchContent cJSON source packages (debug and release)", flush=True)
    print("PASS: project resources with automatic and manual pinned cJSON", flush=True)


def verify_cxx(work, dual=False):
    parent = work / "parent"
    include = parent / "include"
    include.mkdir(parents=True)
    (parent / "CMakeLists.txt").write_text("""cmake_minimum_required(VERSION 4.2)
project(XmlWrapper LANGUAGES CXX)
include(FetchContent)
FetchContent_Declare(xml_vendor
    URL "https://codeload.github.com/zeux/pugixml/tar.gz/refs/tags/v1.15"
    URL_HASH SHA256=b39647064d9e28297a34278bfb897092bf33b7c487906ddfc094c9e8868bddcb)
FetchContent_MakeAvailable(xml_vendor)
add_library(XmlWrapper STATIC wrapper.cpp)
target_include_directories(XmlWrapper PUBLIC include)
target_link_libraries(XmlWrapper PRIVATE pugixml::static)
""")
    (include / "wrapper.h").write_text("""#ifndef XML_WRAPPER_H
#define XML_WRAPPER_H
#ifdef __cplusplus
int xml_value(const char *text);
extern "C" {
#endif
int xml_value_c(const char *text);
#ifdef __cplusplus
}
#endif
#endif
""")
    (parent / "wrapper.cpp").write_text("""#include "wrapper.h"
#include "pugixml.hpp"
int xml_value(const char *text) {
    pugi::xml_document doc;
    if (!doc.load_string(text)) return -1;
    return doc.child("root").child("value").text().as_int(-1);
}
extern "C" int xml_value_c(const char *text) { return xml_value(text); }
""")
    recipe_file = parent / "CMakeLists.txt"
    if dual:
        recipe_file.write_text(recipe_file.read_text().replace(
            "project(XmlWrapper LANGUAGES CXX)", "project(XmlWrapper LANGUAGES C CXX)").replace(
            "FetchContent_MakeAvailable(xml_vendor)", f"""FetchContent_Declare(json_vendor
    URL "{URL}" URL_HASH SHA256={DIGEST})
FetchContent_MakeAvailable(xml_vendor json_vendor)""").replace(
            "PRIVATE pugixml::static)", "PRIVATE pugixml::static cjson)"))
        header = include / "wrapper.h"
        header.write_text(header.read_text().replace("int xml_value(const char *text);",
                          "int xml_value(const char *text);\nint json_value(const char *text);"))
        wrapper = parent / "wrapper.cpp"
        wrapper.write_text(wrapper.read_text() + """
#include "cJSON.h"
int json_value(const char *text) {
    auto *doc = cJSON_Parse(text);
    auto *value = cJSON_GetObjectItemCaseSensitive(doc, "value");
    const int result = cJSON_IsNumber(value) ? value->valueint : -1;
    cJSON_Delete(doc);
    return result;
}
""")
        recipe_file.write_text(recipe_file.read_text() +
            'target_include_directories(XmlWrapper PRIVATE "${json_vendor_SOURCE_DIR}")\n')
    fixture = snapshot(parent)
    pack = work / "package"
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build" / "cmake2spm"))
    command = [converter, str(parent), "XmlWrapper", "--headers", "include",
               "--auto-fetchcontent", "--stage-dir", str(pack), "-DBUILD_SHARED_LIBS=OFF",
               "-DPUGIXML_BUILD_TESTS=OFF", "-DPUGIXML_INSTALL=OFF",
               "-DCMAKE_CXX_STANDARD=17", "-DCMAKE_CXX_EXTENSIONS=OFF", "--omit-flag=-fPIC",
               "--link-library", "m@linux"]
    if dual:
        command += ["-DENABLE_CJSON_TEST=OFF", "-DENABLE_CUSTOM_COMPILER_FLAGS=OFF",
                    "-DCMAKE_BUILD_TYPE=SwiftPM", "-DCMAKE_POLICY_VERSION_MINIMUM=3.5",
                    "--omit-flag=-fvisibility=hidden"]
        recipe = recipe_file.read_text()
        recipe_file.write_text(recipe.replace("PRIVATE pugixml::static cjson)", "PRIVATE pugixml::static)"))
        rejected = subprocess.run(command, capture_output=True, text=True, timeout=150)
        if (rejected.returncode == 0 or pack.exists() or
                "reach at least one static target per acquired" not in rejected.stderr):
            raise RuntimeError(f"Expected an unused archive to fail:\n{rejected.stdout}\n{rejected.stderr}")
        recipe_file.write_text(recipe)
    else:
        rejected = subprocess.run([*command, "--module-name", "pugixml_static"],
                                  capture_output=True, text=True, timeout=150)
        if (rejected.returncode == 0 or pack.exists() or
                "Invalid or duplicate SwiftPM target name: pugixml_static" not in rejected.stderr):
            raise RuntimeError(f"Expected normalized name collision to fail:\n{rejected.stdout}\n{rejected.stderr}")
    subprocess.run(command, check=True, timeout=150)
    if snapshot(parent) != fixture:
        raise RuntimeError("FetchContent C++ conversion modified the original checkout")
    manifest = (pack / "Package.swift").read_text()
    expected = ('dependencies: ["pugixml_static"]', 'name: "pugixml_static"',
                'sources: ["SwiftPMFetchContent/xml_vendor/src/pugixml.cpp"]',
                'products: [.library(name: "XmlWrapper", targets: ["XmlWrapper"])]',
                'cxxLanguageStandard: .cxx17')
    if dual:
        expected = tuple(x for x in expected if not x.startswith("dependencies:")) + (
            'dependencies: ["pugixml_static", "cjson"]',
            'sources: ["SwiftPMFetchContent/json_vendor/cJSON.c"]',
        )
    if any(part not in manifest for part in expected) or str(work) in manifest or ".package(" in manifest:
        raise RuntimeError("The staged package must preserve the private C++ source target")
    shutil.rmtree(parent)
    (pack / "CMakeLists.txt").unlink()
    (pack / "SwiftPMFetchContent" / "xml_vendor" / "CMakeLists.txt").unlink()
    if dual:
        (pack / "SwiftPMFetchContent" / "json_vendor" / "CMakeLists.txt").unlink()
    env = block_cmake(work)
    consumer = work / "consumer"
    app = consumer / "Sources" / "Smoke"
    app.mkdir(parents=True)
    (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke",
    dependencies: [.package(path: "../package")],
    targets: [.executableTarget(name: "Smoke", dependencies: [
        .product(name: "XmlWrapper", package: "package")
    ], swiftSettings: [.interoperabilityMode(.Cxx)])])
""")
    (app / "main.swift").write_text("""import XmlWrapper
precondition(xml_value("<root><value>42</value></root>") == 42)
precondition(xml_value("not XML") == -1)
""")
    if dual:
        source = app / "main.swift"
        source.write_text(source.read_text() + 'precondition(json_value(#"{"value":42}"#) == 42)\n')
    for configuration in ("debug", "release"):
        subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", configuration, "Smoke"],
                       env=env, check=True)
    if not dual:
        # An independent Swift package uses the C ABI, not the C++ importer.
        c_consumer = work / "c-consumer"
        c_app = c_consumer / "Sources" / "Smoke"
        c_app.mkdir(parents=True)
        swift_manifest = (consumer / "Package.swift").read_text()
        plain_manifest = swift_manifest.replace(", swiftSettings: [.interoperabilityMode(.Cxx)]", "")
        if "interoperabilityMode" in plain_manifest:
            raise RuntimeError("The plain Swift consumer must not enable C++ interoperability")
        (c_consumer / "Package.swift").write_text(plain_manifest)
        (c_app / "main.swift").write_text("""import XmlWrapper
precondition(xml_value_c("<root><value>42</value></root>") == 42)
precondition(xml_value_c("not XML") == -1)
""")
        for configuration in ("debug", "release"):
            subprocess.run(["swift", "run", "--package-path", str(c_consumer), "-c", configuration, "Smoke"],
                           env=env, check=True)
        print("PASS: C ABI consumer of the staged pugixml package without C++ interoperability", flush=True)
    print("PASS: pinned C++ FetchContent pugixml built from source (debug and release)", flush=True)


def verify_owned_header_rejections(work):
    parent = work / "parent"
    dependency = parent / "vendor" / "leaf"
    dependency.mkdir(parents=True)
    (parent / "include").mkdir()
    (parent / "CMakeLists.txt").write_text("""cmake_minimum_required(VERSION 4.5)
project(Wrapper LANGUAGES C)
include(FetchContent)
FetchContent_Declare(leaf URL "https://example.invalid/leaf.tar.gz")
FetchContent_MakeAvailable(leaf)
add_library(Wrapper STATIC wrapper.c)
target_include_directories(Wrapper PUBLIC include)
target_link_libraries(Wrapper PRIVATE Leaf)
""")
    leaf_cmake = """cmake_minimum_required(VERSION 4.5)
project(Leaf LANGUAGES C)
set(ANSWER 21)
configure_file(config.h.in leaf_config.h @ONLY)
add_library(Leaf STATIC leaf.c)
target_include_directories(Leaf PUBLIC "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
"""
    (dependency / "CMakeLists.txt").write_text(leaf_cmake)
    (dependency / "config.h.in").write_text("#define LEAF_VALUE @ANSWER@\n")
    (dependency / "leaf.c").write_text('#include "leaf_config.h"\nint leaf(void) { return LEAF_VALUE; }\n')
    (parent / "include" / "wrapper.h").write_text("int wrapper(void);\n")
    (parent / "wrapper.c").write_text("int leaf(void);\nint wrapper(void) { return leaf(); }\n")
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build" / "cmake2spm"))
    rejected = work / "rejected"
    command = [converter, str(parent), "Wrapper", "--headers", "include",
               "--fetchcontent-source", "leaf=vendor/leaf", "--stage-dir", str(rejected)]

    def reject(expected, *options):
        original = snapshot(parent)
        p = subprocess.run([*command, *options], capture_output=True, text=True)
        if not p.returncode or expected not in p.stderr or rejected.exists() or snapshot(parent) != original:
            raise RuntimeError(f"Expected clean rejection of {options}: {p.stderr}")

    reject("Expected a generated header basename", "--fetch-generated-header", "../leaf_config.h")
    reject("Missing or symlinked FetchContent generated header", "--fetch-generated-header", "missing.h")
    reject("Duplicate or source-shadowed FetchContent generated header",
           "--fetch-generated-header", "leaf_config.h", "--fetch-generated-header", "leaf_config.h")
    (dependency / "CMakeLists.txt").write_text(leaf_cmake +
        'file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/extra.h" "/* not requested */")\n')
    reject("Unlisted FetchContent generated header", "--fetch-generated-header", "leaf_config.h")
    (dependency / "CMakeLists.txt").write_text(leaf_cmake +
        'file(RENAME "${CMAKE_CURRENT_BINARY_DIR}/leaf_config.h" "${CMAKE_CURRENT_BINARY_DIR}/real.h")\n'
        'file(CREATE_LINK "${CMAKE_CURRENT_BINARY_DIR}/real.h" "${CMAKE_CURRENT_BINARY_DIR}/leaf_config.h" SYMBOLIC)\n')
    reject("Missing or symlinked FetchContent generated header", "--fetch-generated-header", "leaf_config.h")
    print("PASS: rejected unowned or incomplete FetchContent generated header inputs", flush=True)


def verify_owned_header(work):
    parent = work / "parent"
    (parent / "include").mkdir(parents=True)
    (parent / "CMakeLists.txt").write_text("""cmake_minimum_required(VERSION 4.5)
project(DeflateWrapper LANGUAGES C)
include(FetchContent)
set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "")
FetchContent_Declare(z_vendor
  URL https://codeload.github.com/madler/zlib/tar.gz/refs/tags/v1.3.1
  URL_HASH SHA256=17e88863f3600672ab49182f217281b6fc4d3c762bde361935e436a95214d05c)
FetchContent_MakeAvailable(z_vendor)
add_library(DeflateWrapper STATIC wrapper.c)
target_include_directories(DeflateWrapper PUBLIC include)
target_link_libraries(DeflateWrapper PRIVATE zlibstatic)
""")
    (parent / "wrapper.c").write_text("""#include <string.h>
#include <zlib.h>
int deflate_roundtrip(void) {
  const unsigned char input[] = {42, 9, 17};
  unsigned char coded[64], decoded[sizeof(input)];
  uLongf coded_size = sizeof(coded), decoded_size = sizeof(decoded);
  if (compress(coded, &coded_size, input, sizeof(input)) != Z_OK) return -1;
  if (uncompress(decoded, &decoded_size, coded, coded_size) != Z_OK) return -2;
  return decoded_size == sizeof(input) && memcmp(input, decoded, sizeof(input)) == 0 ? decoded[0] : -3;
}
""")
    (parent / "include" / "DeflateWrapper.h").write_text("int deflate_roundtrip(void);\n")
    original = snapshot(parent)
    staged = work / "staged"
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build" / "cmake2spm"))
    subprocess.run([converter, str(parent), "DeflateWrapper", "--headers", "include",
                    "--auto-fetchcontent", "--fetch-generated-header", "zconf.h",
                    "--stage-dir", str(staged), "-DCMAKE_POLICY_VERSION_MINIMUM=3.5"], check=True)
    dependency = staged / "SwiftPMFetchContent" / "z_vendor"
    generated = dependency / "SwiftPMGeneratedHeaders" / "zconf.h"
    if snapshot(parent) != original or not generated.is_file() or (dependency / "zconf.h").exists():
        raise RuntimeError("Expected only the configure-generated header in the staged dependency")
    manifest = (staged / "Package.swift").read_text()
    include = '.headerSearchPath("SwiftPMFetchContent/z_vendor/SwiftPMGeneratedHeaders")'
    if manifest.count(include) != 2 or 'dependencies: ["zlibstatic"]' not in manifest:
        raise RuntimeError("The owner and its direct linker must share the scoped generated include")
    (staged / "CMakeLists.txt").unlink()
    (dependency / "CMakeLists.txt").unlink()
    consumer = work / "consumer"
    app = consumer / "Sources" / "Smoke"
    app.mkdir(parents=True)
    (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "DeflateWrapper", package: "staged")])])
""")
    (app / "main.swift").write_text("import DeflateWrapper\nprecondition(deflate_roundtrip() == 42)\n")
    env = block_cmake(work)
    for configuration in ("debug", "release"):
        subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", configuration, "Smoke"],
                       env=env, check=True)
    print("PASS: pinned zlib FetchContent configured header (debug and release)", flush=True)


def verify_nested(work, shared=False):
    parent = work / "parent"
    (parent / "include").mkdir(parents=True)
    # Pin the Mid archive to the fixture commit, not the moving PR or master.
    (parent / "CMakeLists.txt").write_text("""cmake_minimum_required(VERSION 4.2)
project(ChainWrapper LANGUAGES C)
include(FetchContent)
FetchContent_Declare(mid
  URL https://raw.githubusercontent.com/NakaokaRei/cmake2spm/78a34812b9871d1975038b848811c007245dde96/tests/fixtures/nested-fetchcontent/mid.tar.gz
  URL_HASH SHA256=2cbc8363d7270b001209705cbfd4c9091063689c0a924911466c559bef292eea)
FetchContent_MakeAvailable(mid)
add_library(ChainWrapper STATIC wrapper.c)
target_include_directories(ChainWrapper PUBLIC include)
target_link_libraries(ChainWrapper PRIVATE Mid)
""")
    (parent / "wrapper.c").write_text(
        "extern const char *mid_version(void);\n"
        "const char *chain_version(void) { return mid_version(); }\n")
    (parent / "include" / "wrapper.h").write_text("const char *chain_version(void);\n")
    if shared:
        recipe = parent / "CMakeLists.txt"
        recipe.write_text(recipe.read_text().replace("FetchContent_MakeAvailable(mid)", """FetchContent_Declare(twin
  URL https://raw.githubusercontent.com/NakaokaRei/cmake2spm/8d77d578f016c544caa9cf20d6169b311dc30654/tests/fixtures/nested-fetchcontent/twin.tar.gz
  URL_HASH SHA256=c0842118f8b0124af4f33bc87fa5d10425f6d21e248a78439b7e89a0d7260d38)
FetchContent_Declare(brotli_vendor
  URL https://codeload.github.com/google/brotli/tar.gz/refs/tags/v1.1.0
  URL_HASH SHA256=e720a6ca29428b803f4ad165371771f5398faba397edf6778837a18599ea13ff)
FetchContent_MakeAvailable(mid twin brotli_vendor)""").replace(
            "target_link_libraries(ChainWrapper PRIVATE Mid)",
            "target_link_libraries(ChainWrapper PRIVATE Mid Twin brotlicommon)"))
        wrapper = parent / "wrapper.c"
        wrapper.write_text(wrapper.read_text() +
                           "extern const char *twin_version(void);\n"
                           "const char *chain_twin_version(void) { return twin_version(); }\n")
        header = parent / "include" / "wrapper.h"
        header.write_text(header.read_text() + "const char *chain_twin_version(void);\n")
    original = snapshot(parent)
    staged = work / "staged"
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build" / "cmake2spm"))
    command = [converter, str(parent), "ChainWrapper", "--headers", "include", "--auto-fetchcontent",
               "-DBUILD_SHARED_LIBS=OFF", "-DENABLE_CJSON_TEST=OFF", "-DENABLE_CUSTOM_COMPILER_FLAGS=OFF",
               "-DCMAKE_BUILD_TYPE=SwiftPM", "-DCMAKE_POLICY_VERSION_MINIMUM=3.5",
               "--omit-flag=-fvisibility=hidden"]
    if shared:
        command += ["-DBROTLI_DISABLE_TESTS=ON", "--omit-flag=-fPIC"]
    archives = {"mid", "leaf"}
    if shared:
        archives.update({"twin", "brotli_vendor"})
    run_pinned_stage([*command, "--stage-dir", str(staged)], parent, staged, original)
    sources = staged / "SwiftPMFetchContent"
    if (snapshot(parent) != original or
            {path.name for path in sources.iterdir()} != archives or
            not (sources / "leaf" / "cJSON.c").is_file()):
        raise RuntimeError("Expected both nested dependencies, without modifying the original checkout")
    (staged / "CMakeLists.txt").unlink()
    for directory in archives:
        (sources / directory / "CMakeLists.txt").unlink()

    env = block_cmake(work)
    manifest = json.loads(subprocess.check_output(
        ["swift", "package", "--package-path", str(staged), "dump-package"], env=env, text=True))
    graph = {target["name"]: [dep["byName"][0] for dep in target["dependencies"]]
             for target in manifest["targets"]}
    expected_graph = {"ChainWrapper": ["Mid"], "Mid": ["cjson"], "cjson": []}
    if shared:
        expected_graph["ChainWrapper"] += ["Twin", "brotlicommon"]
        expected_graph.update({"Twin": ["cjson"], "brotlicommon": []})
    if (graph != expected_graph or len(manifest["targets"]) != len(expected_graph) or
            [(product["name"], product["targets"]) for product in manifest["products"]] !=
            [("ChainWrapper", ["ChainWrapper"])] or manifest["dependencies"]):
        raise RuntimeError("Expected three source targets without flattening or a separate package")

    consumer = work / "consumer"
    app = consumer / "Sources" / "Smoke"
    app.mkdir(parents=True)
    (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "ChainWrapper", package: "staged")])])
""")
    (app / "main.swift").write_text("""import ChainWrapper
precondition(String(cString: chain_version()) == "1.7.19")
""")
    if shared:
        main = app / "main.swift"
        main.write_text(main.read_text() +
                        'precondition(String(cString: chain_twin_version()) == "1.7.19")\n')
    for configuration in ("debug", "release"):
        subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", configuration, "Smoke"],
                       env=env, check=True)
    print("PASS: pinned " + ("shared four-archive" if shared else "nested") +
          " FetchContent with cJSON (debug and release)", flush=True)

    recipe = parent / "CMakeLists.txt"
    text = recipe.read_text()
    original_link = ("target_link_libraries(ChainWrapper PRIVATE Mid Twin brotlicommon)"
                     if shared else "target_link_libraries(ChainWrapper PRIVATE Mid)")
    unused = "target_link_libraries(ChainWrapper PRIVATE Mid Twin)" if shared else ""
    cases = [("unused", unused, "reach at least one static target per acquired")]
    if not shared:
        cases.append(("order-only", "add_dependencies(ChainWrapper Mid)", "Unsupported non-link build dependency"))
        cases.append(("duplicate-link", "target_link_libraries(ChainWrapper PRIVATE Mid Mid)", "Duplicate direct FetchContent link"))
    for name, declaration, diagnostic in cases:
        recipe.write_text(text.replace(original_link, declaration))
        rejected = work / name
        result = subprocess.run([*command, "--stage-dir", str(rejected)], capture_output=True,
                                text=True, timeout=150)
        if result.returncode == 0 or diagnostic not in result.stderr or rejected.exists():
            raise RuntimeError(f"Expected rejection ({name}):\n{result.stdout}\n{result.stderr}")


def verify_nested_public_header(work):
    parent = work / "parent"
    (parent / "include").mkdir(parents=True)
    (parent / "CMakeLists.txt").write_text("""cmake_minimum_required(VERSION 4.2)
project(XmlPackage LANGUAGES C CXX)
include(FetchContent)
FetchContent_Declare(adapter
  URL https://raw.githubusercontent.com/NakaokaRei/cmake2spm/e8990a05d3405e222c5888be1a24335bb51743d4/tests/fixtures/nested-fetchcontent/xml-adapter.tar.gz
  URL_HASH SHA256=7deffca351dcce56d95818b10c43853cc4a35bdf9a67f8e2795a2cc3fea4a02a)
FetchContent_MakeAvailable(adapter)
add_library(XmlPackage STATIC wrapper.c)
target_include_directories(XmlPackage PUBLIC include)
target_link_libraries(XmlPackage PRIVATE XmlAdapter)
""")
    (parent / "include" / "wrapper.h").write_text("int wrapped_xml_value(const char *text);\n")
    (parent / "wrapper.c").write_text("""#include "wrapper.h"
extern int xml_adapter_value(const char *text);
int wrapped_xml_value(const char *text) { return xml_adapter_value(text); }
""")
    staged = work / "staged"
    before = snapshot(parent)
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build" / "cmake2spm"))
    command = [converter, str(parent), "XmlPackage", "--headers", "include", "--auto-fetchcontent",
               "--stage-dir", str(staged), "-DBUILD_SHARED_LIBS=OFF", "-DPUGIXML_BUILD_TESTS=OFF",
               "-DPUGIXML_INSTALL=OFF", "-DCMAKE_CXX_STANDARD=17", "-DCMAKE_CXX_EXTENSIONS=OFF",
               "--omit-flag=-fPIC", "--link-library", "m@linux"]
    subprocess.run(command, check=True, timeout=150)
    manifest = (staged / "Package.swift").read_text()
    if (snapshot(parent) != before or 'dependencies: ["XmlAdapter"]' not in manifest or
            'dependencies: ["pugixml_static"]' not in manifest or
            manifest.count('.headerSearchPath("SwiftPMFetchContent/xml_vendor/src")') != 2):
        raise RuntimeError("Expected the observed public include for pugixml and its directly linked adapter")
    for recipe in (staged / "CMakeLists.txt", *[
            staged / "SwiftPMFetchContent" / archive / "CMakeLists.txt"
            for archive in ("adapter", "xml_vendor")]):
        recipe.unlink()
    consumer = work / "consumer"
    app = consumer / "Sources" / "Smoke"
    app.mkdir(parents=True)
    (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "XmlPackage", package: "staged")])])
""")
    (app / "main.swift").write_text("""import XmlPackage
precondition(wrapped_xml_value("<root><value>42</value></root>") == 42)
precondition(wrapped_xml_value("not XML") == -1)
""")
    env = block_cmake(work)
    for configuration in ("debug", "release"):
        subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", configuration, "Smoke"],
                       env=env, check=True)
    print("PASS: nested pinned pugixml public header (debug and release)", flush=True)

    recipe = parent / "CMakeLists.txt"
    recipe.write_text(recipe.read_text() + """
FetchContent_GetProperties(xml_vendor SOURCE_DIR xml_source)
target_include_directories(XmlAdapter BEFORE PRIVATE "${xml_source}/src")
""")
    rejected = work / "manual-cross-archive"
    result = subprocess.run([str(rejected) if arg == str(staged) else arg for arg in command],
                            capture_output=True, text=True, timeout=150)
    if (result.returncode == 0 or rejected.exists() or
            "Cross-FetchContent include requires a public source directory from a proven direct link" not in result.stderr):
        raise RuntimeError(f"Expected manual cross-archive override to fail:\n{result.stdout}\n{result.stderr}")


def verify_pinned_git(work):
    parent = work / "parent"
    (parent / "include").mkdir(parents=True)
    recipe = parent / "CMakeLists.txt"
    commit = "c859b25da02955fef659d658b8f324b5cde87be3"
    original = f"""cmake_minimum_required(VERSION 4.2)
project(GitWrapper LANGUAGES C)
include(FetchContent)
FetchContent_Declare(pinned
  GIT_REPOSITORY https://github.com/DaveGamble/cJSON.git
  GIT_TAG {commit}
  GIT_SUBMODULES "" GIT_SUBMODULES_RECURSE FALSE)
FetchContent_MakeAvailable(pinned)
add_library(GitWrapper STATIC wrapper.c)
target_include_directories(GitWrapper PUBLIC include)
target_link_libraries(GitWrapper PRIVATE cjson)
"""
    (parent / "include" / "wrapper_api.h").write_text("const char *pinned_version(void);\n")
    (parent / "wrapper.c").write_text(
        "const char *cJSON_Version(void);\nconst char *pinned_version(void) { return cJSON_Version(); }\n")
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build" / "cmake2spm"))
    staged = work / "staged"
    command = [converter, str(parent), "GitWrapper", "--headers", "include",
               "--auto-fetchcontent", "--stage-dir", str(staged),
               "-DBUILD_SHARED_LIBS=OFF", "-DENABLE_CJSON_TEST=OFF",
               "-DENABLE_CUSTOM_COMPILER_FLAGS=OFF", "-DCMAKE_POLICY_VERSION_MINIMUM=3.5",
               "-DCMAKE_BUILD_TYPE=SwiftPM", "--omit-flag=-fvisibility=hidden"]
    for modified, expected in [
        (original.replace(commit, "v1.7.19"), "Git requires one HTTPS Git URL and a full commit SHA"),
        (original.replace('GIT_SUBMODULES ""', "GIT_SUBMODULES deps"), "Git requires explicit GIT_SUBMODULES"),
        (original.replace('GIT_SUBMODULES ""', ""), "Git requires explicit GIT_SUBMODULES"),
        (original.replace("GIT_TAG ", "GIT_SHALLOW TRUE GIT_TAG "), "does not support custom download options"),
    ]:
        recipe.write_text(modified)
        result = subprocess.run(command, capture_output=True, text=True, timeout=120)
        if result.returncode == 0 or expected not in result.stderr or staged.exists():
            raise RuntimeError(f"Expected rejected Git declaration:\n{result.stdout}\n{result.stderr}")
    recipe.write_text(original)
    before = snapshot(parent)
    subprocess.run(command, check=True, timeout=150)
    dependency = staged / "SwiftPMFetchContent" / "pinned"
    if snapshot(parent) != before or (dependency / ".git").exists() or not (dependency / "cJSON.c").is_file():
        raise RuntimeError("Expected a clean source snapshot without Git metadata")
    (staged / "CMakeLists.txt").unlink()
    (dependency / "CMakeLists.txt").unlink()
    consumer = work / "consumer"
    app = consumer / "Sources" / "Smoke"
    app.mkdir(parents=True)
    (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "GitWrapper", package: "staged")])])
""")
    (app / "main.swift").write_text('import GitWrapper\nprecondition(String(cString: pinned_version()) == "1.7.19")\n')
    env = block_cmake(work)
    for configuration in ("debug", "release"):
        subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", configuration, "Smoke"],
                       env=env, check=True)
    print("PASS: commit-pinned HTTPS Git FetchContent (debug and release)", flush=True)


def verify_project_modules(root):
    src = root / "src"
    leaf = src / "vendor" / "leaf"
    leaf.mkdir(parents=True)
    (src / "include").mkdir()
    (src / "include" / "sdk_api.h").write_text("int sdk_answer(void);\n")
    (src / "sdk.c").write_text("int wrap_answer(void);\nint sdk_answer(void) { return wrap_answer(); }\n")
    (src / "wrapper.c").write_text('#include "leaf.h"\nint wrap_answer(void) { return leaf_answer() + 1; }\n')
    (src / "extra.c").write_text("int extra(void) { return 1; }\n")
    (leaf / "leaf.c").write_text("int leaf_answer(void) { return 41; }\n")
    (leaf / "leaf.h").write_text("int leaf_answer(void);\n")
    (src / "CMakeLists.txt").write_text("""cmake_minimum_required(VERSION 4.2)
project(Multi LANGUAGES C)
include(FetchContent)
add_library(extra STATIC extra.c)
FetchContent_Declare(leaf URL https://invalid.example/never-used.tar.gz)
FetchContent_MakeAvailable(leaf)
add_library(adapter-core STATIC wrapper.c)
target_link_libraries(adapter-core PRIVATE leaf)
add_library(Multi STATIC sdk.c)
target_link_libraries(Multi PRIVATE adapter-core)
target_include_directories(Multi PUBLIC include)
""")
    recipe = leaf / "CMakeLists.txt"
    recipe.write_text('add_library(leaf STATIC leaf.c)\ntarget_include_directories(leaf PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")\n')
    staged = root / "staged"
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build" / "cmake2spm"))
    argv = [converter, str(src), "Multi", "--headers", "include",
            "--fetchcontent-source", "leaf=vendor/leaf", "--stage-dir", str(staged),
            "-DCMAKE_BUILD_TYPE=SwiftPM"]
    subprocess.run(argv, check=True, timeout=80)
    st = (staged / "Package.swift").read_text()
    assert 'dependencies: ["adapter_core"]' in st and 'dependencies: ["leaf"]' in st
    assert 'name: "extra"' not in st
    (staged / "CMakeLists.txt").unlink()
    (staged / "vendor" / "leaf" / "CMakeLists.txt").unlink()
    consumer = root / "consumer"
    app = consumer / "Sources" / "Smoke"
    app.mkdir(parents=True)
    (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "Multi", package: "staged")])])
""")
    (app / "main.swift").write_text("import Multi\nprecondition(sdk_answer() == 42)\n")
    env = block_cmake(root)
    for config in ("debug", "release"):
        subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", config, "Smoke"],
                       check=True, env=env, timeout=120)
    recipe.write_text(recipe.read_text() + "target_link_libraries(leaf PRIVATE extra)\n")
    denied = root / "denied"
    denied_argv = [str(denied) if arg == str(staged) else arg for arg in argv]
    r = subprocess.run(denied_argv, capture_output=True, text=True, timeout=80)
    assert r.returncode and not denied.exists(), r.stderr
    assert "A FetchContent library may not link back into project-owned code." in r.stderr, r.stderr
    print("PASS: project source graph runs Debug/Release; fetched-to-project reverse link rejected")


def verify_local_snapshots(root):
    src = root / "src"
    (src / "include").mkdir(parents=True)
    (src / "include" / "offline.h").write_text("int offline_answer(void);\n")
    (src / "label.txt").write_text("original\n")
    (src / "offline.c").write_text(
        "int first_value(void); int second_value(void);\n"
        "int offline_answer(void) { return first_value() + second_value(); }\n")
    (src / "CMakeLists.txt").write_text("""cmake_minimum_required(VERSION 4.2)
project(Offline LANGUAGES C)
include(FetchContent)
FetchContent_Declare(First GIT_REPOSITORY https://invalid.example/first.git GIT_TAG v1)
FetchContent_Declare(Second GIT_REPOSITORY https://invalid.example/second.git GIT_TAG v2)
FetchContent_MakeAvailable(First Second)
add_library(Offline STATIC offline.c)
target_include_directories(Offline PUBLIC include)
target_link_libraries(Offline PRIVATE first second)
file(WRITE "${CMAKE_CURRENT_SOURCE_DIR}/label.txt" "changed")
""")
    for name, number in (("first", 20), ("second", 22)):
        leaf = src / "vendor" / name
        leaf.mkdir(parents=True)
        (leaf / "CMakeLists.txt").write_text(f"add_library({name} STATIC {name}.c)\n")
        (leaf / f"{name}.c").write_text(f"int {name}_value(void) {{ return {number}; }}\n")
    converter = os.environ.get("CMAKE2SPM_BIN", str(Path(__file__).resolve().parents[1] / "build" / "cmake2spm"))
    command = [converter, str(src), "Offline", "--headers", "include",
               "--fetchcontent-source", "FIRST=vendor/first", "-DCMAKE_BUILD_TYPE=SwiftPM"]
    rejected = root / "rejected"
    for extras, error in (
        (["--fetchcontent-source", "first=vendor/second"], "Duplicate case-insensitive FetchContent name"),
        (["--fetchcontent-source", "second=vendor/first"], "cannot use the same source directory"),
        (["--fetchcontent-source", "second=vendor/second", "--auto-fetchcontent"], "mutually exclusive"),
    ):
        result = subprocess.run([*command, *extras, "--stage-dir", str(rejected)],
                                text=True, capture_output=True, timeout=80)
        assert result.returncode and error in result.stderr and not rejected.exists(), result.stderr
    (src / "vendor" / "first" / "fixture.txt").write_text("dependency-owned\n")
    for extras, expected in (
        (["--resource", "vendor/first/fixture.txt"], "overlaps a FetchContent source tree"),
        (["--resource", "offline.c", "--resource-extension", ".c"], "overlaps a compiled source"),
        (["--configured-resource", "out.txt"], "must be existing project files"),
        (["--resource", "label.txt", "--package-map", "unused.json"], "cannot be combined with --package-map"),
    ):
        result = subprocess.run([*command, "--fetchcontent-source", "Second=vendor/second",
                                 *extras, "--stage-dir", str(rejected)], text=True, capture_output=True, timeout=80)
        assert result.returncode and expected in result.stderr and not rejected.exists(), result.stderr
    staged = root / "staged"
    subprocess.run([*command, "--fetchcontent-source=Second=vendor/second",
                    "--resource", "label.txt", "--stage-dir", str(staged)],
                   check=True, timeout=80)
    assert (src / "label.txt").read_text() == "original\n"
    assert (staged / "SwiftPMResources/Data/label.txt").read_text() == "original\n"
    manifest = (staged / "Package.swift").read_text()
    for needle in ('dependencies: ["first", "second"]', 'sources: ["vendor/first/first.c"]',
                   'sources: ["vendor/second/second.c"]'):
        assert needle in manifest, manifest
    for path in staged.rglob("CMakeLists.txt"):
        path.unlink()
    consumer = root / "consumer"
    app = consumer / "Sources" / "Smoke"
    app.mkdir(parents=True)
    (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Smoke", dependencies: [.package(path: "../staged")],
    targets: [.executableTarget(name: "Smoke",
        dependencies: [.product(name: "Offline", package: "staged"),
                       .product(name: "OfflineResources", package: "staged")])])
""")
    (app / "main.swift").write_text(r'''import Foundation
import Offline
import OfflineResources
precondition(offline_answer() == 42)
let url = Resources.directory!.appendingPathComponent("label.txt")
let text = try String(contentsOf: url, encoding: .utf8)
precondition(text == "original\n")
''')
    env = block_cmake(root)
    for config in ("debug", "release"):
        subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", config, "Smoke"],
                       check=True, env=env, timeout=120)
    print("PASS: multiple offline FetchContent snapshots build and run in Debug and Release")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="cmake2spm-fetch-") as scratch:
        verify_pinned_stage_retry(Path(scratch) / "retry")
        verify(Path(scratch) / "c")
        verify_cxx(Path(scratch) / "cxx")
        verify_cxx(Path(scratch) / "dual", dual=True)
        verify_owned_header_rejections(Path(scratch) / "owned-header-rejections")
        verify_owned_header(Path(scratch) / "owned-header")
        verify_nested(Path(scratch) / "nested")
        verify_nested(Path(scratch) / "shared", shared=True)
        verify_nested_public_header(Path(scratch) / "nested-public-header")
        verify_pinned_git(Path(scratch) / "git")
        verify_project_modules(Path(scratch) / "project-modules")
        verify_local_snapshots(Path(scratch) / "local-snapshots")
