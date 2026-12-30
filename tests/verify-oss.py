"""Download pinned source archives; build and exercise each from a separate Swift package."""
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
from pathlib import Path
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parents[1]
JSON_C_HEADERS = ("json.h", "json_config.h", "arraylist.h", "debug.h", "json_c_version.h",
                  "json_inttypes.h", "json_object.h", "json_object_iterator.h", "json_tokener.h",
                  "json_types.h", "json_util.h", "json_visit.h", "linkhash.h", "printbuf.h",
                  "json_pointer.h", "json_patch.h")
CBOR_PUBLIC = ("arrays.h", "bytestrings.h", "callbacks.h", "common.h", "data.h", "encoding.h",
               "floats_ctrls.h", "ints.h", "maps.h", "serialization.h", "streaming.h", "strings.h", "tags.h")
MINIZ_DIGEST = "98468f8924934b723276680f85238b6c78bf1f8b49b4459cc9b7214a20e2e9fb"
MINIZ_OPTIONS = [
    "-DBUILD_TESTS=OFF", "-DBUILD_EXAMPLES=OFF", "-DBUILD_SHARED_LIBS=OFF", "-DCMAKE_BUILD_TYPE=SwiftPM",
    "--omit-standard-flags",
]
MINIZ_BODY = """let input = Array("SwiftPM miniz".utf8)
var compressed = [UInt8](repeating: 0, count: Int(mz_compressBound(UInt(input.count))))
var compressedSize = UInt(compressed.count)
precondition(Int(mz_compress(&compressed, &compressedSize, input, UInt(input.count))) == Int(MZ_OK))
var output = [UInt8](repeating: 0, count: input.count)
var outputSize = UInt(output.count)
precondition(Int(mz_uncompress(&output, &outputSize, compressed, compressedSize)) == Int(MZ_OK))
precondition(outputSize == input.count && output == input)"""
STAGED_CASES = {
    "md4c", "fmt-implicit", "libpng", "libpng-build-header",
    "zlib", "jansson", "cmark", "libyaml", "miniz", "miniz-amalgamated", "json-c",
    "zlib-ng", "libcbor", "xxhash", "xxhsum", "cpu-features", "double-conversion", "md2html", "ogg", "zziplib", "zziplib-package",
}
CASES = {
    "libpng": (
        "pnggroup/libpng", "v1.6.44", "0ef5b633d0c65f780c4fced27ff832998e71478c13b45dfb6e94f23a82f64f7c",
        "PNG", [".", "--module-name", "PNG", "--export-header=png.h=png.h", "--export-header=pngconf.h=pngconf.h",
                "--export-header=pnglibconf.h=pnglibconf.h", "--generated-header=pnglibconf.h",
                "--prebuilt-header=png_genfiles=pnglibconf.h", "--system-zlib", "--omit-standard-flags",
                "-DPNG_SHARED=OFF", "-DPNG_STATIC=ON", "-DPNG_FRAMEWORK=OFF", "-DPNG_TESTS=OFF",
                "-DPNG_TOOLS=OFF", "-DPNG_HARDWARE_OPTIMIZATIONS=OFF", "-DCMAKE_BUILD_TYPE=SwiftPM",
                "-DCMAKE_POLICY_VERSION_MINIMUM=3.5", "-DAWK=OFF", "-DSKIP_INSTALL_ALL=ON"],
        "",  # Uses the independent C and Swift consumers from example 32.
    ),
    "zziplib": (
        "gdraheim/zziplib", "v0.13.80", "21f40d111c0f7a398cfee3b0a30b20c5d92124b08ea4290055fbfe7bdd53a22c",
        "ZZIP", [".", "--module-name", "ZZIP", "--system-zlib", "--generated-header", "zzip/_config.h",
         *(f"--export-header=zzip/{header}=zzip/{header}"
           for header in ("zzip.h", "types.h", "conf.h", "_config.h")),
         *("-D" + name + "=OFF" for name in ("BUILD_SHARED_LIBS", "ZZIPSDL", "ZZIPDOCS", "ZZIPTEST",
             "ZZIPBINS", "ZZIPWRAP", "ZZIPMMAPPED", "ZZIPFSEEKO", "ZZIP_COMPAT", "ZZIP_PKGCONFIG", "ZZIP_LIBTOOL")),
         "-DCMAKE_BUILD_TYPE=SwiftPM",
         # Use SwiftPM's diagnostic policy; omit only the upstream warning flags.
         *("--omit-flag=" + flag for flag in ("-Wpointer-arith", "-Wsign-compare", "-Wmissing-declarations",
             "-Werror-implicit-function-declaration", "-Wstrict-aliasing"))],
        """func checkDeflatedMember() {
    guard let file = zzip_open(CommandLine.arguments[1], 0) else { fatalError("Opening ZIP member failed") }
    defer { _ = zzip_close(file) }
    var output = [UInt8](repeating: 0, count: 64)
    let read = output.withUnsafeMutableBufferPointer { zzip_read(file, $0.baseAddress, $0.count) }
    let expected = Array("SwiftPM external zlib".utf8)
    precondition(read == expected.count && Array(output.prefix(expected.count)) == expected)
}
checkDeflatedMember()""",
    ),
    "double-conversion": (
        "google/double-conversion", "v3.4.0", "42fd4d980ea86426e457b24bdfa835a6f5ad9517ddb01cdb42b99ab9c8dd5dc9",
        "DoubleConversion", [".", "--module-name", "DoubleConversion", "--link-library", "m@linux",
         *(f"--export-header=double-conversion/{header}=double-conversion/{header}"
           for header in ("double-conversion.h", "double-to-string.h", "string-to-double.h", "utils.h")),
         "-DBUILD_SHARED_LIBS=OFF", "-DBUILD_TESTING=OFF", "-DCMAKE_CXX_STANDARD=17",
         "-DCMAKE_CXX_EXTENSIONS=OFF", "-DCMAKE_BUILD_TYPE=SwiftPM"],
        """#include <double-conversion/double-conversion.h>

int main() {
    const double_conversion::StringToDoubleConverter converter(
        double_conversion::StringToDoubleConverter::NO_FLAGS, 0.0, -1.0, nullptr, nullptr);
    constexpr char input[] = "-42125e-3";
    int processed = 0;
    constexpr int length = sizeof(input) - 1;
    const double value = converter.StringToDouble(input, length, &processed);
    return (processed == length && value == -42.125) ? 0 : 1;
}""",
    ),
    "cpu-features": (
        "google/cpu_features", "v0.10.1", "52639b380fced11d738f8b151dbfee63fb94957731d07f1966c812e5b90cbad4",
        "cpu_features", [".", "--export-header", "include/cpu_features_macros.h",
         "--export-header", "include/cpu_features_cache_info.h",
         "-DBUILD_SHARED_LIBS=OFF", "-DBUILD_TESTING=OFF", "-DBUILD_EXECUTABLE=OFF",
         "-DCMAKE_BUILD_TYPE=SwiftPM", "--omit-flag=-fPIC"],
        """#if arch(x86_64)
precondition(GetX86Info().family > 0)
#elseif arch(arm64)
precondition(GetAarch64Info().implementer != 0)
#else
#error("No CPU Features smoke test for this architecture")
#endif""",
    ),
    "ogg": (
        "xiph/ogg", "v1.3.6", "95b643da661155d79db9de2fca55daed3a8d491039829def246aacb3d9201c81",
        "ogg", [".", "--headers", "include", "--generated-header", "include/ogg/config_types.h",
         "-DBUILD_SHARED_LIBS=OFF", "-DBUILD_TESTING=OFF", "-DCMAKE_BUILD_TYPE=SwiftPM"],
        """func checkBitPacking() {
    var writer = oggpack_buffer()
    oggpack_writeinit(&writer)
    defer { oggpack_writeclear(&writer) }
    oggpack_write(&writer, 5, 3)
    oggpack_write(&writer, 291, 9)
    oggpack_write(&writer, 65535, 16)
    let count = oggpack_bytes(&writer)
    precondition(count == 4)
    var reader = oggpack_buffer()
    oggpack_readinit(&reader, oggpack_get_buffer(&writer), Int32(count))
    precondition(oggpack_read(&reader, 3) == 5)
    precondition(oggpack_read(&reader, 9) == 291)
    precondition(oggpack_read(&reader, 16) == 65535)
    precondition(oggpack_read(&reader, 5) == -1)
}
checkBitPacking()""",
    ),
    "jsoncpp": (
        "open-source-parsers/jsoncpp", "1.9.6", "f93b6dd7ce796b13d02c108bc9f79812245a82e577581c4c9aabe57075c90ea2",
        "JsonCpp", [".", "--module-name", "JsonCpp", "--headers", "include",
         "-DBUILD_SHARED_LIBS=OFF", "-DBUILD_STATIC_LIBS=ON", "-DBUILD_OBJECT_LIBS=OFF",
         "-DJSONCPP_WITH_TESTS=OFF", "-DJSONCPP_WITH_EXAMPLE=OFF", "-DJSONCPP_WITH_CMAKE_PACKAGE=OFF",
         "-DJSONCPP_WITH_PKGCONFIG_SUPPORT=OFF", "-DJSONCPP_WITH_STRICT_ISO=OFF", "-DCMAKE_BUILD_TYPE=SwiftPM",
         # Diagnose with SwiftPM defaults; only upstream warning flags are omitted.
         "--omit-flag=-Wall", "--omit-flag=-Wconversion", "--omit-flag=-Wshadow",
         "--omit-flag=-Wextra", "--omit-flag=-Werror=strict-aliasing"],
        """#include <json/json.h>
#include <sstream>

int main() {
    Json::CharReaderBuilder reader;
    Json::Value original;
    std::string errors;
    std::istringstream input(R"({"answer":[42]})");
    if (!Json::parseFromStream(reader, input, &original, &errors) ||
        original["answer"][Json::ArrayIndex(0)].asInt() != 42) return 1;

    Json::StreamWriterBuilder writer;
    std::istringstream serialized(Json::writeString(writer, original));
    Json::Value roundTrip;
    return Json::parseFromStream(reader, serialized, &roundTrip, &errors) && roundTrip == original ? 0 : 2;
}""",
    ),
    "cjson": (
        "DaveGamble/cJSON", "v1.7.19", "7fa616e3046edfa7a28a32d5f9eacfd23f92900fe1f8ccd988c1662f30454562",
        "cjson", [".", "--header", "cJSON.h", "-DCMAKE_POLICY_VERSION_MINIMUM=3.5",
         "-DBUILD_SHARED_LIBS=OFF", "-DENABLE_CJSON_TEST=OFF", "-DENABLE_CUSTOM_COMPILER_FLAGS=OFF",
         "--omit-flag=-fvisibility=hidden"],
        'let parsed = cJSON_Parse("[123]")!\ndefer { cJSON_Delete(parsed) }\nprecondition(cJSON_GetArrayItem(parsed, 0).pointee.valueint == 123)',
    ),
    "utf8proc": (
        "JuliaStrings/utf8proc", "v2.12.0", "f564011d38b2888d583d510b08e69ffa15aa117155db1b9b49ef1dfe1fa25111",
        "utf8proc", [".", "--header", "utf8proc.h", "-DBUILD_SHARED_LIBS=OFF",
         "-DUTF8PROC_ENABLE_TESTING=OFF", "-DUTF8PROC_INSTALL=OFF", "--omit-flag=-fPIC"],
        """let input: [UInt8] = [0x65, 0xCC, 0x81, 0]
let normalized = utf8proc_NFC(input)!
defer { utf8proc_free(normalized) }
precondition(normalized[0] == 0xC3 && normalized[1] == 0xA9 && normalized[2] == 0)""",
    ),
    "xxhash": (
        "Cyan4973/xxHash", "v0.8.3", "aae608dfe8213dfd05d909a57718ef82f30722c392344583d3f39050c7f29a80",
        "xxhash", ["cmake_unofficial", "--header", "xxhash.h", "-DBUILD_SHARED_LIBS=OFF",
         "-DXXHASH_BUILD_XXHSUM=OFF", "-DCMAKE_BUILD_TYPE=SwiftPM"],
        "precondition(XXH32(nil, 0, 0) == 0x02CC5D05)",
    ),
    "xxhsum": (
        "Cyan4973/xxHash", "v0.8.3", "aae608dfe8213dfd05d909a57718ef82f30722c392344583d3f39050c7f29a80",
        "xxhsum", ["cmake_unofficial", "--executable", "-DBUILD_SHARED_LIBS=OFF",
         "-DXXHASH_BUILD_XXHSUM=ON", "-DCMAKE_BUILD_TYPE=SwiftPM"],
        None,
    ),
    "lz4": (
        "lz4/lz4", "v1.10.0", "537512904744b35e232912055ccf8ec66d768639ff3abe5788d90d792ec5f48b",
        "lz4_static", ["build/cmake", "--header", "lib/lz4.h", "--header", "lib/lz4hc.h",
         "--header", "lib/lz4frame.h", "--header", "lib/lz4file.h", "--header", "lib/lz4frame_static.h", "-DBUILD_SHARED_LIBS=OFF",
         "-DBUILD_STATIC_LIBS=ON", "-DLZ4_BUILD_CLI=OFF", "--omit-flag=-fPIC"],
        """let input: [CChar] = [1, 2, 3, 4]
var compressed = [CChar](repeating: 0, count: Int(LZ4_compressBound(4)))
let capacity = Int32(compressed.count)
let count = LZ4_compress_default(input, &compressed, 4, capacity)
precondition(count > 0)
var output = [CChar](repeating: 0, count: 4)
precondition(LZ4_decompress_safe(compressed, &output, count, 4) == 4 && output == input)""",
    ),
    "brotli": (
        "google/brotli", "v1.1.0", "e720a6ca29428b803f4ad165371771f5398faba397edf6778837a18599ea13ff",
        "brotlidec", [".", "--headers", "c/include", "-DCMAKE_POLICY_VERSION_MINIMUM=3.5",
         "-DBUILD_SHARED_LIBS=OFF", "-DBROTLI_DISABLE_TESTS=ON", "-DCMAKE_BUILD_TYPE=SwiftPM",
         "--omit-flag=-fPIC"],
        """let input: [UInt8] = [139, 7, 128, 99, 109, 97, 107, 101, 50, 115, 112, 109, 32, 66, 114, 111, 116, 108, 105, 3]
var output = [UInt8](repeating: 0, count: 64)
var length = output.count
precondition(BrotliDecoderDecompress(input.count, input, &length, &output) == BROTLI_DECODER_RESULT_SUCCESS)
precondition(String(decoding: output.prefix(length), as: UTF8.self) == "cmake2spm Brotli")""",
    ),
    "pugixml": (
        "zeux/pugixml", "v1.15", "b39647064d9e28297a34278bfb897092bf33b7c487906ddfc094c9e8868bddcb",
        "pugixml", [".", "--headers", "src", "--module-name", "pugixml", "--link-library", "m@linux",
         "-DBUILD_SHARED_LIBS=OFF", "-DPUGIXML_BUILD_TESTS=OFF", "-DCMAKE_CXX_STANDARD=17",
         "-DCMAKE_CXX_EXTENSIONS=OFF", "--omit-flag=-fPIC"],
        """var document = pugi.xml_document()
_ = document.load_string("<root><value>42</value></root>")
precondition(document.child("root").child("value").text().as_int() == 42)""",
    ),
    "zlib-ng": (
        "zlib-ng/zlib-ng", "2.3.3", "f9c65aa9c852eb8255b636fd9f07ce1c406f061ec19a2e7d508b318ca0c907d1",
        "ZlibNG", [".", "--module-name", "ZlibNG",
         "--generated-header", "zlib-ng.h", "--generated-header", "zconf-ng.h",
         "--generated-header", "zlib_name_mangling-ng.h", "--generated-header", "gzread_mangle.h",
         "--export-header", "zlib-ng.h", "--export-header", "zconf-ng.h",
         "--export-header", "zlib_name_mangling-ng.h",
         "-DBUILD_SHARED_LIBS=OFF", "-DZLIB_ENABLE_TESTS=OFF", "-DWITH_GTEST=OFF",
         "-DWITH_OPTIM=OFF", "-DWITH_RUNTIME_CPU_DETECTION=OFF", "-DWITH_CRC32_CHORBA=OFF",
         "-DCMAKE_BUILD_TYPE=SwiftPM", "--omit-flag=-Wall"],
        """let plain = Array("zlib-ng C11".utf8)
var compressed = [UInt8](repeating: 0, count: zng_compressBound(plain.count))
var compressedSize = compressed.count
precondition(zng_compress(&compressed, &compressedSize, plain, plain.count) == Z_OK)
var output = [UInt8](repeating: 0, count: plain.count)
var outputSize = output.count
precondition(zng_uncompress(&output, &outputSize, compressed, compressedSize) == Z_OK)
precondition(outputSize == plain.count && output == plain)""",
    ),
    "zlib": (
        "madler/zlib", "v1.3.1", "17e88863f3600672ab49182f217281b6fc4d3c762bde361935e436a95214d05c",
        "zlibstatic", [".", "--header", "zlib.h", "--generated-header", "zconf.h",
         "-DCMAKE_POLICY_VERSION_MINIMUM=3.5", "-DZLIB_BUILD_EXAMPLES=OFF"],
        """let input: [UInt8] = Array("cmake2spm zlib".utf8)
var compressed = [UInt8](repeating: 0, count: Int(compressBound(UInt(input.count))))
var compressedLength = UInt(compressed.count)
precondition(compress(&compressed, &compressedLength, input, UInt(input.count)) == Z_OK)
var output = [UInt8](repeating: 0, count: input.count)
var outputLength = UInt(output.count)
precondition(uncompress(&output, &outputLength, compressed, compressedLength) == Z_OK)
precondition(outputLength == input.count && output == input)""",
    ),
    "fmt": (
        "fmtlib/fmt", "11.2.0", "bc23066d87ab3168f27cef3e97d545fa63314f5c79df5ea444d41d56f962c6af",
        "fmt", [".", "--headers", "include", "-DBUILD_SHARED_LIBS=OFF", "-DFMT_TEST=OFF",
         "-DFMT_DOC=OFF", "-DCMAKE_BUILD_TYPE=SwiftPM", "-DCMAKE_CXX_STANDARD=17",
         "-DCMAKE_CXX_EXTENSIONS=OFF", "--omit-flag=-fvisibility=hidden",
         "--omit-flag=-fvisibility-inlines-hidden"],
        """#include <fmt/format.h>
int main() {
    return fmt::format("{} + {} = {}", 2, 3, 5) == "2 + 3 = 5" ? 0 : 1;
}""",
    ),
    "fmt-implicit": (
        "fmtlib/fmt", "11.2.0", "bc23066d87ab3168f27cef3e97d545fa63314f5c79df5ea444d41d56f962c6af",
        "fmt", [".", "-DBUILD_SHARED_LIBS=OFF", "-DFMT_TEST=OFF",
         "-DFMT_DOC=OFF", "-DFMT_INSTALL=OFF", "-DCMAKE_BUILD_TYPE=SwiftPM",
         "--omit-flag=-fvisibility=hidden", "--omit-flag=-fvisibility-inlines-hidden"],
        """#include <fmt/format.h>
int main() {
    return fmt::format("{} + {} = {}", 2, 3, 5) == "2 + 3 = 5" ? 0 : 1;
}""",
    ),
    "md2html": (
        "mity/md4c", "release-0.5.2", "55d0111d48fb11883aaee91465e642b8b640775a4d6993c2d0e7a8092758ef21",
        "md2html", [".", "--executable", "-DBUILD_SHARED_LIBS=OFF", "-DBUILD_MD2HTML_EXECUTABLE=ON",
         "-DCMAKE_BUILD_TYPE=SwiftPM", "--omit-flag=-Wall", "--omit-flag=-Wextra",
         "--omit-flag=-Wshadow", "--omit-flag=-Wdeclaration-after-statement"],
        None,
    ),
    "md4c": (
        "mity/md4c", "release-0.5.2", "55d0111d48fb11883aaee91465e642b8b640775a4d6993c2d0e7a8092758ef21",
        "md4c", [".", "--header", "src/md4c.h", "-DBUILD_SHARED_LIBS=ON", "-DBUILD_MD2HTML_EXECUTABLE=OFF",
         "-DCMAKE_BUILD_TYPE=SwiftPM", "--omit-flag=-fPIC", "--omit-flag=-Wall", "--omit-flag=-Wextra",
         "--omit-flag=-Wshadow", "--omit-flag=-Wdeclaration-after-statement", "--resource", "test/spec.txt"],
        """import Foundation
import md4cResources
var parser = MD_PARSER()
parser.enter_block = { kind, detail, state in
    if kind == MD_BLOCK_H, let detail, let state {
        state.assumingMemoryBound(to: UInt32.self).pointee =
            detail.assumingMemoryBound(to: MD_BLOCK_H_DETAIL.self).pointee.level
    }
    return 0
}
parser.leave_block = { _, _, _ in 0 }
parser.enter_span = { _, _, _ in 0 }
parser.leave_span = { _, _, _ in 0 }
parser.text = { _, _, _, _ in 0 }
let file = Resources.directory!.appendingPathComponent("test/spec.txt")
let spec = try String(contentsOf: file, encoding: .utf8)
let markdown = String(spec.split(separator: "\\n").first { $0 == "## What is Markdown?" }!)
var level: UInt32 = 0
let status = markdown.withCString { md_parse($0, UInt32(markdown.utf8.count), &parser, &level) }
precondition(status == 0 && level == 2)""",
    ),
    "miniz": (
        "richgel999/miniz", "3.1.2", MINIZ_DIGEST,
        "miniz", [".", "--header", "miniz.h", "--generated-header", "miniz_export.h",
         "-DAMALGAMATE_SOURCES=OFF", *MINIZ_OPTIONS], MINIZ_BODY,
    ),
    "miniz-amalgamated": (
        "richgel999/miniz", "3.1.2", MINIZ_DIGEST,
        "miniz", [".", "--export-header", "amalgamation/miniz.h",
         "--generated-header", "amalgamation/miniz.h", "--generated-source", "amalgamation/miniz.c",
         "-DAMALGAMATE_SOURCES=ON", *MINIZ_OPTIONS], MINIZ_BODY,
    ),
    "libyaml": (
        "yaml/libyaml", "0.2.5", "fa240dbf262be053f3898006d502d514936c818e422afdcf33921c63bed9bf2e",
        "yaml", [".", "--export-header", "include/yaml.h", "--generated-header", "include/config.h",
         "-DCMAKE_POLICY_VERSION_MINIMUM=3.5", "-DBUILD_SHARED_LIBS=OFF", "-DBUILD_TESTING=OFF",
         "-DCMAKE_C_STANDARD=99", "-DCMAKE_C_STANDARD_REQUIRED=ON", "-DCMAKE_C_EXTENSIONS=ON"],
        """var parser = yaml_parser_t()
precondition(yaml_parser_initialize(&parser) == 1)
defer { yaml_parser_delete(&parser) }
Array("'42'".utf8).withUnsafeBufferPointer { input in
    yaml_parser_set_input_string(&parser, input.baseAddress!, input.count)
    var document = yaml_document_t()
    precondition(yaml_parser_load(&parser, &document) == 1)
    defer { yaml_document_delete(&document) }
    let root = yaml_document_get_root_node(&document)!.pointee
    precondition(root.type == YAML_SCALAR_NODE)
    let scalar = root.data.scalar
    precondition(String(decoding: UnsafeBufferPointer(start: scalar.value, count: scalar.length),
                        as: UTF8.self) == "42")
}""",
    ),
    "yaml-cpp": (
        "jbeder/yaml-cpp", "yaml-cpp-0.9.0", "25cb043240f828a8c51beb830569634bc7ac603978e0f69d6b63558dadefd49a",
        "YamlCpp", [".", "--headers", "include", "--module-name", "YamlCpp",
         "-DYAML_CPP_BUILD_TOOLS=OFF", "-DYAML_CPP_BUILD_TESTS=OFF", "-DYAML_BUILD_SHARED_LIBS=OFF",
         "-DCMAKE_BUILD_TYPE=SwiftPM", "--omit-flag=-fPIC", "--omit-flag=-Wall",
         "--omit-flag=-Wextra", "--omit-flag=-Wshadow", "--omit-flag=-Weffc++",
         "--omit-flag=-Wno-long-long", "--omit-flag=-pedantic", "--omit-flag=-pedantic-errors"],
        """#include <yaml-cpp/yaml.h>
int main() {
    const auto node = YAML::Load("answer: [41, 42]");
    return node["answer"][1].as<int>() == 42 ? 0 : 1;
}""",
    ),
    "libcbor": (
        "PJK/libcbor", "v0.14.0", "a8c1516e741562cf95aa4479c64916c3d4d2623e24fdc35e414e2320e7300aae",
        "LibCBOR", [".", "--module-name", "LibCBOR", "--export-header", "src/cbor.h",
         *[item for h in CBOR_PUBLIC for item in ("--export-header", f"src/cbor/{h}=cbor/{h}")],
         "--generated-header", "cbor/configuration.h", "--generated-header", "src/cbor/cbor_export.h",
         "--export-header", "cbor/configuration.h=cbor/configuration.h",
         "--export-header", "src/cbor/cbor_export.h=cbor/cbor_export.h",
         "-DBUILD_SHARED_LIBS=OFF", "-DWITH_TESTS=OFF", "-DWITH_EXAMPLES=OFF", "-DSANITIZE=OFF",
         "-DCMAKE_C_STANDARD=17", "-DCMAKE_BUILD_TYPE=SwiftPM", "--omit-flag=-pedantic"],
        """let input: [UInt8] = [0x18, 42]
var result = cbor_load_result()
var item = cbor_load(input, input.count, &result)
precondition(item != nil && result.read == input.count)
defer { cbor_decref(&item) }
precondition(cbor_get_int(item) == 42)""",
    ),
    "json-c": (
        "json-c/json-c", "json-c-0.19-20260627",
        "f17a6d7d265cf840dfd8f0f46a606d98c6b5b26dc7cfe27275d1546a213086c8",
        "JSONC", [".", "--module-name", "JSONC", "--stage-exclude", "tests",
         *[item for header in JSON_C_HEADERS for item in ("--export-header", header)],
         "--generated-header", "config.h", "--generated-header", "json.h",
         "--generated-header", "json_config.h", "-DBUILD_TESTING=OFF", "-DBUILD_APPS=OFF",
         "-DBUILD_SHARED_LIBS=OFF", "-DDISABLE_WERROR=ON", "-DDISABLE_EXTRA_LIBS=ON",
         "-DCMAKE_BUILD_TYPE=SwiftPM", "--omit-flag=-ffunction-sections",
         "--omit-flag=-fdata-sections", "--omit-flag=-Wall", "--omit-flag=-Wcast-qual",
         "--omit-flag=-Wno-error=deprecated-declarations", "--omit-flag=-Wextra",
         "--omit-flag=-Wwrite-strings", "--omit-flag=-Wno-unused-parameter",
         "--omit-flag=-Wstrict-prototypes", "--omit-flag=-Wno-shorten-64-to-32", "--omit-flag=-fPIC"],
        """let root = json_tokener_parse(#"{"outer":{"answer":42}}"#)!
defer { _ = json_object_put(root) }
var value: OpaquePointer?
precondition(json_pointer_get(root, "/outer/answer", &value) == 0)
precondition(json_object_get_int(value) == 42)""",
    ),
    "jansson": (
        "akheron/jansson", "v2.14.1", "979210eaffdffbcf54cfc34d047fccde13f21b529a381df26db871d886f729a4",
        "jansson", [".", "--header", "src/jansson.h",
         "--generated-header", "include/jansson_config.h=src/jansson_config.h",
         "--generated-header", "private_include/jansson_private_config.h",
         "-DCMAKE_POLICY_VERSION_MINIMUM=3.5", "-DJANSSON_BUILD_DOCS=OFF",
         "-DJANSSON_WITHOUT_TESTS=ON", "-DJANSSON_BUILD_SHARED_LIBS=OFF",
         "--omit-flag=-Wno-format-truncation", "--omit-flag=-fPIC"],
        """let document = json_loads(#"{"answer":42}"#, 0, nil)!
defer { json_delete(document) }
precondition(json_integer_value(json_object_get(document, "answer")) == 42)""",
    ),
    "cmark": (
        "commonmark/cmark", "0.31.1", "3da93db5469c30588cfeb283d9d62edfc6ded9eb0edc10a4f5bbfb7d722ea802",
        "cmark", [".", "--export-header", "src/cmark.h", "--export-header", "src/cmark_export.h",
         "--export-header", "src/cmark_version.h",
         "--generated-header", "src/cmark_export.h", "--generated-header", "src/cmark_version.h",
         "-DBUILD_SHARED_LIBS=OFF", "-DBUILD_TESTING=OFF",
         "-DCMAKE_POLICY_VERSION_MINIMUM=3.5", "-DCMAKE_BUILD_TYPE=SwiftPM",
         "--omit-flag=-fPIC", "--omit-flag=-fvisibility=hidden", "--omit-flag=-Wall",
         "--omit-flag=-Wextra", "--omit-flag=-pedantic", "--omit-flag=-Wstrict-prototypes"],
        """let markdown = "## Swift package"
let document = cmark_parse_document(markdown, markdown.utf8.count, 0)!
defer { cmark_node_free(document) }
precondition(cmark_node_get_heading_level(cmark_node_first_child(document)) == 2)""",
    ),
}


_png_repo, _png_tag, _png_digest, _png_module, _png_args, _png_body = CASES["libpng"]
CASES["libpng-build-header"] = (
    _png_repo, _png_tag, _png_digest, _png_module,
    [arg for arg in _png_args if arg not in ("-DAWK=OFF", "--generated-header=pnglibconf.h",
                                            "--prebuilt-header=png_genfiles=pnglibconf.h")]
    + ["--build-header=png_genfiles=pnglibconf.h", "--build-header=png_genfiles=pngprefix.h"],
    _png_body,
)
CASES["zziplib-package"] = CASES["zziplib"]


def make_tagged_fixture(work, source, required):
    """Create a throwaway SCM dependency from the committed package files."""
    git = ["git", "-c", "core.hooksPath=/dev/null", "-c", "commit.gpgsign=false", "-c", "tag.gpgSign=false"]
    subprocess.run([*git, "init", "-q", str(source)], check=True)
    subprocess.run([*git, "-C", str(source), "add", "--all"], check=True)
    subprocess.run([*git, "-C", str(source), "add", "-f", "--", *required], check=True)
    subprocess.run([*git, "-C", str(source), "-c", "user.name=Fixture", "-c",
                    "user.email=fixture@example.invalid", "commit", "-qm", "Generated SwiftPM fixture"], check=True)
    subprocess.run([*git, "-C", str(source), "tag", "1.0.0"], check=True)
    revision = subprocess.check_output([*git, "-C", str(source), "rev-parse", "HEAD"], text=True).strip()
    tag_repo = work / "zlib-fixture.git"
    subprocess.run([*git, "clone", "--quiet", "--bare", "--no-hardlinks", str(source), str(tag_repo)], check=True)

    return tag_repo.resolve().as_uri(), revision


def check_zlib_pin(consumer, revision):
    resolved = json.loads((consumer / "Package.resolved").read_text())
    matches = [pin for pin in resolved["pins"] if pin["identity"] == "zlib-fixture"]
    if len(matches) != 1 or matches[0]["state"] != {"revision": revision, "version": "1.0.0"}:
        raise RuntimeError("SwiftPM did not resolve the expected generated zlib tag and revision")


def verify_tagged_zlib(work, source, consumer, env):
    required = ("Package.swift", "SwiftPMHeaders/module.modulemap", "zlib.h", "zconf.h")
    uri, revision = make_tagged_fixture(work, source, required)
    tagged = work / "tagged-consumer"
    shutil.copytree(consumer / "Sources", tagged / "Sources")
    manifest = (consumer / "Package.swift").read_text()
    local = f'.package(name: "Fixture", path: "../{source.name}")'
    manifest = manifest.replace(local, f'.package(url: "{uri}", exact: "1.0.0")')
    if uri not in manifest:
        raise RuntimeError("Tag test did not replace the local-path dependency")
    (tagged / "Package.swift").write_text(manifest.replace('package: "Fixture"', 'package: "zlib-fixture"'))
    for configuration in ("debug", "release"):
        subprocess.run(["swift", "run", "--package-path", str(tagged), "-c", configuration, "Smoke"],
                       env=env, check=True)
    check_zlib_pin(tagged, revision)
    checkout = tagged / ".build" / "checkouts" / "zlib-fixture"
    if (checkout / "CMakeLists.txt").exists() or any(
            (checkout / path).read_bytes() != (source / path).read_bytes() for path in required):
        raise RuntimeError("Fresh Git checkout did not preserve the generated manifest and headers")
    print("PASS: generated zlib package resolved from exact Git tag (debug and release)", flush=True)


def extract_fixture(work, key, repo, tag, digest):
    archive = work / "source.tar.gz"
    local_cache = os.environ.get("CMAKE2SPM_FIXTURE_CACHE")
    if local_cache:
        archive.write_bytes((Path(local_cache) / (key + ".tgz")).read_bytes())
    else:
        with urllib.request.urlopen(f"https://codeload.github.com/{repo}/tar.gz/refs/tags/{tag}", timeout=60) as f:
            archive.write_bytes(f.read(20_000_001))
    if sha256(archive.read_bytes()).hexdigest() != digest:
        raise ValueError(f"{key}: archive SHA-256 mismatch")
    with tarfile.open(archive) as f:
        f.extractall(work, filter="data")
    return next(p for p in work.iterdir() if p.is_dir())


def prepare_mapped_zlib(work, converter):
    zlib = work / "zlib-upstream"
    zlib.mkdir()
    repo, tag, digest, *_ = CASES["zlib"]
    upstream = extract_fixture(zlib, "zlib", repo, tag, digest)
    staged = work / "zlib-source-package"
    headers = ("zlib.h", "zconf.h")
    subprocess.run([converter, str(upstream), "zlibstatic", "--module-name", "SourceZlib",
                    "--generated-header", "zconf.h", "--stage-dir", str(staged),
                    *(f"--export-header={name}" for name in headers),
                    "-DCMAKE_POLICY_VERSION_MINIMUM=3.5", "-DZLIB_BUILD_EXAMPLES=OFF"], check=True)
    (staged / "CMakeLists.txt").unlink()
    url, revision = make_tagged_fixture(work, staged, (
        "Package.swift", *(f"SwiftPMHeaders/SourceZlib/{name}" for name in headers)))
    mapping = work / "package-map.json"
    mapping.write_text(json.dumps({"ZLIB::ZLIB": {"url": url, "version": "1.0.0", "product": "SourceZlib"}}))
    return mapping, revision


def verify_narrow_pugixml_private_link(work, original, saved_cmakelists, converter, args, env):
    project = work / "pugi-private-project"
    pugi = project / "sdk" / "vendor" / "pugixml"
    # The earlier Swift smoke hides the upstream CMakeLists and writes its own package.
    shutil.copytree(original, pugi, ignore=shutil.ignore_patterns("Package.swift", ".build", ".swiftpm"))
    shutil.copy2(saved_cmakelists, pugi / "CMakeLists.txt")
    (project / "CMakeLists.txt").write_text("""cmake_minimum_required(VERSION 4.5)
project(PugiPrivate LANGUAGES CXX)
add_subdirectory(sdk/vendor/pugixml)
add_library(XmlReader STATIC sdk/reader/src/XmlReader.cpp)
target_include_directories(XmlReader PUBLIC sdk/reader/include)
target_link_libraries(XmlReader PRIVATE pugixml-static)
# Pugixml's XPath implementation (in the same translation unit) needs libm on Linux.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(XmlReader PRIVATE m)
endif()
""")
    include = project / "sdk" / "reader" / "include"
    include.mkdir(parents=True)
    (include / "XmlReader.h").write_text("""#pragma once
#ifdef __cplusplus
extern "C" {
#endif
int xml_root_value(const char *xml);
#ifdef __cplusplus
}
#endif
""")
    cpp = include.parent / "src"
    cpp.mkdir()
    (cpp / "XmlReader.cpp").write_text("""#include "XmlReader.h"
#include "pugixml.hpp"
int xml_root_value(const char *xml) {
    pugi::xml_document doc;
    if (!doc.load_string(xml)) return -1;
    return doc.child("root").text().as_int();
}
""")
    unrelated = Path("docs/fr.lproj/Localizable.strings")
    (project / unrelated).parent.mkdir(parents=True)
    (project / unrelated).write_text('"hello" = "Bonjour";\n')
    options = [arg for arg in args if arg.startswith(("-D", "--omit-flag="))]
    stage = work / "pugi-private-package"
    command = [converter, str(project), "--narrow-target-path",
               "-DPUGIXML_INSTALL=OFF", *options]
    subprocess.run([*command, "--stage-dir", str(stage)], check=True)
    manifest = (stage / "Package.swift").read_text()
    expected = ('name: "XmlReader"', 'dependencies: ["pugixml_static"]',
                'path: "sdk"', 'sources: ["reader/src/XmlReader.cpp"]',
                'publicHeadersPath: "reader/include"', '.headerSearchPath("vendor/pugixml/src")',
                'path: "sdk/vendor/pugixml/src"', 'sources: ["pugixml.cpp"]', "cxxLanguageStandard: .cxx17")
    if not all(marker in manifest for marker in expected) or 'path: "."' in manifest:
        raise RuntimeError(f"Unexpected pugixml PRIVATE-linked paths:\n{manifest}")
    if ('.linkedLibrary("m")' in manifest) != sys.platform.startswith("linux"):
        raise RuntimeError("Generated linker settings must match the fixture's native libm dependency")
    if ".binaryTarget(" in manifest or (stage / "SwiftPMHeaders").exists():
        raise RuntimeError("Pugixml regression must build local sources without an auxiliary header tree")
    if (stage / unrelated).read_bytes() != (project / unrelated).read_bytes():
        raise RuntimeError("Narrow target paths must leave untouched localization in the staged tree")
    for file in (stage / "CMakeLists.txt", stage / "sdk" / "vendor" / "pugixml" / "CMakeLists.txt"):
        file.unlink()
    consumer = work / "pugi-private-consumer"
    (consumer / "Sources" / "Smoke").mkdir(parents=True)
    (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Consumer",
    dependencies: [.package(name: "Fixture", path: "../pugi-private-package")],
    targets: [.executableTarget(name: "Smoke", dependencies: [
        .product(name: "XmlReader", package: "Fixture")
    ])])
""")
    (consumer / "Sources" / "Smoke" / "main.swift").write_text("""import XmlReader
precondition(xml_root_value("<root>42</root>") == 42)
precondition(xml_root_value("<root") == -1)
""")
    for configuration in ("debug", "release"):
        subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", configuration, "Smoke"],
                       env=env, check=True)
    print("PASS: independently linked Swift consumer parses XML through a narrow pugixml PRIVATE dependency",
          flush=True)

    hidden_stage = work / "pugi-hidden-package"
    subprocess.run([converter, str(project), "XmlReader", "--headers", "sdk/reader/include",
                    "--narrow-target-path", "-DPUGIXML_INSTALL=OFF", *options,
                    "--stage-dir", str(hidden_stage)], check=True)
    manifest = (hidden_stage / "Package.swift").read_text()
    if (not all(marker in manifest for marker in (*expected, 'publicHeadersPath: "SwiftPMHeaders"'))
            or 'path: "."' in manifest or '.library(name: "pugixml_static"' in manifest
            or '.binaryTarget(' in manifest or (hidden_stage / "SwiftPMHeaders").exists()):
        raise RuntimeError(f"Unexpected package with an unpublished pugixml target:\n{manifest}")
    if ('.linkedLibrary("m")' in manifest) != sys.platform.startswith("linux"):
        raise RuntimeError("The single product must retain the fixture's native libm setting")
    hidden_headers = hidden_stage / "sdk/vendor/pugixml/src/SwiftPMHeaders"
    if (tuple(sorted(path.name for path in hidden_headers.iterdir())) != ("module.modulemap",)
            or (hidden_headers / "module.modulemap").read_text() != "module pugixml_static {}\n"):
        raise RuntimeError("The hidden pugixml target must not copy any public headers")
    if (hidden_stage / unrelated).read_bytes() != (project / unrelated).read_bytes():
        raise RuntimeError("Choosing a single product must keep unrelated staged files")
    for file in (hidden_stage / "CMakeLists.txt",
                 hidden_stage / "sdk" / "vendor" / "pugixml" / "CMakeLists.txt"):
        file.unlink()
    hidden_consumer = work / "pugi-hidden-consumer"
    shutil.copytree(consumer, hidden_consumer, ignore=shutil.ignore_patterns(".build", ".swiftpm"))
    consumer_manifest = hidden_consumer / "Package.swift"
    consumer_manifest.write_text(consumer_manifest.read_text().replace(
        'path: "../pugi-private-package"', 'path: "../pugi-hidden-package"'))
    for configuration in ("debug", "release"):
        subprocess.run(["swift", "run", "--package-path", str(hidden_consumer), "-c", configuration, "Smoke"],
                       env=env, check=True)
    print("PASS: Swift parses XML with real pugixml kept as an unpublished narrow target", flush=True)

    # Keep the existing real XML implementation behind an extra PRIVATE source library.
    parser = project / "sdk" / "parser"
    (parser / "include").mkdir(parents=True)
    (parser / "src").mkdir()
    (parser / "include" / "XmlParser.hpp").write_text("""#pragma once
int parse_root_value(const char *xml);
""")
    reader_source = cpp / "XmlReader.cpp"
    (parser / "src" / "XmlParser.cpp").write_text(reader_source.read_text()
        .replace('#include "XmlReader.h"', '#include "XmlParser.hpp"')
        .replace('int xml_root_value(', 'int parse_root_value('))
    reader_source.write_text("""#include "XmlReader.h"
#include "XmlParser.hpp"
int xml_root_value(const char *xml) { return parse_root_value(xml); }
""")
    root_cmake = project / "CMakeLists.txt"
    root_cmake.write_text(root_cmake.read_text().replace(
        'target_link_libraries(XmlReader PRIVATE pugixml-static)',
        '''add_library(XmlParser STATIC sdk/parser/src/XmlParser.cpp)
target_include_directories(XmlParser PUBLIC sdk/parser/include)
target_link_libraries(XmlParser PRIVATE pugixml-static)
target_link_libraries(XmlReader PRIVATE XmlParser)''')
        .replace('target_link_libraries(XmlReader PRIVATE m)',
                 'target_link_libraries(XmlParser PRIVATE m)'))
    nested_stage = work / "pugi-nested-package"
    subprocess.run([converter, str(project), "XmlReader", "--headers", "sdk/reader/include",
                    "--narrow-target-path", "-DPUGIXML_INSTALL=OFF", *options,
                    "--stage-dir", str(nested_stage)], check=True)
    manifest = (nested_stage / "Package.swift").read_text()
    for name, uses in (("XmlReader", "XmlParser"), ("XmlParser", "pugixml_static")):
        if not re.search(rf'name: "{name}",\s+dependencies: \["{uses}"\]', manifest):
            raise RuntimeError(f"Unexpected direct dependencies for {name}:\n{manifest}")
    for internal in ("XmlParser", "pugixml_static"):
        if f'.library(name: "{internal}"' in manifest:
            raise RuntimeError(f"Internal target unexpectedly exported: {internal}")
    if 'path: "."' in manifest or '.binaryTarget(' in manifest:
        raise RuntimeError("The generated package must build each local C++ source target below the root")
    for internal in ("XmlParser", "pugixml_static"):
        maps = list(nested_stage.glob(f"**/SwiftPMHeaders/{internal}/module.modulemap"))
        if len(maps) != 1 or maps[0].read_text() != f"module {internal} {{}}\n":
            raise RuntimeError(f"Expected one module map without public headers for {internal}")
    if ('.linkedLibrary("m")' in manifest) != sys.platform.startswith("linux"):
        raise RuntimeError("The internal parser must retain the native libm setting")
    if (nested_stage / unrelated).read_bytes() != (project / unrelated).read_bytes():
        raise RuntimeError("Nested target paths must preserve unrelated staged files")
    for file in (nested_stage / "CMakeLists.txt",
                 nested_stage / "sdk" / "vendor" / "pugixml" / "CMakeLists.txt"):
        file.unlink()
    nested_consumer = work / "pugi-nested-consumer"
    shutil.copytree(consumer, nested_consumer, ignore=shutil.ignore_patterns(".build", ".swiftpm"))
    consumer_manifest = nested_consumer / "Package.swift"
    consumer_manifest.write_text(consumer_manifest.read_text().replace(
        'path: "../pugi-private-package"', 'path: "../pugi-nested-package"'))
    for configuration in ("debug", "release"):
        subprocess.run(["swift", "run", "--package-path", str(nested_consumer), "-c", configuration, "Smoke"],
                       env=env, check=True)
    print("PASS: Swift parses XML through a private C++ chain to real pugixml", flush=True)

    # Add a second independent package product sharing the same C++ parser and pugixml.
    alt = project / "sdk" / "alternate"
    (alt / "include").mkdir(parents=True)
    (alt / "src").mkdir()
    (alt / "include" / "XmlReaderAlt.h").write_text((include / "XmlReader.h").read_text()
        .replace("xml_root_value", "alt_xml_root_value"))
    (alt / "src" / "XmlReaderAlt.cpp").write_text(reader_source.read_text()
        .replace("XmlReader.h", "XmlReaderAlt.h").replace("xml_root_value", "alt_xml_root_value"))
    with root_cmake.open("a") as cmake:
        cmake.write("""add_library(XmlReaderAlt STATIC sdk/alternate/src/XmlReaderAlt.cpp)
target_include_directories(XmlReaderAlt PUBLIC sdk/alternate/include)
target_link_libraries(XmlReaderAlt PRIVATE XmlParser)
""")
    shared_stage = work / "pugi-shared-package"
    subprocess.run([converter, str(project), "XmlReader", "XmlReaderAlt", "--narrow-target-path",
                    "-DPUGIXML_INSTALL=OFF", *options, "--stage-dir", str(shared_stage)], check=True)
    manifest = (shared_stage / "Package.swift").read_text()
    if ('path: "."' in manifest or manifest.count('.library(name:') != 2 or
            manifest.count('name: "XmlParser",') != 1 or manifest.count('name: "pugixml_static",') != 1):
        raise RuntimeError(f"Expected exactly two products and one copy of each internal target:\n{manifest}")
    for product in ("XmlReader", "XmlReaderAlt"):
        if (f'.library(name: "{product}"' not in manifest or
                not re.search(rf'name: "{product}",\s+dependencies: \["XmlParser"\]', manifest)):
            raise RuntimeError(f"Expected {product} to link the shared C++ parser:\n{manifest}")
    if not re.search(r'name: "XmlParser",\s+dependencies: \["pugixml_static"\]', manifest):
        raise RuntimeError("The shared parser must link upstream pugixml")
    for file in (shared_stage / "CMakeLists.txt",
                 shared_stage / "sdk" / "vendor" / "pugixml" / "CMakeLists.txt"):
        file.unlink()
    for product, function in (("XmlReader", "xml_root_value"), ("XmlReaderAlt", "alt_xml_root_value")):
        app = work / f"pugi-consumer-{product}"
        shutil.copytree(consumer, app, ignore=shutil.ignore_patterns(".build", ".swiftpm"))
        consumer_manifest = app / "Package.swift"
        consumer_manifest.write_text(consumer_manifest.read_text()
            .replace('path: "../pugi-private-package"', 'path: "../pugi-shared-package"')
            .replace('.product(name: "XmlReader"', f'.product(name: "{product}"'))
        main = app / "Sources" / "Smoke" / "main.swift"
        main.write_text(main.read_text().replace("import XmlReader", f"import {product}")
                        .replace("xml_root_value", function))
        for configuration in ("debug", "release"):
            subprocess.run(["swift", "run", "--package-path", str(app), "-c", configuration, "Smoke"],
                           env=env, check=True)
    print("PASS: separate Swift consumers choose two products sharing real pugixml", flush=True)

    combined = work / "pugi-combined-consumer"
    (combined / "Sources" / "Smoke").mkdir(parents=True)
    (combined / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Consumer",
    dependencies: [.package(name: "Fixture", path: "../pugi-shared-package")],
    targets: [.executableTarget(name: "Smoke", dependencies: [
        .product(name: "XmlReader", package: "Fixture"),
        .product(name: "XmlReaderAlt", package: "Fixture")
    ])])
""")
    (combined / "Sources" / "Smoke" / "main.swift").write_text("""import XmlReader
import XmlReaderAlt
precondition(xml_root_value("<root>42</root>") == 42)
precondition(alt_xml_root_value("<root>17</root>") == 17)
precondition(xml_root_value("<root") == -1)
precondition(alt_xml_root_value("<root") == -1)
""")
    for configuration in ("debug", "release"):
        subprocess.run(["swift", "run", "--package-path", str(combined), "-c", configuration, "Smoke"],
                       env=env, check=True)
    print("PASS: one Swift executable uses both products sharing real pugixml", flush=True)




def verify_auto_public_pugixml_products(work, project, converter, options, env):
    """Discover all three source products without naming any target."""
    stage = work / "pugi-auto-public-cxx17-package"
    flags = ["--export-dependency-headers", "--narrow-target-path", *options,
             "-DCMAKE_CXX_STANDARD=17"]
    command = [converter, str(project), *flags]
    preview = subprocess.check_output([*command, "--print-manifest"], text=True)
    explicit = subprocess.check_output([converter, str(project), "XmlReader", "PugiParser", "XmlCounter",
                                        *flags, "--print-manifest"], text=True)
    subprocess.run([*command, "--stage-dir", str(stage)], check=True)
    manifest = (stage / "Package.swift").read_text()
    if not (manifest == preview == explicit and manifest.count(".library(name:") == 3
            and manifest.count('name: "PugiParser"') == 2
            and "cxxLanguageStandard: .cxx17" in manifest):
        raise RuntimeError(f"Unexpected automatic PUBLIC manifest:\n{manifest}")
    for directory, name in (("reader", "XmlReader"), ("counter", "XmlCounter"), ("parser", "PugiParser")):
        headers = stage / directory / "SwiftPMHeaders" / name
        if not (headers / "_cmake2spm_umbrella.h").is_file():
            raise RuntimeError(f"Missing automatically selected product umbrella: {name}")
        shutil.rmtree(stage / directory / "include")
    (stage / "CMakeLists.txt").unlink()
    graph = json.loads(subprocess.check_output(
        ["swift", "package", "--package-path", str(stage), "dump-package"], text=True, env=env))
    if {p["name"] for p in graph["products"]} != {"PugiParser", "XmlReader", "XmlCounter"}:
        raise RuntimeError(f"Automatic selection lost a product: {graph['products']}")
    if {n["name"]: [d["byName"][0] for d in n["dependencies"]] for n in graph["targets"]} != {
            "PugiParser": [], "XmlReader": ["PugiParser"], "XmlCounter": ["PugiParser"]}:
        raise RuntimeError(f"Automatic selection duplicated a target: {graph['targets']}")
    app = work / "pugi-auto-public-cxx17-consumer"
    (app / "Sources/SwiftSmoke").mkdir(parents=True)
    (app / "Sources/CppSmoke").mkdir(parents=True)
    (app / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Consumer",
    dependencies: [.package(name: "Fixture", path: "../pugi-auto-public-cxx17-package")],
    targets: [
        .executableTarget(name: "SwiftSmoke", dependencies: [
            .product(name: "XmlReader", package: "Fixture"),
            .product(name: "XmlCounter", package: "Fixture"),
            .product(name: "PugiParser", package: "Fixture")
        ], swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppSmoke", dependencies: [
            .product(name: "XmlReader", package: "Fixture"),
            .product(name: "XmlCounter", package: "Fixture"),
            .product(name: "PugiParser", package: "Fixture")
        ])
    ], cxxLanguageStandard: .cxx17)
""")
    (app / "Sources/SwiftSmoke/main.swift").write_text('''import PugiParser
import XmlReader
import XmlCounter
precondition(xmlsdk.parse_value("<root>42</root>") == 42)
precondition(xmlcounter.parse_count("<root><entry/><entry/></root>") == 2)
''')
    (app / "Sources/CppSmoke/main.cpp").write_text('''#include <pugixml.hpp>
#include <XmlReader.hpp>
#include <XmlCounter.hpp>
int main() {
    pugi::xml_document doc;
    if (!doc.load_string("<root>42<entry/><entry/></root>")) return 1;
    return xmlsdk::root_value(doc) != 42 || xmlcounter::count_entries(doc) != 2;
}
''')
    for mode in ("debug", "release"):
        for name in ("SwiftSmoke", "CppSmoke"):
            subprocess.run(["swift", "run", "--package-path", str(app), "-c", mode, name],
                           env=env, check=True)
    print("PASS: automatic target discovery publishes real pugixml and both C++17 dependents", flush=True)


def verify_two_public_pugixml_products(work, project, converter, options, env):
    """Reuse the pinned pugixml PUBLIC fixture with a second selected root."""
    (project / "counter/include").mkdir(parents=True)
    (project / "counter/src").mkdir()
    cmake = project / "CMakeLists.txt"
    cmake.write_text(cmake.read_text() + """
add_library(XmlCounter STATIC counter/src/XmlCounter.cpp)
target_include_directories(XmlCounter PUBLIC counter/include)
target_link_libraries(XmlCounter PUBLIC PugiParser)
""")
    (project / "counter/include/XmlCounter.hpp").write_text("""#pragma once
#include <pugixml.hpp>
namespace xmlcounter {
int count_entries(const pugi::xml_document &doc);
int parse_count(const char *xml);
}
""")
    (project / "counter/src/XmlCounter.cpp").write_text("""#include "XmlCounter.hpp"
namespace xmlcounter {
int count_entries(const pugi::xml_document &doc) {
    int count = 0;
    for (const auto &entry : doc.child("root").children("entry")) {
        (void)entry;
        ++count;
    }
    return count;
}
int parse_count(const char *xml) {
    pugi::xml_document doc;
    if (!doc.load_string(xml)) return -1;
    return count_entries(doc);
}
}
""")
    stage = work / "pugi-two-public-cxx17-package"
    command = [converter, str(project), "XmlReader", "XmlCounter",
               "--export-dependency-headers", "--narrow-target-path",
               *options, "-DCMAKE_CXX_STANDARD=17"]
    preview = subprocess.check_output([*command, "--print-manifest"], text=True)
    subprocess.run([*command, "--stage-dir", str(stage)], check=True)
    manifest = (stage / "Package.swift").read_text()
    if (preview != manifest or manifest.count(".library(name:") != 2
            or 'cxxLanguageStandard: .cxx17' not in manifest
            or '.library(name: "PugiParser"' in manifest
            or manifest.count('name: "PugiParser"') != 1):
        raise RuntimeError(f"Unexpected public multi-product C++17 manifest:\n{manifest}")
    for directory, target, paths in (
        ("reader", "XmlReader", ("XmlReader.hpp",)),
        ("counter", "XmlCounter", ("XmlCounter.hpp",)),
        ("parser", "PugiParser", ("pugixml.hpp", "pugiconfig.hpp")),
    ):
        headers = stage / directory / "SwiftPMHeaders" / target
        if "requires cplusplus" not in (headers / "module.modulemap").read_text():
            raise RuntimeError(f"Missing C++ module requirement for {target}")
        for path in paths:
            if (headers / path).read_bytes() != (project / directory / "include" / path).read_bytes():
                raise RuntimeError(f"Unexpected modified C++ public header: {path}")
        shutil.rmtree(stage / directory / "include")
    (stage / "CMakeLists.txt").unlink()
    app = work / "pugi-two-public-cxx17-consumer"
    (app / "Sources/SwiftSmoke").mkdir(parents=True)
    (app / "Sources/CppSmoke").mkdir(parents=True)
    (app / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Consumer",
    dependencies: [.package(name: "Fixture", path: "../pugi-two-public-cxx17-package")],
    targets: [
        .executableTarget(name: "SwiftSmoke", dependencies: [
            .product(name: "XmlReader", package: "Fixture"),
            .product(name: "XmlCounter", package: "Fixture")
        ], swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppSmoke", dependencies: [
            .product(name: "XmlReader", package: "Fixture"),
            .product(name: "XmlCounter", package: "Fixture")
        ])
    ], cxxLanguageStandard: .cxx17)
""")
    (app / "Sources/SwiftSmoke/main.swift").write_text('''import XmlReader
import XmlCounter
precondition(xmlsdk.parse_value("<root>42</root>") == 42)
precondition(xmlcounter.parse_count("<root><entry/><entry/></root>") == 2)
precondition(xmlsdk.parse_value("<root") == -1 && xmlcounter.parse_count("<root") == -1)
''')
    (app / "Sources/CppSmoke/main.cpp").write_text("""#include <XmlReader.hpp>
#include <XmlCounter.hpp>
int main() {
    pugi::xml_document doc;
    if (!doc.load_string("<root>42<entry/><entry/></root>")) return 1;
    if (xmlsdk::root_value(doc) != 42 || xmlcounter::count_entries(doc) != 2) return 2;
    return 0;
}
""")
    package = json.loads(subprocess.check_output(
        ["swift", "package", "--package-path", str(stage), "dump-package"], text=True, env=env))
    graph = {node["name"]: [dep["byName"][0] for dep in node["dependencies"]] for node in package["targets"]}
    if graph != {"XmlReader": ["PugiParser"], "XmlCounter": ["PugiParser"], "PugiParser": []}:
        raise RuntimeError(f"Unexpected shared pugixml dependency graph: {graph}")
    if {p["name"] for p in package["products"]} != {"XmlReader", "XmlCounter"}:
        raise RuntimeError(f"Unexpected selected C++17 products: {package['products']}")
    for mode in ("debug", "release"):
        for name in ("SwiftSmoke", "CppSmoke"):
            subprocess.run(["swift", "run", "--package-path", str(app), "-c", mode, name],
                           env=env, check=True)
    print("PASS: Swift and C++ consumers use two public C++17 products sharing real pugixml", flush=True)
    verify_auto_public_pugixml_products(work, project, converter, options, env)


def verify_narrow_pugixml_public_link(work, original, converter, args, env, standard=17):
    stem = f"pugi-public-cxx{standard}"
    project = work / f"{stem}-project"
    # Use the pinned upstream implementation, in a fixture with separate public headers.
    for rel in ("reader/include", "reader/src", "parser/include", "parser/src"):
        (project / rel).mkdir(parents=True)
    for name in ("pugixml.hpp", "pugiconfig.hpp"):
        shutil.copy2(original / "src" / name, project / "parser/include" / name)
    shutil.copy2(original / "src/pugixml.cpp", project / "parser/src/pugixml.cpp")
    (project / "CMakeLists.txt").write_text("""cmake_minimum_required(VERSION 4.5)
project(PugiPublic LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17 CACHE STRING "")
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_library(PugiParser STATIC parser/src/pugixml.cpp)
target_include_directories(PugiParser PUBLIC parser/include)
if(PUGI_WIDE)
    target_compile_definitions(PugiParser PUBLIC PUGIXML_WCHAR_MODE)
endif()
add_library(XmlReader STATIC reader/src/XmlReader.cpp)
target_include_directories(XmlReader PUBLIC reader/include)
target_link_libraries(XmlReader PUBLIC PugiParser)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(XmlReader PRIVATE m)
endif()
""")
    (project / "reader/include/XmlReader.hpp").write_text("""#pragma once
#include <pugixml.hpp>
namespace xmlsdk {
int root_value(const pugi::xml_document &doc);
#ifndef PUGIXML_WCHAR_MODE
int parse_value(const char *xml);
#endif
}
""")
    if standard == 20:
        public_header = project / "reader/include/XmlReader.hpp"
        public_header.write_text(public_header.read_text() + """
#if __cplusplus < 202002L
#error This public header requires ISO C++20
#endif
#include <span>
namespace xmlsdk {
inline int cxx20_value() {
    constexpr int values[] = {20, 22};
    std::span<const int, 2> view(values);
    return view[0] + view[1];
}
}
""")
    (project / "reader/src/XmlReader.cpp").write_text("""#include "XmlReader.hpp"
namespace xmlsdk {
int root_value(const pugi::xml_document &doc) {
#ifdef PUGIXML_WCHAR_MODE
    return doc.child(L"root").text().as_int();
#else
    return doc.child("root").text().as_int();
#endif
}
#ifndef PUGIXML_WCHAR_MODE
int parse_value(const char *xml) {
    pugi::xml_document doc;
    if (!doc.load_string(xml)) return -1;
    return root_value(doc);
}
#endif
}
""")
    stage = work / f"{stem}-package"
    options = [a for a in args if a.startswith(("--omit-flag=", "-D"))
               and not a.startswith(("-DCMAKE_BUILD_TYPE=", "-DCMAKE_CXX_STANDARD="))]
    command = [converter, str(project), "XmlReader", "--headers", "reader/include",
               "--narrow-target-path", "--export-dependency-headers", *options,
               f"-DCMAKE_CXX_STANDARD={standard}"]
    preview = subprocess.check_output([*command, "--print-manifest"], text=True)
    subprocess.run([*command, "--stage-dir", str(stage)], check=True)
    manifest = (stage / "Package.swift").read_text()
    expected = ('name: "XmlReader"', 'dependencies: ["PugiParser"]',
                'path: "reader"', 'path: "parser"', f'cxxLanguageStandard: .cxx{standard}',
                'publicHeadersPath: "SwiftPMHeaders/XmlReader"',
                'publicHeadersPath: "SwiftPMHeaders/PugiParser"')
    if (manifest != preview or not all(s in manifest for s in expected)
            or '.library(name: "PugiParser"' in manifest or ".headerSearchPath(" in manifest):
        raise RuntimeError(f"Unexpected narrowed PUBLIC C++ package:\n{manifest}")
    for path, name in (("reader", "XmlReader"), ("parser", "PugiParser")):
        staged_headers = stage / path / "SwiftPMHeaders" / name
        if "requires cplusplus" not in (staged_headers / "module.modulemap").read_text():
            raise RuntimeError(f"Missing C++ module requirement for {name}")
        shutil.rmtree(stage / path / "include")
    (stage / "CMakeLists.txt").unlink()

    for native in (False, True):
        consumer = work / f"{stem}-{'native' if native else 'swift'}-consumer"
        source = consumer / "Sources/Smoke"
        source.mkdir(parents=True)
        settings = "" if native else ", swiftSettings: [.interoperabilityMode(.Cxx)]"
        (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "Consumer",
    dependencies: [.package(name: "Fixture", path: "../pugi-public-package")],
    targets: [.executableTarget(name: "Smoke", dependencies: [
        .product(name: "XmlReader", package: "Fixture")
    ]%s)], cxxLanguageStandard: .cxx%d)
""".replace("pugi-public-package", stage.name) % (settings, standard))
        if native:
            (source / "main.cpp").write_text("""#include <XmlReader.hpp>
int main() {
    pugi::xml_document document;
    if (!document.load_string("<root>42</root>")) return 1;
    if (xmlsdk::root_value(document) != 42) return 2;
    return xmlsdk::parse_value("<root") == -1 ? 0 : 3;
}
""")
        else:
            (source / "main.swift").write_text("""import XmlReader
precondition(xmlsdk.parse_value("<root>42</root>") == 42)
precondition(xmlsdk.parse_value("<root") == -1)
""")
        if standard == 20:
            if native:
                main = source / "main.cpp"
                main.write_text(main.read_text().replace("    pugi::xml_document document;",
                    "    if (xmlsdk::cxx20_value() != 42) return 4;\n    pugi::xml_document document;"))
            else:
                main = source / "main.swift"
                main.write_text(main.read_text() + "precondition(xmlsdk.cxx20_value() == 42)\n")
        for configuration in ("debug", "release"):
            subprocess.run(["swift", "run", "--package-path", str(consumer),
                            "-c", configuration, "Smoke"], env=env, check=True)
    for name, option, diagnostic in (
        ("unsupported-standard", "-DCMAKE_CXX_STANDARD=23", "Expected a C++11, 14, 17 or 20 standard"),
        ("macro", "-DPUGI_WIDE=ON", "cannot prove PUBLIC C++ definitions or flags"),
    ):
        rejected = work / f"{stem}-rejected-{name}"
        p = subprocess.run([*command, option, "--stage-dir", str(rejected)],
                           text=True, capture_output=True)
        if p.returncode == 0 or diagnostic not in p.stderr or rejected.exists():
            raise RuntimeError(f"Expected safe rejection of {name}:\n{p.stdout}\n{p.stderr}")
    if standard == 17:
        print("PASS: Swift and C++ consumers use real pugixml through narrowed PUBLIC C++ headers", flush=True)
        verify_two_public_pugixml_products(work, project, converter, options, env)
    else:
        print("PASS: Swift and C++ consumers use C++20 public headers through real pugixml", flush=True)


def verify_scoped_private_xxhash(work, upstream, converter, swift_env):
    project = work / "scoped-private-xxhash"

    def write(path, body):
        destination = project / path
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_text(body)

    write("CMakeLists.txt", """cmake_minimum_required(VERSION 4.5)
project(ScopedXXHash LANGUAGES C)
add_library(XXHashLeaf STATIC vendor/xxhash/src/xxhash.c)
target_include_directories(XXHashLeaf PUBLIC vendor/xxhash/include)
add_library(HashImpl STATIC impl/src/HashImpl.c)
target_include_directories(HashImpl PUBLIC impl/include)
target_link_libraries(HashImpl PRIVATE XXHashLeaf)
add_library(HashFacade STATIC facade/src/HashFacade.c)
target_include_directories(HashFacade PUBLIC facade/include)
target_link_libraries(HashFacade PUBLIC HashImpl)
add_executable(Native Native.c)
target_link_libraries(Native PRIVATE HashFacade)
""")
    files = {"src/xxhash.c": "xxhash.c", "include/xxhash.h": "xxhash.h", "LICENSE": "LICENSE"}
    for path, name in files.items():
        destination = project / "vendor/xxhash" / path
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(upstream / name, destination)
    guard = '#if __has_include(<xxhash.h>)\n#error xxHash headers escaped their private owner\n#endif\n'
    write("impl/include/hashimpl/HashImpl.h",
          "#pragma once\n#include <stdint.h>\nuint32_t checksum_value(void);\n")
    write("impl/src/HashImpl.c",
          "#include <hashimpl/HashImpl.h>\n#include <xxhash.h>\n"
          'uint32_t checksum_value(void) { return XXH32("", 0, 0); }\n')
    write("facade/include/hashfacade/HashFacade.h",
          "#pragma once\n#include <hashimpl/HashImpl.h>\nuint32_t facade_checksum(void);\n")
    write("facade/src/HashFacade.c", "#include <hashfacade/HashFacade.h>\n" + guard +
          "uint32_t facade_checksum(void) { return checksum_value(); }\n")
    client = "#include <hashfacade/HashFacade.h>\n" + guard + (
        "int main(void) { return facade_checksum() != UINT32_C(0x02CC5D05); }\n")
    write("Native.c", client)
    build = work / "scoped-xxhash-native"
    subprocess.run(["cmake", "-S", str(project), "-B", str(build), "-G", "Ninja"], check=True)
    subprocess.run(["cmake", "--build", str(build), "--target", "Native"], check=True)
    subprocess.run([str(build / "Native")], check=True)

    stage = work / "scoped-xxhash-staged"
    command = [converter, str(project), "HashFacade", "--headers", "facade/include",
               "--export-dependency-headers", "--narrow-target-path"]
    preview = subprocess.check_output([*command, "--print-manifest"])
    subprocess.run([*command, "--stage-dir", str(stage)], check=True)
    manifest = (stage / "Package.swift").read_text()
    private = "SwiftPMPrivateHeaders/XXHashLeaf"
    if (manifest.encode() != preview or manifest.count('.library(name:') != 1
            or '.library(name: "HashFacade"' not in manifest
            or manifest.count(f'.headerSearchPath("{private}")') != 2
            or (stage / "facade" / private).exists()):
        raise RuntimeError(f"Unexpected package layout for private xxHash:\n{manifest}")
    for owner in ("impl", "vendor/xxhash"):
        if (stage / owner / private / "xxhash.h").read_bytes() != (upstream / "xxhash.h").read_bytes():
            raise RuntimeError(f"The private xxHash header for {owner} differs from upstream")
    if ((stage / "vendor/xxhash/LICENSE").read_bytes() != (upstream / "LICENSE").read_bytes()
            or (stage / "vendor/xxhash/src/xxhash.c").read_bytes() != (upstream / "xxhash.c").read_bytes()):
        raise RuntimeError("Staging must retain the untouched upstream xxHash source and license")
    for path in ("facade/include", "impl/include", "vendor/xxhash/include"):
        shutil.rmtree(stage / path)
    (stage / "CMakeLists.txt").unlink()

    consumer = work / "scoped-xxhash-consumer"
    swift = consumer / "Sources" / "SwiftSmoke"
    c = consumer / "Sources" / "CSmoke"
    swift.mkdir(parents=True)
    c.mkdir(parents=True)
    (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "HashSmoke",
    dependencies: [.package(name: "Fixture", path: "../scoped-xxhash-staged")],
    targets: [
        .executableTarget(name: "SwiftSmoke", dependencies: [.product(name: "HashFacade", package: "Fixture")]),
        .executableTarget(name: "CSmoke", dependencies: [.product(name: "HashFacade", package: "Fixture")])
    ])
""")
    (swift / "main.swift").write_text("import HashFacade\nprecondition(facade_checksum() == 0x02CC5D05)\n")
    (c / "main.c").write_text(client)
    for mode in ("debug", "release"):
        for executable in ("SwiftSmoke", "CSmoke"):
            subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", mode, executable],
                           env=swift_env, check=True)
    print("PASS: generated C package keeps pinned xxHash private for Swift and C consumers", flush=True)


def create_nested_xxhash(project, upstream):
    def write(path, contents):
        dst=project/path;dst.parent.mkdir(parents=True,exist_ok=True);dst.write_text(contents)
    write("CMakeLists.txt", """cmake_minimum_required(VERSION 4.5)
project(NestedHash LANGUAGES C)
add_library(XXHash STATIC vendor/xxhash/src/xxhash.c)
target_include_directories(XXHash PUBLIC vendor/xxhash/include)
add_library(Decoder STATIC decoder/src/Decoder.c)
target_include_directories(Decoder PUBLIC decoder/include)
target_link_libraries(Decoder PRIVATE XXHash)
add_library(Mid STATIC mid/src/Mid.c)
target_include_directories(Mid PUBLIC mid/include)
target_link_libraries(Mid PRIVATE Decoder)
add_library(Root STATIC root/src/Root.c)
target_include_directories(Root PUBLIC root/include)
target_link_libraries(Root PUBLIC Mid)
""")
    for dst, src in (("src/xxhash.c", "xxhash.c"), ("include/xxhash.h", "xxhash.h"), ("LICENSE", "LICENSE")):
        target=project/"vendor/xxhash"/dst
        target.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(upstream/src,target)
    for path,name in (("decoder","Decoder"),("mid","Mid"),("root","Root")):
        header='#pragma once\n#include <stdint.h>\n'
        if name=="Root":header+='#include <mid/Mid.h>\n'
        header+=f'uint32_t {path}_checksum(void);\n'
        write(f"{path}/include/{path}/{name}.h",header)
    guard=lambda *h: ''.join(f'#if __has_include(<{header}>)\n#error PRIVATE header leaked: {header}\n#endif\n' for header in h)
    write("decoder/src/Decoder.c",'#include <decoder/Decoder.h>\n#include <xxhash.h>\nuint32_t decoder_checksum(void) { return XXH32("", 0, 0); }\n')
    write("mid/src/Mid.c",'#include <mid/Mid.h>\n#include <decoder/Decoder.h>\n'+guard("xxhash.h")+'uint32_t mid_checksum(void) { return decoder_checksum(); }\n')
    write("root/src/Root.c",'#include <root/Root.h>\n'+guard("xxhash.h","decoder/Decoder.h")+'uint32_t root_checksum(void) { return mid_checksum(); }\n')


def verify_private_only_oss_graph(work, project, converter, env, cpp):
    """Prove a real PRIVATE-only graph gets scoped automatic output."""
    label = "pugixml" if cpp else "xxhash"
    ext, header = ("cpp", "hpp") if cpp else ("c", "h")
    project_copy = work / ("private-only-" + label + "-source")
    shutil.copytree(project, project_copy)
    cmake_file = project_copy / "CMakeLists.txt"
    cmake_file.write_text(cmake_file.read_text().replace("target_link_libraries(Root PUBLIC Mid)",
                                                        "target_link_libraries(Root PRIVATE Mid)"))
    root_header = project_copy / f"root/include/root/Root.{header}"
    root_header.write_text(root_header.read_text().replace(f"#include <mid/Mid.{header}>\n", ""))
    root_source = project_copy / f"root/src/Root.{ext}"
    root_source.write_text(root_source.read_text().replace(f"#include <root/Root.{header}>\n",
        f"#include <root/Root.{header}>\n#include <mid/Mid.{header}>\n"))
    stage = work / ("private-only-" + label + "-staged")
    command = [str(converter), str(project_copy), *(["-DBUILD_NATIVE=OFF"] if cpp else [])]
    preview = subprocess.check_output([*command, "--print-manifest"])
    subprocess.run([*command, "--stage-dir", str(stage)], check=True)
    manifest = (stage / "Package.swift").read_text()
    assert manifest.encode() == preview and 'path: "."' not in manifest, manifest
    leaf, directory = ("Pugi", "pugi") if cpp else ("XXHash", "vendor/xxhash")
    for name, folder in (("Mid", "mid"), ("Decoder", "decoder"), (leaf, directory)):
        assert (stage / folder / "SwiftPMHeaders" / name / "module.modulemap").read_text() == (
            f"module {name}_cmake2spm_impl {{}}\n")
        assert (stage / "SwiftPMPrivateProducts" / name / f"shim.{ext}").is_file()
    assert {p.name for p in (stage / "root/SwiftPMPrivateHeaders").iterdir()} == {"Mid"}
    assert manifest.count(f'sources: ["src/{"pugixml.cpp" if cpp else "xxhash.c"}"]') == 1, manifest
    for folder in ("root", "mid", "decoder", directory):
        shutil.rmtree(stage / folder / "include")
    (stage / "CMakeLists.txt").unlink()
    consumer = work / ("private-only-" + label + "-consumer")
    swift_settings = ", swiftSettings: [.interoperabilityMode(.Cxx)]" if cpp else ""
    standard = ", cxxLanguageStandard: .cxx20" if cpp else ""
    native = "CppSmoke" if cpp else "CSmoke"
    consumer.mkdir()
    (consumer / "Package.swift").write_text(f"""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "PrivateSmoke",
    dependencies: [.package(path: "../{stage.name}")],
    targets: [
        .executableTarget(name: "SwiftSmoke", dependencies: [.product(name: "Root", package: "{stage.name}")]{swift_settings}),
        .executableTarget(name: "{native}", dependencies: [.product(name: "Root", package: "{stage.name}")])
    ]{standard}
)
""")
    root_call = "root_answer() == 42" if cpp else "root_checksum() == 0x02CC5D05"
    private_call = "decode_offset" if cpp else "decoder_checksum"
    swift = f"import Root\nprecondition({root_call})\n#if CHECK_PRIVATE\n_ = {private_call}()\n#endif\n"
    indicators = [f"mid/Mid.{header}", f"decoder/Decoder.{header}", "pugixml.hpp" if cpp else "xxhash.h"]
    native_code = f"#include <root/Root.{header}>\n" + ''.join(
        f"#if __has_include(<{h}>)\n#error PRIVATE header escaped\n#endif\n" for h in indicators)
    native_code += f"int main() {{ return {root_call} ? 0 : 1; }}\n"
    for name, body in (("SwiftSmoke/main.swift", swift), (f"{native}/main.{ext}", native_code)):
        dest = consumer / "Sources" / name
        dest.parent.mkdir(parents=True)
        dest.write_text(body)
    for config in ("debug", "release"):
        for executable in ("SwiftSmoke", native):
            subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", config, executable],
                           env=env, check=True)
    rejected = subprocess.run(
        ["swift", "build", "--package-path", str(consumer), "--target", "SwiftSmoke",
         "-Xswiftc", "-DCHECK_PRIVATE"], env=env, capture_output=True, text=True)
    assert rejected.returncode != 0 and f"cannot find '{private_call}' in scope" in rejected.stdout + rejected.stderr
    print(f"PASS: {label} PRIVATE-only source graph automatically scopes transitive implementation headers", flush=True)


def verify_nested_private_xxhash_products(work, upstream, converter, swift_env):
    """Convert an actual C source graph with a PRIVATE intermediate independently selected."""
    project = work / "nested-private-xxhash-source"
    create_nested_xxhash(project, upstream)
    blocker = work / "nested-private-xxhash-no-cmake"
    blocker.mkdir()
    (blocker / "cmake").write_text("#!/bin/sh\nexit 99\n")
    (blocker / "cmake").chmod(0o755)
    env = {**swift_env, "PATH": str(blocker) + os.pathsep + swift_env["PATH"]}
    for variant, names in (("selected", ["Root", "Decoder"]), ("automatic", [])):
        package = work / ("nested-private-xxhash-" + variant)
        command = [str(converter), str(project), *names]
        preview = subprocess.check_output([*command, "--print-manifest"])
        assert preview == subprocess.check_output([*command, "--narrow-target-path", "--print-manifest"])
        assert preview == subprocess.check_output([*command, "--narrow-target-path", "--export-dependency-headers", "--print-manifest"])
        subprocess.run([*command, "--stage-dir", str(package)], check=True)
        manifest = (package / "Package.swift").read_text()
        assert manifest.encode() == preview
        assert manifest.count('sources: ["src/xxhash.c"]') == 1 and manifest.count('sources: ["src/Decoder.c"]') == 1
        automatic = variant == "automatic"
        products = ["Root", "Decoder", "Mid", "XXHash"] if automatic else ["Root", "Decoder"]
        leaf = "XXHash_cmake2spm_impl" if automatic else "XXHash"
        graph = {"Root": ["Mid"], "Mid": ["Decoder_cmake2spm_impl"],
                 "Decoder_cmake2spm_impl": [leaf], "Decoder": ["Decoder_cmake2spm_impl"], leaf: []}
        if automatic:
            graph["XXHash"] = [leaf]
        dump = json.loads(subprocess.check_output(["swift", "package", "--package-path", str(package), "dump-package"], env=env, text=True))
        assert {node["name"]: [d["byName"][0] for d in node["dependencies"]] for node in dump["targets"]} == graph
        assert {p["name"]: p["targets"] for p in dump["products"]} == {name: [name] for name in products}
        assert (package / "decoder/SwiftPMHeaders/Decoder/module.modulemap").read_text() == "module Decoder_cmake2spm_impl {}\n"
        assert (package / "vendor/xxhash/SwiftPMHeaders/XXHash/module.modulemap").read_text() == f"module {leaf} {{}}\n"
        assert (package / "vendor/xxhash/src/xxhash.c").read_bytes() == (upstream / "xxhash.c").read_bytes()
        assert (package / "vendor/xxhash/LICENSE").read_bytes() == (upstream / "LICENSE").read_bytes()
        assert (package / "SwiftPMPrivateProducts/Decoder/include/decoder/Decoder.h").read_bytes() == (project / "decoder/include/decoder/Decoder.h").read_bytes()
        if automatic:
            assert (package / "SwiftPMPrivateProducts/XXHash/include/xxhash.h").read_bytes() == (upstream / "xxhash.h").read_bytes()
        for directory in ("root", "mid", "decoder", "vendor/xxhash"):
            shutil.rmtree(package / directory / "include")
        (package / "CMakeLists.txt").unlink()
        cases = [("root", ["Root"]), ("decoder", ["Decoder"]), ("combined", ["Root", "Decoder"])]
        if automatic:
            cases += [("hash", ["XXHash"]), ("all", ["Root", "Decoder", "XXHash"])]
        for label, selected in cases:
            consumer = work / ("nested-private-xxhash-consumer-" + variant + "-" + label)
            (consumer / "Sources/SwiftSmoke").mkdir(parents=True)
            (consumer / "Sources/CSmoke").mkdir(parents=True)
            deps = ', '.join(f'.product(name: "{name}", package: "Fixture")' for name in selected)
            (consumer / "Package.swift").write_text(
                '// swift-tools-version: 5.9\nimport PackageDescription\n'
                f'let package = Package(name: "Smoke", dependencies: [.package(name: "Fixture", path: "../{package.name}")],\n'
                f'    targets: [.executableTarget(name: "SwiftSmoke", dependencies: [{deps}]),\n'
                f'              .executableTarget(name: "CSmoke", dependencies: [{deps}])])\n')
            swift = ''.join(f'import {name}\n' for name in selected)
            native = '#include <stdint.h>\n'
            predicates = []
            for name, header, check in (("Root", "root/Root.h", "root_checksum()"),
                                        ("Decoder", "decoder/Decoder.h", "decoder_checksum()"),
                                        ("XXHash", "xxhash.h", 'XXH32("", 0, 0)')):
                if name in selected:
                    native += f'#include <{header}>\n'
                    predicates.append(f'{check} == UINT32_C(0x02CC5D05)')
                    swift_check = 'XXH32(nil, 0, 0)' if name == "XXHash" else check
                    swift += f'precondition({swift_check} == 0x02CC5D05)\n'
                elif name != "Root":
                    native += f'#if __has_include(<{header}>)\n#error private header escaped\n#endif\n'
                    if name == "Decoder" or automatic:
                        swift += f'#if canImport({name})\n#error("Unselected private facade escaped")\n#endif\n'
            if "XXHash" not in selected:
                swift += '#if CHECK_PRIVATE_HASH\n#if canImport(XXHash)\nimport XXHash\n#endif\n_ = XXH32(nil, 0, 0)\n#endif\n'
            native += 'int main(void) { return ' + ' && '.join(predicates) + ' ? 0 : 1; }\n'
            (consumer / "Sources/SwiftSmoke/main.swift").write_text(swift)
            (consumer / "Sources/CSmoke/main.c").write_text(native)
            for mode in ("debug", "release"):
                for executable in ("SwiftSmoke", "CSmoke"):
                    subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", mode, executable], env=env, check=True)
            if "XXHash" not in selected:
                result = subprocess.run(["swift", "build", "--package-path", str(consumer), "--target", "SwiftSmoke",
                                         "-Xswiftc", "-DCHECK_PRIVATE_HASH"], env=env, text=True, capture_output=True)
                assert result.returncode != 0 and "cannot find 'XXH32' in scope" in result.stderr + result.stdout, result.stderr
        print(f"PASS: nested PRIVATE xxHash C products are independently selectable in the {variant} generated package", flush=True)
    verify_private_only_oss_graph(work, project, converter, env, False)


def verify_scoped_private_pugixml(work, upstream, converter, swift_env):
    project = work / "scoped-private-pugixml"

    def write(path, body):
        destination = project / path
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_text(body)

    write("CMakeLists.txt", """cmake_minimum_required(VERSION 4.5)
project(ScopedPugi LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_library(PugiLeaf STATIC parser/src/pugixml.cpp)
target_include_directories(PugiLeaf PUBLIC parser/include)
# The C++ linker driver normally supplies libm; SwiftPM needs the link declared.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(PugiLeaf PRIVATE m)
endif()
add_library(XmlImpl STATIC impl/src/XmlImpl.cpp)
target_include_directories(XmlImpl PUBLIC impl/include)
target_link_libraries(XmlImpl PRIVATE PugiLeaf)
add_library(XmlFacade STATIC facade/src/XmlFacade.cpp)
target_include_directories(XmlFacade PUBLIC facade/include)
target_link_libraries(XmlFacade PUBLIC XmlImpl)
add_executable(Native Native.cpp)
target_link_libraries(Native PRIVATE XmlFacade)
""")
    files = {"src/pugixml.cpp": "src/pugixml.cpp",
             "include/pugixml.hpp": "src/pugixml.hpp",
             "include/pugiconfig.hpp": "src/pugiconfig.hpp",
             "LICENSE.md": "LICENSE.md"}
    for path, name in files.items():
        destination = project / "parser" / path
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(upstream / name, destination)

    guard = ('#if __has_include(<pugixml.hpp>) || __has_include(<pugiconfig.hpp>)\n'
             '#error pugixml headers escaped their private owner\n#endif\n')
    write("impl/include/xmlimpl/XmlImpl.hpp",
          "#pragma once\nstatic_assert(__cplusplus >= 201703L);\nint parse_value(const char *xml);\n")
    write("impl/src/XmlImpl.cpp",
          "#include <xmlimpl/XmlImpl.hpp>\n#include <pugixml.hpp>\n"
          "int parse_value(const char *xml) { pugi::xml_document doc; "
          'return doc.load_string(xml) ? doc.child("root").text().as_int() : -1; }\n')
    write("facade/include/xmlfacade/XmlFacade.hpp",
          "#pragma once\n#include <xmlimpl/XmlImpl.hpp>\nint facade_value(const char *xml);\n")
    write("facade/src/XmlFacade.cpp", "#include <xmlfacade/XmlFacade.hpp>\n" + guard +
          "int facade_value(const char *xml) { return parse_value(xml); }\n")
    client = "#include <xmlfacade/XmlFacade.hpp>\n" + guard + (
        'int main() { return facade_value("<root>42</root>") == 42 && '
        'parse_value("<root") == -1 ? 0 : 1; }\n')
    write("Native.cpp", client)
    build = work / "scoped-pugi-native"
    subprocess.run(["cmake", "-S", str(project), "-B", str(build), "-G", "Ninja"], check=True)
    subprocess.run(["cmake", "--build", str(build), "--target", "Native"], check=True)
    subprocess.run([str(build / "Native")], check=True)

    stage = work / "scoped-pugi-staged"
    command = [converter, str(project), "XmlFacade", "--headers", "facade/include",
               "--export-dependency-headers", "--narrow-target-path"]
    preview = subprocess.check_output([*command, "--print-manifest"])
    subprocess.run([*command, "--stage-dir", str(stage)], check=True)
    manifest = (stage / "Package.swift").read_text()
    private = "SwiftPMPrivateHeaders/PugiLeaf"
    if ('.linkedLibrary("m")' in manifest) != sys.platform.startswith("linux"):
        raise RuntimeError(f"Generated link settings must match the native math library dependency:\n{manifest}")
    if (manifest.encode() != preview or manifest.count('.library(name:') != 1
            or '.library(name: "XmlFacade"' not in manifest
            or 'cxxLanguageStandard: .cxx17' not in manifest
            or 'cSettings:' in manifest or 'cxxSettings:' not in manifest
            or manifest.count(f'.headerSearchPath("{private}")') != 2
            or (stage / "facade" / private).exists()):
        raise RuntimeError(f"Unexpected package layout for private pugixml:\n{manifest}")
    for owner in ("impl", "parser"):
        for header in ("pugixml.hpp", "pugiconfig.hpp"):
            if (stage / owner / private / header).read_bytes() != (upstream / "src" / header).read_bytes():
                raise RuntimeError(f"Private pugixml header for {owner} differs from upstream")
    if ((stage / "parser/LICENSE.md").read_bytes() != (upstream / "LICENSE.md").read_bytes()
            or (stage / "parser/src/pugixml.cpp").read_bytes() != (upstream / "src/pugixml.cpp").read_bytes()
            or (stage / "parser/SwiftPMHeaders/PugiLeaf/module.modulemap").read_text() != "module PugiLeaf {}\n"):
        raise RuntimeError("Staging must retain upstream source and license without exporting pugixml")
    for path in ("facade/include", "impl/include", "parser/include"):
        shutil.rmtree(stage / path)
    (stage / "CMakeLists.txt").unlink()

    consumer = work / "scoped-pugi-consumer"
    swift = consumer / "Sources" / "SwiftSmoke"
    cpp = consumer / "Sources" / "CppSmoke"
    swift.mkdir(parents=True)
    cpp.mkdir(parents=True)
    (consumer / "Package.swift").write_text("""// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "XmlSmoke",
    dependencies: [.package(name: "Fixture", path: "../scoped-pugi-staged")],
    targets: [
        .executableTarget(name: "SwiftSmoke", dependencies: [.product(name: "XmlFacade", package: "Fixture")],
                          swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppSmoke", dependencies: [.product(name: "XmlFacade", package: "Fixture")])
    ],
    cxxLanguageStandard: .cxx17
)
""")
    (swift / "main.swift").write_text('import XmlFacade\n'
        'precondition(facade_value("<root>42</root>") == 42)\n'
        'precondition(parse_value("<root") == -1)\n')
    (cpp / "main.cpp").write_text(client)
    for mode in ("debug", "release"):
        for executable in ("SwiftSmoke", "CppSmoke"):
            subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", mode, executable],
                           env=swift_env, check=True)
    print("PASS: generated C++17 package keeps pinned pugixml private for Swift and C++ consumers", flush=True)


def verify_private_pugixml_product_reference(work, reference, upstream, swift_env):
    """A real third-party parser is compiled privately but selectable as a separate product."""
    package = work / "shared-private-pugi-export-reference"
    shutil.copytree(reference, package, ignore=shutil.ignore_patterns(".build", ".swiftpm", "Package.resolved"))
    manifest = (package / "Package.swift").read_text()
    anchor = '.library(name: "XmlFacade", targets: ["XmlFacade"])'
    assert manifest.count(anchor) == 1
    manifest = manifest.replace(anchor, anchor + ', .library(name: "PugiLeaf", targets: ["PugiLeaf"])')
    assert manifest.count('dependencies: ["PugiLeaf"]') == 2
    manifest = manifest.replace('dependencies: ["PugiLeaf"]', 'dependencies: ["PugiLeafImpl"]')
    assert manifest.count('.target(name: "PugiLeaf"') == 1
    manifest = manifest.replace('.target(name: "PugiLeaf"', '.target(name: "PugiLeafImpl"')
    anchor = '\n    ],\n    cxxLanguageStandard: .cxx17'
    assert manifest.count(anchor) == 1
    manifest = manifest.replace(anchor,
        ',\n        .target(name: "PugiLeaf", dependencies: ["PugiLeafImpl"], path: "parser-export",\n'
        '                sources: ["shim.cpp"], publicHeadersPath: "include")' + anchor)
    (package / "Package.swift").write_text(manifest)
    (package / "parser/public/module.modulemap").write_text("module PugiLeafImpl {}\n")
    exported = package / "parser-export/include"
    exported.mkdir(parents=True)
    for header in ("pugiconfig.hpp", "pugixml.hpp"):
        shutil.copyfile(upstream / "src" / header, exported / header)
    (exported / "_cmake2spm_umbrella.h").write_text(
        '#pragma once\n#include "pugiconfig.hpp"\n#include "pugixml.hpp"\n')
    (exported / "module.modulemap").write_text(
        'module PugiLeaf { requires cplusplus\n  textual header "pugiconfig.hpp"\n'
        '  textual header "pugixml.hpp"\n  header "_cmake2spm_umbrella.h"\n  export *\n}\n')
    (package / "parser-export/shim.cpp").write_text("typedef int cmake2spm_private_product_translation_unit;\n")
    for path in ("src/pugixml.cpp", "LICENSE.md"):
        assert (package / "parser" / path).read_bytes() == (upstream / path).read_bytes()
    cases = {
        "root-only": (["XmlFacade"],
            'import XmlFacade\n#if canImport(PugiLeaf)\n#error("Private parser escaped")\n#endif\n'
            'precondition(facade_value("<root><value>40</value><other/></root>") == 42)\n',
            '#include <xmlfacade/XmlFacade.hpp>\n'
            '#if __has_include(<pugixml.hpp>) || __has_include(<pugiconfig.hpp>)\n#error private headers escaped\n#endif\n'
            'int main() { return facade_value("<root><value>40</value><other/></root>") != 42; }\n'),
        "parser-only": (["PugiLeaf"],
            'import PugiLeaf\nlet node = pugi.xml_node()\nprecondition(node.empty())\n',
            '#include <pugixml.hpp>\nint main() { pugi::xml_document d; '
            'return !d.load_string("<root>42</root>") || d.child("root").text().as_int() != 42; }\n'),
        "combined": (["XmlFacade", "PugiLeaf"],
            'import XmlFacade\nimport PugiLeaf\nlet node = pugi.xml_node()\n'
            'precondition(node.empty() && facade_value("<root><value>40</value><other/></root>") == 42)\n',
            '#include <xmlfacade/XmlFacade.hpp>\n#include <pugixml.hpp>\nint main() { pugi::xml_document d; '
            'return !d.load_string("<root>42</root>") || d.child("root").text().as_int() != 42 || '
            'facade_value("<root><value>40</value><other/></root>") != 42; }\n'),
    }
    for label, (products, swift_text, native_text) in cases.items():
        consumer = work / ("private-pugi-export-consumer-" + label)
        (consumer / "Sources/SwiftSmoke").mkdir(parents=True)
        (consumer / "Sources/CppSmoke").mkdir(parents=True)
        dependencies = ", ".join(f'.product(name: "{name}", package: "Fixture")' for name in products)
        (consumer / "Package.swift").write_text(
            '// swift-tools-version: 5.9\nimport PackageDescription\n'
            f'let package = Package(name: "Smoke", dependencies: [.package(name: "Fixture", path: "../{package.name}")],\n'
            f'    targets: [.executableTarget(name: "SwiftSmoke", dependencies: [{dependencies}], swiftSettings: [.interoperabilityMode(.Cxx)]),\n'
            f'              .executableTarget(name: "CppSmoke", dependencies: [{dependencies}])], cxxLanguageStandard: .cxx17)\n')
        (consumer / "Sources/SwiftSmoke/main.swift").write_text(swift_text)
        (consumer / "Sources/CppSmoke/main.cpp").write_text(native_text)
    graph = json.loads(subprocess.check_output(
        ["swift", "package", "--package-path", str(package), "dump-package"], text=True, env=swift_env))
    assert {node["name"]: [dep["byName"][0] for dep in node["dependencies"]] for node in graph["targets"]} == {
        "XmlFacade": ["XmlValue", "XmlCount"], "XmlValue": ["PugiLeafImpl"], "XmlCount": ["PugiLeafImpl"],
        "PugiLeafImpl": [], "PugiLeaf": ["PugiLeafImpl"]}
    assert {product["name"]: product["targets"] for product in graph["products"]} == {
        "XmlFacade": ["XmlFacade"], "PugiLeaf": ["PugiLeaf"]}
    for label in cases:
        for mode in ("debug", "release"):
            for executable in ("SwiftSmoke", "CppSmoke"):
                subprocess.run(["swift", "run", "--package-path", str(work / ("private-pugi-export-consumer-" + label)),
                                "-c", mode, executable], env=swift_env, check=True)
    print("PASS: pinned pugixml PRIVATE implementation is independently selectable in a reference package", flush=True)


def verify_generated_private_pugixml_products(work, project, upstream, converter, swift_env):
    """Convert the actual CMake source graph and run independent product consumers."""
    private = "SwiftPMPrivateHeaders/PugiLeaf"
    implementation = "PugiLeaf_cmake2spm_impl"
    blocker = work / "private-pugi-product-no-cmake"
    blocker.mkdir()
    (blocker / "cmake").write_text("#!/bin/sh\nexit 99\n")
    (blocker / "cmake").chmod(0o755)
    env = {**swift_env, "PATH": str(blocker) + os.pathsep + swift_env["PATH"]}
    for case, targets in (("selected", ["XmlFacade", "PugiLeaf"]), ("automatic", [])):
        stage = work / ("private-pugi-product-" + case)
        command = [converter, str(project), *targets, "--export-dependency-headers",
                   "--narrow-target-path", "-DBUILD_NATIVE=OFF"]
        preview = subprocess.check_output([*command, "--print-manifest"])
        subprocess.run([*command, "--stage-dir", str(stage)], check=True)
        manifest = (stage / "Package.swift").read_text()
        assert preview == manifest.encode()
        assert manifest.count('"src/pugixml.cpp"') == 1
        assert manifest.count('.linkedLibrary("m")') == int(sys.platform.startswith("linux"))
        # A single implementation owns the CMake-resolved math link. The facade
        # and its owners must not repeat it after renaming the implementation.
        for block in manifest.split("        .target(\n")[1:]:
            expected = f'name: "{implementation}"' in block and sys.platform.startswith("linux")
            assert ('.linkedLibrary("m")' in block) == expected, block
        assert (stage / "parser/SwiftPMHeaders/PugiLeaf/module.modulemap").read_text() == f"module {implementation} {{}}\n"
        exported = stage / "SwiftPMPrivateProducts/PugiLeaf"
        assert "requires cplusplus" in (exported / "include/module.modulemap").read_text()
        assert (exported / "shim.cpp").is_file()
        for path in ("src/pugixml.cpp", "LICENSE.md"):
            assert (stage / "parser" / path).read_bytes() == (upstream / path).read_bytes()
        for header in ("pugixml.hpp", "pugiconfig.hpp"):
            for leaf in (exported / "include", *[stage / owner / private for owner in ("value", "count", "parser")]):
                assert (leaf / header).read_bytes() == (upstream / "src" / header).read_bytes()
        assert not (stage / "facade" / private).exists()
        graph = json.loads(subprocess.check_output(
            ["swift", "package", "--package-path", str(stage), "dump-package"], text=True, env=env))
        assert {node["name"]: [dep["byName"][0] for dep in node["dependencies"]] for node in graph["targets"]} == {
            "XmlFacade": ["XmlValue", "XmlCount"], "XmlValue": [implementation], "XmlCount": [implementation],
            implementation: [], "PugiLeaf": [implementation]}
        expected = {name: [name] for name in ("XmlFacade", "PugiLeaf")}
        if case == "automatic":
            expected.update({name: [name] for name in ("XmlValue", "XmlCount")})
        assert {product["name"]: product["targets"] for product in graph["products"]} == expected
        for part in ("value", "count", "parser", "facade"):
            shutil.rmtree(stage / part / "include")
        (stage / "CMakeLists.txt").unlink()
        for label in ("root-only", "parser-only", "combined"):
            consumer = work / ("private-pugi-product-consumer-" + case + "-" + label)
            reference = work / ("private-pugi-export-consumer-" + label)
            shutil.copytree(reference, consumer, ignore=shutil.ignore_patterns(".build", ".swiftpm", "Package.resolved"))
            package = consumer / "Package.swift"
            package.write_text(package.read_text().replace("../shared-private-pugi-export-reference", f"../{stage.name}"))
            for mode in ("debug", "release"):
                for executable in ("SwiftSmoke", "CppSmoke"):
                    subprocess.run(["swift", "run", "--package-path", str(consumer),
                                    "-c", mode, executable], env=env, check=True)
        print(f"PASS: {case} generated private pugixml product preserves native math and private headers", flush=True)


def verify_shared_private_pugixml_reference(work, upstream, converter, swift_env):
    """Prove that two C++ implementation owners can share one private pugixml target."""
    project = work / "shared-private-pugi-native"
    reference = work / "shared-private-pugi-reference"

    def write(base, path, text):
        destination = base / path
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_text(text)

    def copy(base, path, source):
        destination = base / path
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, destination)

    cmake = """cmake_minimum_required(VERSION 4.5)
project(SharedPugi LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_library(PugiLeaf STATIC parser/src/pugixml.cpp)
target_include_directories(PugiLeaf PUBLIC parser/include)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(PugiLeaf PRIVATE m)
endif()
add_library(XmlValue STATIC value/src/XmlValue.cpp)
target_include_directories(XmlValue PUBLIC value/include)
target_link_libraries(XmlValue PRIVATE PugiLeaf)
add_library(XmlCount STATIC count/src/XmlCount.cpp)
target_include_directories(XmlCount PUBLIC count/include)
target_link_libraries(XmlCount PRIVATE PugiLeaf)
add_library(XmlFacade STATIC facade/src/XmlFacade.cpp)
target_include_directories(XmlFacade PUBLIC facade/include)
target_link_libraries(XmlFacade PUBLIC XmlValue XmlCount)
option(BUILD_NATIVE "Build the native CMake smoke executable" ON)
if(BUILD_NATIVE)
    add_executable(Native Native.cpp)
    target_link_libraries(Native PRIVATE XmlFacade)
endif()
"""
    write(project, "CMakeLists.txt", cmake)
    guard = ('#if __has_include(<pugixml.hpp>) || __has_include(<pugiconfig.hpp>)\n'
             '#error pugixml headers escaped their private owners\n#endif\n')
    headers = {
        "value": ("XmlValue", "xmlvalue/XmlValue.hpp",
                  "#pragma once\nint parse_value(const char *xml);\n"),
        "count": ("XmlCount", "xmlcount/XmlCount.hpp",
                  "#pragma once\nint parse_count(const char *xml);\n"),
        "facade": ("XmlFacade", "xmlfacade/XmlFacade.hpp",
                   "#pragma once\n#include <xmlvalue/XmlValue.hpp>\n#include <xmlcount/XmlCount.hpp>\n"
                   "int facade_value(const char *xml);\n"),
    }
    sources = {
        "value/src/XmlValue.cpp": (
            "#include <xmlvalue/XmlValue.hpp>\n#include <pugixml.hpp>\n"
            "int parse_value(const char *xml) { pugi::xml_document doc; "
            'return doc.load_string(xml) ? doc.child("root").child("value").text().as_int() : -1; }\n'),
        "count/src/XmlCount.cpp": (
            "#include <xmlcount/XmlCount.hpp>\n#include <pugixml.hpp>\n"
            "int parse_count(const char *xml) { pugi::xml_document doc; "
            'if (!doc.load_string(xml)) return -1; int count = 0; '
            'for (auto child : doc.child("root").children()) { (void)child; ++count; } return count; }\n'),
        "facade/src/XmlFacade.cpp": ("#include <xmlfacade/XmlFacade.hpp>\n" + guard +
            "int facade_value(const char *xml) { return parse_value(xml) + parse_count(xml); }\n"),
    }
    xml = '<root><value>40</value><other/></root>'
    client = ("#include <xmlfacade/XmlFacade.hpp>\n" + guard +
              f'int main() {{ const char *xml = "{xml}"; return '
              'facade_value(xml) == 42 && parse_value(xml) == 40 && parse_count(xml) == 2 ? 0 : 1; }\n')
    write(project, "Native.cpp", client)
    for directory, (module, path, content) in headers.items():
        write(project, f"{directory}/include/{path}", content)
        write(reference, f"{directory}/public/{path}", content)
        write(reference, f"{directory}/public/module.modulemap",
              f'module {module} {{ requires cplusplus\nheader "{path}"\nexport *\n}}\n')
    for path, content in sources.items():
        write(project, path, content)
        write(reference, path, content)
    for tree in (project, reference):
        copy(tree, "parser/src/pugixml.cpp", upstream / "src/pugixml.cpp")
        copy(tree, "parser/LICENSE.md", upstream / "LICENSE.md")
    for header in ("pugixml.hpp", "pugiconfig.hpp"):
        copy(project, f"parser/include/{header}", upstream / "src" / header)
        for owner in ("value", "count", "parser"):
            copy(reference, f"{owner}/private/{header}", upstream / "src" / header)
    write(reference, "parser/public/module.modulemap", "module PugiLeaf {}\n")

    build = work / "shared-private-pugi-build"
    subprocess.run(["cmake", "-S", str(project), "-B", str(build), "-G", "Ninja"], check=True)
    subprocess.run(["cmake", "--build", str(build), "--target", "Native"], check=True)
    subprocess.run([str(build / "Native")], check=True)

    math_link = ', linkerSettings: [.linkedLibrary("m")]' if sys.platform.startswith("linux") else ""
    manifest = """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "SharedPugi",
    products: [.library(name: "XmlFacade", targets: ["XmlFacade"])],
    targets: [
        .target(name: "XmlFacade", dependencies: ["XmlValue", "XmlCount"], path: "facade",
                sources: ["src/XmlFacade.cpp"], publicHeadersPath: "public"),
        .target(name: "XmlValue", dependencies: ["PugiLeaf"], path: "value",
                sources: ["src/XmlValue.cpp"], publicHeadersPath: "public", cxxSettings: [.headerSearchPath("private")]),
        .target(name: "XmlCount", dependencies: ["PugiLeaf"], path: "count",
                sources: ["src/XmlCount.cpp"], publicHeadersPath: "public", cxxSettings: [.headerSearchPath("private")]),
        .target(name: "PugiLeaf", path: "parser", sources: ["src/pugixml.cpp"],
                publicHeadersPath: "public", cxxSettings: [.headerSearchPath("private")]MATH_LINK)
    ],
    cxxLanguageStandard: .cxx17
)
"""
    write(reference, "Package.swift", manifest.replace("MATH_LINK", math_link))
    consumer = work / "shared-private-pugi-consumer"
    write(consumer, "Package.swift", """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "XmlSmoke",
    dependencies: [.package(name: "Fixture", path: "../shared-private-pugi-reference")],
    targets: [
        .executableTarget(name: "SwiftSmoke", dependencies: [.product(name: "XmlFacade", package: "Fixture")],
                          swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppSmoke", dependencies: [.product(name: "XmlFacade", package: "Fixture")])
    ],
    cxxLanguageStandard: .cxx17
)
""")
    write(consumer, "Sources/SwiftSmoke/main.swift",
          'import XmlFacade\n' + f'let xml = "{xml}"\n'
          'precondition(facade_value(xml) == 42)\n'
          'precondition(parse_value(xml) == 40 && parse_count(xml) == 2)\n')
    write(consumer, "Sources/CppSmoke/main.cpp", client)
    for mode in ("debug", "release"):
        for executable in ("SwiftSmoke", "CppSmoke"):
            subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", mode, executable],
                           env=swift_env, check=True)
    for tree in (project, reference):
        for path in ("src/pugixml.cpp", "LICENSE.md"):
            if (tree / "parser" / path).read_bytes() != (upstream / path).read_bytes():
                raise RuntimeError("Private shared fixture changed upstream pugixml")
    print("PASS: shared private pinned pugixml works in a C++17 reference package", flush=True)
    verify_private_pugixml_product_reference(work, reference, upstream, swift_env)

    stage = work / "shared-private-pugi-staged"
    command = [converter, str(project), "XmlFacade", "--headers", "facade/include",
               "--export-dependency-headers", "--narrow-target-path"]
    preview = subprocess.check_output([*command, "--print-manifest"])
    subprocess.run([*command, "--stage-dir", str(stage)], check=True)
    generated = (stage / "Package.swift").read_text()
    private = "SwiftPMPrivateHeaders/PugiLeaf"
    if ('.linkedLibrary("m")' in generated) != sys.platform.startswith("linux"):
        raise RuntimeError(f"Generated math library settings differ from CMake:\n{generated}")
    if (preview != generated.encode() or generated.count('.library(name:') != 1
            or '.library(name: "XmlFacade"' not in generated
            or generated.count('name: "PugiLeaf"') != 1
            or 'cxxLanguageStandard: .cxx17' not in generated
            or 'cSettings:' in generated or 'cxxSettings:' not in generated
            or generated.count(f'.headerSearchPath("{private}")') != 3
            or (stage / "facade" / private).exists()):
        raise RuntimeError(f"Unexpected shared private pugixml package:\n{generated}")
    for owner in ("value", "count", "parser"):
        for header in ("pugixml.hpp", "pugiconfig.hpp"):
            if (stage / owner / private / header).read_bytes() != (upstream / "src" / header).read_bytes():
                raise RuntimeError(f"Staged private pugixml header for {owner} differs from upstream")
    if (stage / "parser/SwiftPMHeaders/PugiLeaf/module.modulemap").read_text() != "module PugiLeaf {}\n":
        raise RuntimeError("Shared private pugixml headers must not be exported")
    for path in ("src/pugixml.cpp", "LICENSE.md"):
        if (stage / "parser" / path).read_bytes() != (upstream / path).read_bytes():
            raise RuntimeError("Staged private shared fixture changed upstream pugixml")
    for directory in ("facade", "value", "count", "parser"):
        shutil.rmtree(stage / directory / "include")
    (stage / "CMakeLists.txt").unlink()
    generated_consumer = work / "shared-private-pugi-generated-consumer"
    write(generated_consumer, "Package.swift", (consumer / "Package.swift").read_text().replace(
        "../shared-private-pugi-reference", "../shared-private-pugi-staged"))
    for path in ("Sources/SwiftSmoke/main.swift", "Sources/CppSmoke/main.cpp"):
        write(generated_consumer, path, (consumer / path).read_text())
    for mode in ("debug", "release"):
        for executable in ("SwiftSmoke", "CppSmoke"):
            subprocess.run(["swift", "run", "--package-path", str(generated_consumer), "-c", mode, executable],
                           env=swift_env, check=True)
    print("PASS: generated C++17 package isolates shared private pinned pugixml headers", flush=True)
    verify_generated_private_pugixml_products(work, project, upstream, converter, swift_env)


def make_nested_private_products_reference(work, reference, upstream, variant, modules):
    """Build a hand-written reference package, preserving its one implementation per source."""
    package = work / ("nested-private-products-reference-" + variant)
    shutil.copytree(reference, package, ignore=shutil.ignore_patterns(".build", ".swiftpm", "Package.resolved"))
    manifest = (package / "Package.swift").read_text()
    products = ["Root", *modules]
    if variant == "all":
        products.append("Mid")
    anchor = '.library(name: "Root", targets: ["Root"])'
    assert manifest.count(anchor) == 1
    manifest = manifest.replace(anchor, ', '.join(f'.library(name: "{name}", targets: ["{name}"])' for name in products))
    graph = {"Root": ["Mid"], "Mid": ["Decoder"], "Decoder": ["Pugi"], "Pugi": []}
    extra = []
    for module in modules:
        implementation = module + "Impl"
        anchor = f'.target(name: "{module}"'
        assert manifest.count(anchor) == 1
        manifest = manifest.replace(anchor, f'.target(name: "{implementation}"')
        anchor = f'dependencies: ["{module}"]'
        assert manifest.count(anchor) == 1
        manifest = manifest.replace(anchor, f'dependencies: ["{implementation}"]')
        graph = {(implementation if name == module else name):
                 [implementation if dep == module else dep for dep in deps] for name, deps in graph.items()}
        graph[module] = [implementation]
        (package / module.lower() / "public/module.modulemap").write_text(f"module {implementation} {{}}\n")
        facade = package / (module.lower() + "-export")
        public = facade / "include"
        public.mkdir(parents=True)
        if module == "Decoder":
            header = public / "decoder/Decoder.hpp"
            header.parent.mkdir()
            shutil.copyfile(reference / "decoder/private/decoder/Decoder.hpp", header)
            (public / "module.modulemap").write_text('module Decoder { requires cplusplus\n  header "decoder/Decoder.hpp"\n  export *\n}\n')
        else:
            for header in ("pugixml.hpp", "pugiconfig.hpp"):
                shutil.copyfile(upstream / "src" / header, public / header)
            (public / "_cmake2spm_umbrella.h").write_text('#pragma once\n#include "pugiconfig.hpp"\n#include "pugixml.hpp"\n')
            (public / "module.modulemap").write_text('module Pugi { requires cplusplus\n  textual header "pugiconfig.hpp"\n  textual header "pugixml.hpp"\n  header "_cmake2spm_umbrella.h"\n  export *\n}\n')
        (facade / "shim.cpp").write_text("typedef int cmake2spm_private_product_translation_unit;\n")
        extra.append(f'        .target(name: "{module}", dependencies: ["{implementation}"], path: "{facade.name}", sources: ["shim.cpp"], publicHeadersPath: "include")')
    anchor = '\n    ],\n    cxxLanguageStandard: .cxx20'
    assert manifest.count(anchor) == 1
    (package / "Package.swift").write_text(manifest.replace(anchor, ',\n' + ',\n'.join(extra) + anchor))
    assert (package / "pugi/src/pugixml.cpp").read_bytes() == (upstream / "src/pugixml.cpp").read_bytes()
    assert (package / "pugi/LICENSE.md").read_bytes() == (upstream / "LICENSE.md").read_bytes()
    return package, graph, products


def verify_nested_private_products_clients(work, package, graph, products, variant, label_prefix, env):
    """Consume actual or reference package independently without CMake."""
    dump = json.loads(subprocess.check_output(["swift", "package", "--package-path", str(package), "dump-package"], text=True, env=env))
    assert {node["name"]: [dep["byName"][0] for dep in node["dependencies"]] for node in dump["targets"]} == graph
    assert {product["name"]: product["targets"] for product in dump["products"]} == {name: [name] for name in products}
    cases = [("root", ["Root"]), ("decoder", ["Decoder"]), ("combined", ["Root", "Decoder"])]
    if variant == "all": cases += [("pugi", ["Pugi"]), ("all", ["Root", "Decoder", "Pugi"])]
    for label, selected in cases:
        consumer = work / ("nested-private-products-consumer-" + label_prefix + "-" + variant + "-" + label)
        (consumer / "Sources/SwiftSmoke").mkdir(parents=True)
        (consumer / "Sources/CppSmoke").mkdir(parents=True)
        deps = ', '.join(f'.product(name: "{name}", package: "Fixture")' for name in selected)
        (consumer / "Package.swift").write_text(
            '// swift-tools-version: 5.9\nimport PackageDescription\n'
            f'let package = Package(name: "Smoke", dependencies: [.package(name: "Fixture", path: "../{package.name}")],\n'
            f'    targets: [.executableTarget(name: "SwiftSmoke", dependencies: [{deps}], swiftSettings: [.interoperabilityMode(.Cxx)]),\n'
            f'              .executableTarget(name: "CppSmoke", dependencies: [{deps}])], cxxLanguageStandard: .cxx20)\n')
        swift = ''.join(f'import {name}\n' for name in selected)
        native = ''
        predicates = []
        if "Root" in selected:
            swift += 'precondition(root_answer() == 42)\n'
            native += '#include <root/Root.hpp>\n'; predicates.append('root_answer() == 42')
        if "Decoder" in selected:
            swift += 'precondition(decode_offset() == 2)\n'
            native += '#include <decoder/Decoder.hpp>\n'; predicates.append('decode_offset() == 2')
        else:
            swift += '#if canImport(Decoder)\n#error("Private Decoder facade escaped")\n#endif\n'
            native += '#if __has_include(<decoder/Decoder.hpp>)\n#error private decoder headers escaped\n#endif\n'
        if "Pugi" in selected:
            swift += 'let node = pugi.xml_node()\nprecondition(node.empty())\n'
            native += '#include <pugixml.hpp>\n'; predicates.append('pugi::xml_node().empty()')
        else:
            if variant == "all":
                swift += '#if canImport(Pugi)\n#error("Private Pugi facade escaped")\n#endif\n'
            native += '#if __has_include(<pugixml.hpp>) || __has_include(<pugiconfig.hpp>)\n#error private parser headers escaped\n#endif\n'
            swift += '#if CHECK_PRIVATE_PUGI_API\n#if canImport(Pugi)\nimport Pugi\n#endif\nlet forbidden = pugi.xml_node()\n#endif\n'
        native += 'int main() { return ' + ' && '.join(f'({predicate})' for predicate in predicates) + ' ? 0 : 1; }\n'
        (consumer / "Sources/SwiftSmoke/main.swift").write_text(swift)
        (consumer / "Sources/CppSmoke/main.cpp").write_text(native)
        for mode in ("debug", "release"):
            for executable in ("SwiftSmoke", "CppSmoke"):
                subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", mode, executable], env=env, check=True)
        if "Pugi" not in selected:
            rejected = subprocess.run(["swift", "build", "--package-path", str(consumer), "--target", "SwiftSmoke", "-Xswiftc", "-DCHECK_PRIVATE_PUGI_API"], env=env, capture_output=True, text=True)
            assert rejected.returncode != 0 and "cannot find 'pugi' in scope" in rejected.stdout + rejected.stderr, rejected.stdout + rejected.stderr


def verify_selected_nested_private_pugi_reference(work, reference, upstream, swift_env):
    """Expose nested PRIVATE source implementations only through selected facades."""
    blocker = work / "nested-products-no-cmake"
    blocker.mkdir()
    (blocker / "cmake").write_text("#!/bin/sh\nexit 99\n")
    (blocker / "cmake").chmod(0o755)
    env = {**swift_env, "PATH": str(blocker) + os.pathsep + swift_env["PATH"]}
    for variant, modules in (("decoder", ["Decoder"]), ("all", ["Decoder", "Pugi"])):
        package, graph, products = make_nested_private_products_reference(work, reference, upstream, variant, modules)
        verify_nested_private_products_clients(work, package, graph, products, variant, "reference", env)
        print(f"PASS: nested PRIVATE pugixml source products are independently selectable in the {variant} reference package", flush=True)


def verify_nested_private_pugixml_reference(work, upstream, converter, swift_env):
    """Verify a C++20 public facade with an implementation-private parser and its private OSS library."""
    project = work / "nested-private-pugi-native"
    reference = work / "nested-private-pugi-reference"

    def write(base, path, content):
        dst = base / path
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_text(content)

    def copy(base, path, src):
        dst = base / path
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, dst)

    cmake = """cmake_minimum_required(VERSION 4.5)
project(NestedPugi LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_library(Pugi STATIC pugi/src/pugixml.cpp)
target_include_directories(Pugi PUBLIC pugi/include)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(Pugi PRIVATE m)
endif()
add_library(Decoder STATIC decoder/src/Decoder.cpp)
target_include_directories(Decoder PUBLIC decoder/include)
target_link_libraries(Decoder PRIVATE Pugi)
add_library(Mid STATIC mid/src/Mid.cpp)
target_include_directories(Mid PUBLIC mid/include)
target_link_libraries(Mid PRIVATE Decoder)
add_library(Root STATIC root/src/Root.cpp)
target_include_directories(Root PUBLIC root/include)
target_link_libraries(Root PUBLIC Mid)
option(BUILD_NATIVE "Build independent native client" ON)
if(BUILD_NATIVE)
    add_executable(Native Native.cpp)
    target_link_libraries(Native PRIVATE Root)
endif()
"""
    def guard(*headers):
        return ''.join(f'#if __has_include(<{h}>)\n#error PRIVATE header escaped: {h}\n#endif\n' for h in headers)

    pugi = ("pugixml.hpp", "pugiconfig.hpp")
    decoder = "decoder/Decoder.hpp"
    headers = {
        "root": ("Root", "root/Root.hpp",
                 "#pragma once\n#include <mid/Mid.hpp>\nint root_answer();\n"),
        "mid": ("Mid", "mid/Mid.hpp",
                "#pragma once\n#include <span>\nint mid_sum(std::span<const int> xs);\n"),
        "decoder": ("Decoder", decoder, "#pragma once\nint decode_offset();\n"),
    }
    sources = {
        "root/src/Root.cpp": (
            "#include <root/Root.hpp>\n" + guard(decoder, *pugi) +
            "int root_answer() { int xs[]{40}; return mid_sum(xs); }\n"),
        "mid/src/Mid.cpp": (
            "#include <mid/Mid.hpp>\n#include <decoder/Decoder.hpp>\n" + guard(*pugi) +
            "int mid_sum(std::span<const int> xs) { return xs.front() + decode_offset(); }\n"),
        "decoder/src/Decoder.cpp": (
            "#include <decoder/Decoder.hpp>\n#include <pugixml.hpp>\n"
            'int decode_offset() { pugi::xml_document doc; '
            'return doc.load_string("<root><offset>2</offset></root>") ? '
            'doc.child("root").child("offset").text().as_int() : -1; }\n'),
    }
    client = ("#include <root/Root.hpp>\n" + guard(decoder, *pugi) +
              "int main() { int xs[]{40}; return root_answer() == 42 && mid_sum(xs) == 42 ? 0 : 1; }\n")
    write(project, "CMakeLists.txt", cmake)
    write(project, "Native.cpp", client)
    for path, contents in sources.items():
        write(project, path, contents)
        write(reference, path, contents)
    for directory, (module, path, contents) in headers.items():
        write(project, f"{directory}/include/{path}", contents)
        if directory == "decoder":
            for owner in ("mid", "decoder"):
                write(reference, f"{owner}/private/{path}", contents)
            write(reference, f"{directory}/public/module.modulemap", f"module {module} {{}}\n")
        else:
            write(reference, f"{directory}/public/{path}", contents)
            write(reference, f"{directory}/public/module.modulemap",
                  f'module {module} {{ requires cplusplus\nheader "{path}"\nexport *\n}}\n')
    for tree in (project, reference):
        copy(tree, "pugi/src/pugixml.cpp", upstream / "src/pugixml.cpp")
        copy(tree, "pugi/LICENSE.md", upstream / "LICENSE.md")
    for header in pugi:
        copy(project, f"pugi/include/{header}", upstream / "src" / header)
        for owner in ("decoder", "pugi"):
            copy(reference, f"{owner}/private/{header}", upstream / "src" / header)
    write(reference, "pugi/public/module.modulemap", "module Pugi {}\n")
    math_link = ', linkerSettings: [.linkedLibrary("m")]' if sys.platform.startswith("linux") else ""
    manifest = """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "NestedPugi",
    products: [.library(name: "Root", targets: ["Root"])],
    targets: [
        .target(name: "Root", dependencies: ["Mid"], path: "root",
                sources: ["src/Root.cpp"], publicHeadersPath: "public"),
        .target(name: "Mid", dependencies: ["Decoder"], path: "mid",
                sources: ["src/Mid.cpp"], publicHeadersPath: "public",
                cxxSettings: [.headerSearchPath("private")]),
        .target(name: "Decoder", dependencies: ["Pugi"], path: "decoder",
                sources: ["src/Decoder.cpp"], publicHeadersPath: "public",
                cxxSettings: [.headerSearchPath("private")]),
        .target(name: "Pugi", path: "pugi", sources: ["src/pugixml.cpp"],
                publicHeadersPath: "public", cxxSettings: [.headerSearchPath("private")]MATH_LINK)
    ],
    cxxLanguageStandard: .cxx20
)
"""
    write(reference, "Package.swift", manifest.replace("MATH_LINK", math_link))
    consumer = work / "nested-private-pugi-consumer"
    write(consumer, "Package.swift", """// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "XmlSmoke",
    dependencies: [.package(name: "Fixture", path: "../nested-private-pugi-reference")],
    targets: [
        .executableTarget(name: "SwiftSmoke", dependencies: [.product(name: "Root", package: "Fixture")],
                          swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CppSmoke", dependencies: [.product(name: "Root", package: "Fixture")])
    ],
    cxxLanguageStandard: .cxx20
)
""")
    write(consumer, "Sources/SwiftSmoke/main.swift", "import Root\nprecondition(root_answer() == 42)\n")
    write(consumer, "Sources/CppSmoke/main.cpp", client)

    build = work / "nested-private-pugi-build"
    write(build, ".cmake/api/v1/query/codemodel-v2", "")
    subprocess.run(["cmake", "-S", str(project), "-B", str(build), "-G", "Ninja"], check=True)
    subprocess.run(["cmake", "--build", str(build), "--target", "Native"], check=True)
    subprocess.run([str(build / "Native")], check=True)
    reply = build / ".cmake/api/v1/reply"
    (index_path,) = reply.glob("index-*.json")
    index = json.loads(index_path.read_text())
    codemodel = json.loads((reply / index["reply"]["codemodel-v2"]["jsonFile"]).read_text())
    (configuration,) = codemodel["configurations"]
    targets = {ref["name"]: json.loads((reply / ref["jsonFile"]).read_text()) for ref in configuration["targets"]}
    expected = {
        "Root": {"root/include", "mid/include"},
        "Native": {"root/include", "mid/include"},
        "Mid": {"mid/include", "decoder/include"},
        "Decoder": {"decoder/include", "pugi/include"},
        "Pugi": {"pugi/include"},
    }
    for name, paths in expected.items():
        (group,) = targets[name]["compileGroups"]
        includes = {Path(inc["path"]).relative_to(project).as_posix() for inc in group["includes"]}
        assert includes == paths, (name, includes)
    fragments = [link["fragment"] for link in targets["Native"]["link"]["commandFragments"]]
    for archive in ("libRoot.a", "libMid.a", "libDecoder.a", "libPugi.a"):
        assert any(archive in fragment for fragment in fragments), fragments
    for mode in ("debug", "release"):
        for executable in ("SwiftSmoke", "CppSmoke"):
            subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", mode, executable],
                           env=swift_env, check=True)
    for tree in (project, reference):
        for path in ("src/pugixml.cpp", "LICENSE.md"):
            assert (tree / "pugi" / path).read_bytes() == (upstream / path).read_bytes()
    for header in pugi:
        assert (project / "pugi/include" / header).read_bytes() == (upstream / "src" / header).read_bytes()
        for owner in ("decoder", "pugi"):
            assert (reference / owner / "private" / header).read_bytes() == (upstream / "src" / header).read_bytes()
    print("PASS: nested PRIVATE pinned pugixml works in a C++20 reference package without exposing headers", flush=True)
    verify_selected_nested_private_pugi_reference(work, reference, upstream, swift_env)

    command = [str(converter), str(project), "Root", "--headers", "root/include",
               "--export-dependency-headers", "--narrow-target-path"]
    stage = work / "nested-private-pugi-staged"
    preview = subprocess.check_output([*command, "--print-manifest"])
    subprocess.run([*command, "--stage-dir", str(stage)], check=True)
    generated = (stage / "Package.swift").read_text()
    assert preview == generated.encode() and generated.count('.library(name:') == 1, generated
    assert '.library(name: "Root"' in generated and 'cxxLanguageStandard: .cxx20' in generated, generated
    assert 'cSettings:' not in generated and 'cxxSettings:' in generated, generated
    assert ('.linkedLibrary("m")' in generated) == sys.platform.startswith("linux"), generated
    for name in ("Root", "Mid", "Decoder", "Pugi"):
        assert generated.count(f'            name: "{name}",\n') == 1, generated
    for module in ("Decoder", "Pugi"):
        assert generated.count(f'.headerSearchPath("SwiftPMPrivateHeaders/{module}")') == 2, generated
        assert (stage / module.lower() / "SwiftPMHeaders" / module / "module.modulemap").read_text() == f"module {module} {{}}\n"
    assert not (stage / "root/SwiftPMPrivateHeaders").exists()
    for owner, expected in (("mid", {"Decoder"}), ("decoder", {"Decoder", "Pugi"}), ("pugi", {"Pugi"})):
        scoped = stage / owner / "SwiftPMPrivateHeaders"
        assert {path.name for path in scoped.iterdir()} == expected
        if "Decoder" in expected:
            assert (scoped / "Decoder" / decoder).read_bytes() == (project / "decoder/include" / decoder).read_bytes()
        if "Pugi" in expected:
            for header in pugi:
                assert (scoped / "Pugi" / header).read_bytes() == (upstream / "src" / header).read_bytes()
    for path, contents in sources.items():
        assert (project / path).read_text() == (stage / path).read_text() == contents
    for path in ("src/pugixml.cpp", "LICENSE.md"):
        assert (stage / "pugi" / path).read_bytes() == (upstream / path).read_bytes()
    for directory in ("root", "mid", "decoder", "pugi"):
        shutil.rmtree(stage / directory / "include")
    (stage / "CMakeLists.txt").unlink()
    assert not (project / "Package.swift").exists()

    generated_consumer = work / "nested-private-pugi-generated-consumer"
    write(generated_consumer, "Package.swift", (consumer / "Package.swift").read_text().replace(
        "../nested-private-pugi-reference", "../nested-private-pugi-staged"))
    for path in ("Sources/SwiftSmoke/main.swift", "Sources/CppSmoke/main.cpp"):
        write(generated_consumer, path, (consumer / path).read_text())
    denied = work / "nested-private-pugi-no-cmake" / "cmake"
    denied.parent.mkdir()
    denied.write_text("#!/bin/sh\nexit 99\n")
    denied.chmod(0o755)
    env = {**swift_env, "PATH": str(denied.parent) + os.pathsep + swift_env["PATH"]}
    package = json.loads(subprocess.check_output(
        ["swift", "package", "--package-path", str(stage), "dump-package"], env=env, text=True))
    graph = {target["name"]: [dep["byName"][0] for dep in target["dependencies"]]
             for target in package["targets"]}
    assert graph == {"Root": ["Mid"], "Mid": ["Decoder"], "Decoder": ["Pugi"], "Pugi": []}, graph
    assert [(product["name"], product["targets"]) for product in package["products"]] == [
        ("Root", ["Root"])], package["products"]
    assert not package["dependencies"], package["dependencies"]
    for mode in ("debug", "release"):
        for executable in ("SwiftSmoke", "CppSmoke"):
            subprocess.run(["swift", "run", "--package-path", str(generated_consumer), "-c", mode, executable],
                           env=env, check=True)
    for variant, names, modules in (("decoder", ["Root", "Decoder"], ["Decoder"]),
                                     ("all", [], ["Decoder", "Pugi"])):
        package = work / ("nested-private-products-generated-" + variant)
        selected_command = [str(converter), str(project), *names, "-DBUILD_NATIVE=OFF"]
        preview = subprocess.check_output([*selected_command, "--print-manifest"])
        assert preview == subprocess.check_output([*selected_command, "--narrow-target-path", "--print-manifest"])
        assert preview == subprocess.check_output([*selected_command, "--narrow-target-path", "--export-dependency-headers", "--print-manifest"])
        subprocess.run([*selected_command, "--stage-dir", str(package)], check=True)
        manifest = (package / "Package.swift").read_text()
        assert preview == manifest.encode(), manifest
        assert manifest.count('sources: ["src/Decoder.cpp"]') == 1, manifest
        assert manifest.count('sources: ["src/pugixml.cpp"]') == 1, manifest
        assert manifest.count('.linkedLibrary("m")') == int(sys.platform.startswith("linux")), manifest
        products = ["Root", "Decoder"] if variant == "decoder" else ["Root", "Mid", "Decoder", "Pugi"]
        graph = {"Root": ["Mid"], "Mid": ["Decoder_cmake2spm_impl"], "Decoder": ["Decoder_cmake2spm_impl"],
                 "Decoder_cmake2spm_impl": ["Pugi"], "Pugi": []}
        if variant == "all":
            graph["Decoder_cmake2spm_impl"] = ["Pugi_cmake2spm_impl"]
            graph["Pugi_cmake2spm_impl"] = []
            graph["Pugi"] = ["Pugi_cmake2spm_impl"]
        for module in modules:
            implementation = module + "_cmake2spm_impl"
            assert (package / module.lower() / "SwiftPMHeaders" / module / "module.modulemap").read_text() == f"module {implementation} {{}}\n"
            facade = package / "SwiftPMPrivateProducts" / module
            assert (facade / "shim.cpp").is_file()
            if module == "Decoder":
                assert (facade / "include" / decoder).read_bytes() == (project / "decoder/include" / decoder).read_bytes()
            else:
                for header in pugi:
                    assert (facade / "include" / header).read_bytes() == (upstream / "src" / header).read_bytes()
        assert (package / "pugi/src/pugixml.cpp").read_bytes() == (upstream / "src/pugixml.cpp").read_bytes()
        assert (package / "pugi/LICENSE.md").read_bytes() == (upstream / "LICENSE.md").read_bytes()
        for name in ("root", "mid", "decoder", "pugi"):
            shutil.rmtree(package / name / "include")
        (package / "CMakeLists.txt").unlink()
        verify_nested_private_products_clients(work, package, graph, products, variant, "generated", env)
        print(f"PASS: nested PRIVATE pugixml source products are independently selectable in the {variant} generated package", flush=True)
    verify_private_only_oss_graph(work, project, converter, env, True)
    # Reuse the pinned real parser in a fully PUBLIC source graph. The
    # consumer selects only Root, but must be able to call the transitive
    # C++ API through its public headers without the original include roots.
    public_project = work / "public-pugi-native"
    shutil.copytree(project, public_project)
    public_cmake = cmake.replace("target_link_libraries(Decoder PRIVATE Pugi)",
                                 "target_link_libraries(Decoder PUBLIC Pugi)").replace(
                                     "target_link_libraries(Mid PRIVATE Decoder)",
                                     "target_link_libraries(Mid PUBLIC Decoder)")
    write(public_project, "CMakeLists.txt", public_cmake)
    write(public_project, "mid/include/mid/Mid.hpp",
          headers["mid"][2].replace("#include <span>", "#include <span>\n#include <decoder/Decoder.hpp>"))
    write(public_project, "decoder/include/decoder/Decoder.hpp",
          headers["decoder"][2].replace("#pragma once", "#pragma once\n#include <pugixml.hpp>"))
    write(public_project, "root/src/Root.cpp", sources["root/src/Root.cpp"].replace(guard(decoder, *pugi), ""))
    write(public_project, "mid/src/Mid.cpp", sources["mid/src/Mid.cpp"].replace(guard(*pugi), ""))
    public_command = [str(converter), str(public_project), "-DBUILD_NATIVE=OFF"]
    public_stage = work / "public-pugi-staged"
    public_explicit = work / "public-pugi-explicit"
    subprocess.run([*public_command, "--stage-dir", str(public_stage)], check=True)
    subprocess.run([*public_command, "--narrow-target-path", "--export-dependency-headers",
                    "--stage-dir", str(public_explicit)], check=True)
    def staged_snapshot(path):
        return {file.relative_to(path): file.read_bytes()
                for file in path.rglob("*") if file.is_file()}
    assert staged_snapshot(public_stage) == staged_snapshot(public_explicit)
    assert subprocess.check_output([*public_command, "--print-manifest"]) == (public_stage / "Package.swift").read_bytes()
    manifest = (public_stage / "Package.swift").read_text()
    assert 'path: "."' not in manifest and "SwiftPMPrivateProducts" not in manifest, manifest
    assert manifest.count('.linkedLibrary("m")') == int(sys.platform.startswith("linux")), manifest
    for name in ("root", "mid", "decoder", "pugi"):
        shutil.rmtree(public_stage / name / "include")
    (public_stage / "CMakeLists.txt").unlink()
    public_consumer = work / "public-pugi-consumer"
    write(public_consumer, "Package.swift", (consumer / "Package.swift").read_text().replace(
        "../nested-private-pugi-reference", "../public-pugi-staged"))
    write(public_consumer, "Sources/SwiftSmoke/main.swift",
          "import Root\nprecondition(root_answer() == 42)\n")
    write(public_consumer, "Sources/CppSmoke/main.cpp",
          "#include <root/Root.hpp>\n"
          'int main() { pugi::xml_document doc; return root_answer() == 42 && '
          'decode_offset() == 2 && doc.load_string("<root/>") ? 0 : 1; }\n')
    for mode in ("debug", "release"):
        for executable in ("SwiftSmoke", "CppSmoke"):
            subprocess.run(["swift", "run", "--package-path", str(public_consumer), "-c", mode, executable],
                           env=env, check=True)
    print("PASS: default staged layout preserves a transitive PUBLIC pinned pugixml API", flush=True)
    # Eligible staged and preview conversions use a narrow layout; in-place
    # conversion retains the existing layout.
    inplace = work / "nested-private-pugi-in-place"
    shutil.copytree(project, inplace)
    subprocess.run([str(converter), str(inplace), "Root", "Decoder", "-DBUILD_NATIVE=OFF"], check=True)
    assert 'path: "."' in (inplace / "Package.swift").read_text()
    assert not (inplace / "SwiftPMPrivateProducts").exists()
    single = [str(converter), str(project), "Root", "-DBUILD_NATIVE=OFF", "--print-manifest"]
    assert subprocess.check_output(single) == subprocess.check_output([*single, "--narrow-target-path", "--export-dependency-headers"])
    for variant, reason in (
        (cmake + "target_include_directories(Mid PRIVATE pugi/include)\n",
         "PUBLIC includes from the proven direct CMake link"),
        (cmake.replace("target_link_libraries(Decoder PRIVATE Pugi)",
                       "target_link_libraries(Decoder PUBLIC Pugi)"),
         "with only proven, separately scoped PRIVATE dependencies"),
    ):
        write(project, "CMakeLists.txt", variant)
        rejected = work / "nested-private-pugi-rejected"
        result = subprocess.run([*command, "--stage-dir", str(rejected)], capture_output=True, text=True)
        assert result.returncode != 0 and reason in result.stderr, result.stderr
        assert not rejected.exists() and not (project / "Package.swift").exists()
        # An inferred layout must reject the same unsupported graph, never
        # fall back to a layout that leaks headers or leave a partial package.
        multi_reason = ("A scoped PRIVATE source target cannot propagate a PUBLIC link"
                        if "separately scoped PRIVATE" in reason else reason)
        for names in (["Root", "Decoder"], []):
            preview = subprocess.check_output(
                [str(converter), str(project), *names, "-DBUILD_NATIVE=OFF", "--print-manifest"], text=True)
            assert 'path: "."' in preview and "SwiftPMPrivateProducts" not in preview
            for explicit in ([], ["--export-dependency-headers"]):
                result = subprocess.run(
                    [str(converter), str(project), *names, *explicit, "--narrow-target-path",
                     "-DBUILD_NATIVE=OFF", "--stage-dir", str(rejected)],
                    capture_output=True, text=True)
                assert result.returncode != 0 and multi_reason in result.stderr, result.stderr
                assert not rejected.exists() and not (project / "Package.swift").exists()
    print("PASS: generated C++20 package isolates nested PRIVATE pinned pugixml headers", flush=True)
    print("PASS: inferred PUBLIC header staging rejects unsupported nested source graphs", flush=True)
    print("PASS: default layout preserves in-place and unsupported graph layouts", flush=True)



def exercise_native_implicit_pugixml(work, stage):
    consumer = work / "consumer"
    swift = consumer / "Sources/SwiftConsumer"
    native = consumer / "Sources/CConsumer"
    swift.mkdir(parents=True)
    native.mkdir()
    (consumer / "Package.swift").write_text("""
// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "ImplicitMathConsumer", dependencies: [.package(path: "../staged")],
    targets: [
        .executableTarget(name: "SwiftConsumer", dependencies: [.product(name: "XMLSDK", package: "staged")],
            swiftSettings: [.interoperabilityMode(.Cxx)]),
        .executableTarget(name: "CConsumer", dependencies: [.product(name: "XMLSDK", package: "staged")]),
    ], cxxLanguageStandard: .cxx17)
""".lstrip())
    (swift / "main.swift").write_text("import XMLSDK\nprecondition(xml_value() == 42)\n")
    (native / "main.c").write_text('#include "XMLSDK.h"\nint main(void) { return xml_value() != 42; }\n')
    blocked = work / "blocked"
    blocked.mkdir()
    shim = blocked / "cmake"
    shim.write_text("#!/bin/sh\nexit 97\n")
    shim.chmod(0o755)
    env = {**os.environ, "PATH": str(blocked) + os.pathsep + os.environ["PATH"]}
    for config in ("debug", "release"):
        for executable in ("SwiftConsumer", "CConsumer"):
            subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", config, executable],
                           env=env, check=True)


def verify_native_implicit_pugixml(work, original, converter):
    """The actual pinned pugi C++ archive needs native libm for a C/Swift caller."""
    project = work / "project"
    shutil.copytree(original, project / "vendor/pugi")
    (project / "include").mkdir()
    (project / "include/XMLSDK.h").write_text(
        '#ifdef __cplusplus\nextern "C" {\n#endif\nint xml_value(void);\n#ifdef __cplusplus\n}\n#endif\n')
    (project / "wrapper.cpp").write_text(
        '#include "XMLSDK.h"\n#include "pugixml.hpp"\n'
        'int xml_value(void) { pugi::xml_document doc;\n'
        '  return doc.load_string("<number>42</number>") ? doc.child("number").text().as_int() : -1;\n}\n')
    (project / "CMakeLists.txt").write_text("""
cmake_minimum_required(VERSION 4.5)
project(ImplicitMathXML LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(PUGIXML_BUILD_TESTS OFF CACHE BOOL "" FORCE)
include(FetchContent)
FetchContent_Declare(pugi_vendor
    URL https://codeload.github.com/zeux/pugixml/tar.gz/refs/tags/v1.15
    URL_HASH SHA256=b39647064d9e28297a34278bfb897092bf33b7c487906ddfc094c9e8868bddcb)
FetchContent_MakeAvailable(pugi_vendor)
add_library(XMLSDK STATIC wrapper.cpp)
target_include_directories(XMLSDK PUBLIC include)
target_link_libraries(XMLSDK PRIVATE pugixml::static)
""".lstrip())
    stage = work / "staged"
    command = [str(converter), str(project), "--fetchcontent-source", "pugi_vendor=vendor/pugi",
               "--preserve-native-link-libraries", "-DCMAKE_BUILD_TYPE=SwiftPM", "--omit-flag=-fPIC"]
    env = {**os.environ, "CMAKE_GENERATOR": "Ninja"}
    subprocess.run([*command, "--stage-dir", str(stage)], check=True, env=env)
    manifest = (stage / "Package.swift").read_text()
    if platform.system() == "Linux":
        matches = re.findall(r'name: "(XMLSDK|pugixml_static)",[\s\S]*?linkerSettings: \[([^\]]*)\]', manifest)
        for name in ("XMLSDK", "pugixml_static"):
            assert any(target == name and '.linkedLibrary("m", .when(platforms: [.linux' in settings
                       for target, settings in matches), manifest
    else:
        assert '.linkedLibrary("m", .when(platforms: [.linux]))' not in manifest
    assert subprocess.check_output([*command, "--print-manifest"], text=True, env=env) == manifest
    (stage / "CMakeLists.txt").unlink()
    (stage / "vendor/pugi/CMakeLists.txt").unlink()
    exercise_native_implicit_pugixml(work, stage)
    print("PASS: native implicit link libraries support pinned pugixml and independent C/Swift consumers", flush=True)


def verify(key):
    repo, tag, digest, module, (cmake_source, *args), body = CASES[key]
    with tempfile.TemporaryDirectory(prefix=key + "-spm-") as tmp:
        work = Path(tmp)
        archive_key = {"zziplib-package": "zziplib", "fmt-implicit": "fmt", "libpng-build-header": "libpng"}.get(key, key)
        source = extract_fixture(work, archive_key, repo, tag, digest)
        converter = os.environ.get("CMAKE2SPM_BIN", str(ROOT / "build" / "cmake2spm"))
        target = {"libpng": "png_static", "libpng-build-header": "png_static", "zziplib": "libzzip", "zziplib-package": "libzzip", "jsoncpp": "jsoncpp_static", "double-conversion": "double-conversion", "pugixml": "pugixml-static", "yaml-cpp": "yaml-cpp", "json-c": "json-c", "zlib-ng": "zlib-ng", "libcbor": "cbor"}.get(key, module)
        if key in {"xxhash", "pugixml", "brotli", "zlib"}:
            definitions = [arg for arg in args if arg.startswith("-D")]
            result = subprocess.run(
                [converter, str(source), "--list-targets", "--cmake-source", cmake_source, *definitions],
                text=True, stdout=subprocess.PIPE, check=True)
            lines = result.stdout.splitlines()
            if f"{target}\tSTATIC_LIBRARY" not in lines or lines != sorted(lines):
                raise RuntimeError(f"Discovery omitted the sorted static target for {key}: {lines}")
            if key == "brotli" and "brotlicommon\tSTATIC_LIBRARY" not in lines:
                raise RuntimeError("Discovery omitted the Brotli common library")
            if (source / "Package.swift").exists():
                raise RuntimeError("Discovery must not write a manifest")
        if key in {"libpng", "libpng-build-header"} and platform.system() == "Darwin":
            sdk = Path(subprocess.check_output(["/usr/bin/xcrun", "--sdk", "macosx", "--show-sdk-path"], text=True).strip())
            args = [*args, f"-DZLIB_INCLUDE_DIR={sdk / 'usr/include'}",
                    f"-DZLIB_LIBRARY_RELEASE={sdk / 'usr/lib/libz.tbd'}"]
        if key == "cpu-features":
            machine = platform.machine().lower()
            arch_header = {"x86_64": "cpuinfo_x86.h", "aarch64": "cpuinfo_aarch64.h",
                           "arm64": "cpuinfo_aarch64.h"}[machine]
            args = [*args, "--export-header", f"include/{arch_header}"]
        if key == "zziplib-package":
            version = subprocess.check_output(["cmake", "--version"], text=True).splitlines()[0].split()[2]
            if tuple(map(int, version.split(".")[:2])) < (4, 5):
                print("SKIP: explicit package mapping requires CMake 4.5+", flush=True)
                return
            mapping, mapped_revision = prepare_mapped_zlib(work, converter)
            args = [arg for arg in args if arg != "--system-zlib"] + ["--package-map", str(mapping)]
        original = source
        if key == "pugixml":
            verify_native_implicit_pugixml(work / "native-implicit-pugixml", original, converter)
            narrow = work / "narrow-pugixml"
            subprocess.run(
                [converter, str(original), target, "--cmake-source", cmake_source,
                 *args, "--narrow-target-path", "--stage-dir", str(narrow)],
                check=True)
            manifest = (narrow / "Package.swift").read_text()
            for marker in ('path: "src"', 'sources: ["pugixml.cpp"]', 'publicHeadersPath: "."'):
                if marker not in manifest:
                    raise RuntimeError(f"Narrow pugixml is missing {marker}:\n{manifest}")
            (narrow / "CMakeLists.txt").unlink()
        if key in STAGED_CASES:
            before = {path.relative_to(original): path.read_bytes()
                      for path in original.rglob("*") if path.is_file()}
            source = work / "staged"
            args = [*args, "--stage-dir", str(source)]
        preview = None
        inferred_miniz_installed = None
        if key == "miniz-amalgamated":
            preview = subprocess.check_output(
                [converter, str(original), target, "--cmake-source", cmake_source,
                 *args[:-2], "--print-manifest"])
        command = [converter, str(original), target, "--cmake-source", cmake_source, *args]
        if key == "cjson":
            # Exercise the same real C target through one explicit Ninja Multi-Config snapshot.
            command += ["--configuration", "SwiftPM", "-DCMAKE_CONFIGURATION_TYPES=Debug;SwiftPM"]
            subprocess.run(command, env=dict(os.environ, CMAKE_GENERATOR="Ninja Multi-Config"), check=True)
        elif key == "md2html":
            subprocess.run(command, env=dict(os.environ, CMAKE_GENERATOR="Unix Makefiles"), check=True)
            ninja_manifest = subprocess.check_output(
                [*command[:-2], "--print-manifest"], env=dict(os.environ, CMAKE_GENERATOR="Ninja"))
            if ninja_manifest != (source / "Package.swift").read_bytes():
                raise RuntimeError("Makefiles and Ninja must resolve to the same md2html manifest")
        elif key == "jsoncpp":
            version = subprocess.check_output(["cmake", "--version"], text=True).splitlines()[0].split()[2]
            if tuple(map(int, version.split(".")[:2])) >= (4, 5):
                explicit = subprocess.check_output([*command, "--print-manifest"])
                headers = command.index("--headers")
                subprocess.run([*command[:headers], "--auto-headers", *command[headers + 2:]], check=True)
                if explicit != (source / "Package.swift").read_bytes():
                    raise RuntimeError("Auto and explicit JsonCpp header paths must produce the same manifest")
            else:
                subprocess.run(command, check=True)
        else:
            subprocess.run(command, check=True)
        if key in STAGED_CASES:
            after = {path.relative_to(original): path.read_bytes()
                     for path in original.rglob("*") if path.is_file()}
            if before != after:
                raise RuntimeError(f"Staging changed files in the original {key} checkout")
        if key in {"libpng", "libpng-build-header"}:
            manifest = (source / "Package.swift").read_text()
            if key == "libpng-build-header":
                configured = (source / "pnglibconf.h").read_bytes()
                if not re.search(rb"#define PNG_ZLIB_VERNUM 0x[0-9a-fA-F]+", configured) or not (source / "pngprefix.h").read_bytes():
                    raise RuntimeError("libpng did not materialize the actual AWK generated headers")
            else:
                configured = (original / "scripts/pnglibconf.h.prebuilt").read_bytes()
            exports = source / "SwiftPMHeaders/PNG"
            if ((source / "pnglibconf.h").read_bytes() != configured or
                    (exports / "pnglibconf.h").read_bytes() != configured or
                    {file.name for file in exports.iterdir()} != {"png.h", "pngconf.h", "pnglibconf.h"} or
                    manifest.count('.linkedLibrary("z")') != 1 or str(work) in manifest or "unsafeFlags" in manifest):
                raise RuntimeError("libpng did not preserve its configured public header and native zlib")
            host = platform.system()
            expected_definition = {"x86_64": "PNG_INTEL_SSE_OPT", "arm64": "PNG_ARM_NEON_OPT", "aarch64": "PNG_ARM_NEON_OPT"}[platform.machine()]
            if f'.define("{expected_definition}", to: "0")' not in manifest:
                raise RuntimeError("libpng did not preserve the native hardware configuration")
            if ('.linkedLibrary("m")' in manifest) != (host == "Linux"):
                raise RuntimeError("libpng math linkage did not match the native CMake destination")
            preview = subprocess.check_output([*command[:-2], "--print-manifest"], text=True)
            if preview != manifest:
                raise RuntimeError("libpng preview differs from staged manifest")
            if key == "libpng-build-header":
                inferred = work / "inferred-staged"
                inferred_command = [arg for arg in command[:-2] if not str(arg).startswith("--build-header=")]
                inferred_command += ["--build-header-utility=png_genfiles"]
                subprocess.run([*inferred_command, "--stage-dir", str(inferred)], check=True)
                if ({file.relative_to(inferred): file.read_bytes() for file in inferred.rglob("*") if file.is_file()} !=
                        {file.relative_to(source): file.read_bytes() for file in source.rglob("*") if file.is_file()}):
                    raise RuntimeError("Inferred libpng utility outputs differ from explicit staging")
                print("PASS: native libpng inferred header utility produces the exact explicit package", flush=True)
        if key == "ogg":
            header = Path("include/ogg/config_types.h")
            if not (source / header).is_file() or (original / header).exists():
                raise RuntimeError("libogg must retain the configured header only in the staged package")
        if key == "jsoncpp" and "cxxLanguageStandard: .cxx11" not in (source / "Package.swift").read_text():
            raise RuntimeError("JsonCpp must retain its upstream ISO C++11 mode")
        if key == "double-conversion":
            manifest = (source / "Package.swift").read_text()
            if '.linkedLibrary("m", .when(platforms: [.linux]))' not in manifest:
                raise RuntimeError("double-conversion must carry the explicit Linux math library")

        if key == "zlib-ng":
            manifest = (source / "Package.swift").read_text()
            exports = source / "SwiftPMHeaders/ZlibNG"
            if ("cLanguageStandard: .c11" not in manifest
                    or {path.name for path in exports.iterdir()} !=
                       {"zlib-ng.h", "zconf-ng.h", "zlib_name_mangling-ng.h"}
                    or not (source / "gzread_mangle.h").is_file()):
                raise RuntimeError("zlib-ng must retain ISO C11 and export only public headers")
        if key == "zlib":
            if (source / "zconf.h").read_bytes() == before[Path("zconf.h")]:
                raise RuntimeError("The staged package needs the configured zconf.h, not the shipped header")
        if key == "cmark":
            version = subprocess.check_output(["cmake", "--version"], text=True).splitlines()[0].split()[2]
            if tuple(map(int, version.split(".")[:2])) >= (4, 5):
                inferred = work / "inferred-cmark"
                flags = [arg for arg in args if arg.startswith("-D") or arg.startswith("--omit-")]
                ordinary = [converter, str(original), target, "--cmake-source", cmake_source, *flags]
                subprocess.run([*ordinary, "--stage-dir", inferred], check=True)
                expected_tree = {p.relative_to(source): p.read_bytes() for p in source.rglob("*") if p.is_file()}
                actual_tree = {p.relative_to(inferred): p.read_bytes() for p in inferred.rglob("*") if p.is_file()}
                if actual_tree != expected_tree or subprocess.check_output([*ordinary, "--print-manifest"]) != (source / "Package.swift").read_bytes():
                    raise RuntimeError("Inferred installed cmark headers differ from explicit conversion")
                source.rename(work / "explicit-cmark")
                inferred.rename(source)
                print("PASS: actual cmark installed public header list inferred byte-for-byte", flush=True)
            manifest = (source / "Package.swift").read_text()
            if "cLanguageStandard: .c99" not in manifest:
                raise RuntimeError("CMark must retain ISO C99 in the SwiftPM manifest")
            exports = source / "SwiftPMHeaders" / "cmark"
            expected = {"cmark.h", "cmark_export.h", "cmark_version.h"}
            if ('publicHeadersPath: "SwiftPMHeaders/cmark"' not in manifest
                    or {path.name for path in exports.iterdir()} != expected):
                raise RuntimeError("CMark must export only its three public headers")
            if any((exports / name).read_bytes() != (source / "src" / name).read_bytes()
                   for name in expected):
                raise RuntimeError("CMark public copies must match the staged headers")
            for label, extra, diagnostic in (
                ("duplicate", "src/cmark.h", "Duplicate public header destination"),
                ("escape", "../cmark.h", "Expected a relative header path"),
            ):
                failed = work / label
                rejected = subprocess.run(
                    [converter, str(original), target, "--cmake-source", cmake_source,
                     *args[:-1], str(failed), "--export-header", extra],
                    text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
                if rejected.returncode == 0 or diagnostic not in rejected.stdout or failed.exists():
                    raise RuntimeError(f"CMark should reject the {label} export and clean up staging")
        if key == "jansson":
            built = (source / "include/jansson_config.h").read_bytes()
            if not built or (source / "src/jansson_config.h").read_bytes() != built:
                raise RuntimeError("The public header alias must match the generated header")
            if not (source / "private_include/jansson_private_config.h").is_file():
                raise RuntimeError("The private generated header is missing")
            conflicting = [arg.replace("include/jansson_config.h=src/jansson_config.h",
                                       "include/jansson_config.h=src/jansson.h") for arg in args]
            conflicting[-1] = str(work / "conflicting")
            rejected = subprocess.run([converter, str(original), target, "--cmake-source", cmake_source, *conflicting],
                                      text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            if (rejected.returncode == 0 or "alias would overwrite a staged input" not in rejected.stdout
                    or (work / "conflicting").exists()):
                raise RuntimeError("The staging alias should not overwrite an existing file")
            version = subprocess.check_output(["cmake", "--version"], text=True).splitlines()[0].split()[2]
            if tuple(map(int, version.split(".")[:2])) >= (4, 5):
                inferred = work / "inferred-jansson"
                flags = [arg for arg in args if arg.startswith("-D") or arg.startswith("--omit-")]
                ordinary = [converter, str(original), "--cmake-source", cmake_source, *flags,
                            "-DJANSSON_EXAMPLES=OFF", "-DCMAKE_BUILD_TYPE=SwiftPM", "--omit-standard-flags"]
                subprocess.run([*ordinary, "--stage-dir", inferred], check=True)
                public = inferred / "SwiftPMHeaders/jansson"
                if ({p.name for p in public.iterdir()} != {"jansson.h", "jansson_config.h"} or
                        (public / "jansson.h").read_bytes() != (original / "src/jansson.h").read_bytes() or
                        (public / "jansson_config.h").read_bytes() != built or
                        (inferred / "private_include/jansson_private_config.h").read_bytes() !=
                        (source / "private_include/jansson_private_config.h").read_bytes() or
                        subprocess.check_output([*ordinary, "--print-manifest"]) != (inferred / "Package.swift").read_bytes()):
                    raise RuntimeError("Inferred Jansson install headers, private configuration or preview differ")
                # Reuse the existing independent Swift Debug/Release smoke
                # consumer with the automatically inferred public module.
                source.rename(work / "explicit-jansson")
                inferred.rename(source)
                print("PASS: actual Jansson mirrored header installation inferred with private configuration", flush=True)
        if key == "brotli":
            manifest = (source / "Package.swift").read_text()
            if 'dependencies: ["brotlicommon"]' not in manifest:
                raise RuntimeError("The generated decoder omitted the brotlicommon target dependency")
        if key == "pugixml":
            manifest = (source / "Package.swift").read_text()
            if not all(marker in manifest for marker in ('name: "pugixml"', "cxxSettings:",
                       "cxxLanguageStandard: .cxx17", '.linkedLibrary("m", .when(platforms: [.linux]))')):
                raise RuntimeError("The generated pugixml manifest omitted C++ or link settings")
        if key == "cpu-features":
            manifest = (source / "Package.swift").read_text()
            if ('name: "utils"' not in manifest or not re.search(r'dependencies: \[[^\n]*"utils"', manifest)
                    or '.o"' in manifest or "cLanguageStandard: .gnu99" not in manifest):
                raise RuntimeError("cpu_features must rebuild its object dependency from source")
            if machine in {"aarch64", "arm64"} and 'name: "unix_based_hardware_detection"' not in manifest:
                raise RuntimeError("cpu_features must preserve ARM's platform object target")
            if sys.platform.startswith("linux") and '.linkedLibrary("dl")' not in manifest:
                raise RuntimeError("cpu_features must retain the system dl link requirement on Linux")
        if key == "libcbor":
            manifest = (source / "Package.swift").read_text()
            public = source / "SwiftPMHeaders/LibCBOR"
            expected = {"cbor.h", *(f"cbor/{h}" for h in CBOR_PUBLIC),
                        "cbor/configuration.h", "cbor/cbor_export.h"}
            if ("cLanguageStandard: .c17" not in manifest
                    or {p.relative_to(public).as_posix() for p in public.rglob("*.h")} != expected):
                raise RuntimeError("libcbor needs ISO C17 and precisely the nested public header tree")
            for extra, diagnostic in (
                ("src/cbor.h=../escaped.h", "Expected a relative header path"),
                ("src/cbor.h=cbor/arrays.h", "Duplicate public header destination"),
                ("src/cbor.h=cbor/arrays.h/nested.h", "Public header destination also used as a directory"),
            ):
                rejected_path = work / "rejected"
                rejected = subprocess.run(
                    [converter, str(original), target, *args[:-1], str(rejected_path), "--export-header", extra],
                    text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
                if rejected.returncode == 0 or diagnostic not in rejected.stdout or rejected_path.exists():
                    raise RuntimeError(f"libcbor must reject invalid header destinations: {extra}")
        if key == "json-c":
            manifest = (source / "Package.swift").read_text()
            public = source / "SwiftPMHeaders/JSONC"
            if ('.define("_REENTRANT")' not in manifest
                    or {p.name for p in public.iterdir()} != set(JSON_C_HEADERS)
                    or not (source / "config.h").is_file()
                    or (source / "tests").exists()
                    or not (original / "tests/test_parse.test").is_symlink()):
                raise RuntimeError("json-c must retain its compile definition and separate test/private inputs")
        if key == "md4c":
            manifest = (source / "Package.swift").read_text()
            if '.library(name: "md4c", type: .dynamic,' not in manifest:
                raise RuntimeError("The selected CMake shared library must become a dynamic product")
            saved_spec = source / "SwiftPMResources/Data/test/spec.txt"
            if saved_spec.read_bytes() != (original / "test/spec.txt").read_bytes():
                raise RuntimeError("The bundled Markdown fixture must match upstream MD4C")
        if key == "miniz-amalgamated":
            version = subprocess.check_output(["cmake", "--version"], text=True).splitlines()[0].split()[2]
            if tuple(map(int, version.split(".")[:2])) >= (4, 5):
                inferred = work / "inferred-miniz"
                ordinary = [converter, str(original), "-DAMALGAMATE_SOURCES=ON", *MINIZ_OPTIONS]
                subprocess.run([*ordinary, "--stage-dir", inferred], check=True)
                expected = {p.relative_to(source): p.read_bytes() for p in source.rglob("*") if p.is_file()}
                actual = {p.relative_to(inferred): p.read_bytes() for p in inferred.rglob("*") if p.is_file()}
                if expected != actual or subprocess.check_output([*ordinary, "--print-manifest"]) != preview:
                    raise RuntimeError("Inferred miniz package differs from the explicit source/header staging")
                # Exercise the actual automatic output in the independent Swift consumer.
                source.rename(work / "explicit-miniz")
                inferred.rename(source)
                print("PASS: automatic real miniz C and header layout matches explicit conversion", flush=True)
            if preview != (source / "Package.swift").read_bytes():
                raise RuntimeError("Preview must match the persistent miniz manifest byte-for-byte")
            manifest = (source / "Package.swift").read_text()
            generated = source / "amalgamation/miniz.c"
            if ('sources: ["amalgamation/miniz.c"]' not in manifest
                    or generated.stat().st_size <= (original / "miniz.c").stat().st_size
                    or (original / "amalgamation").exists()):
                raise RuntimeError("The miniz amalgamation must be compiled from the generated source only")
        if key == "miniz":
            manifest = (source / "Package.swift").read_text()
            if "cLanguageStandard: .gnu90" not in manifest or not (source / "miniz_export.h").is_file():
                raise RuntimeError("miniz must retain its GNU C90 mode and generated export header")
            version = subprocess.check_output(["cmake", "--version"], text=True).splitlines()[0].split()[2]
            if tuple(map(int, version.split(".")[:2])) >= (4, 5):
                inferred_miniz_installed = work / "inferred-miniz-installed"
                explicit = work / "explicit-miniz-installed"
                ordinary = [converter, str(original), "-DAMALGAMATE_SOURCES=OFF", *MINIZ_OPTIONS]
                installed = ["miniz.h", "miniz_common.h", "miniz_tdef.h", "miniz_tinfl.h", "miniz_zip.h", "miniz_export.h"]
                manual = [*ordinary, target, "--generated-header", "miniz_export.h"]
                for header in installed:
                    manual.extend(["--export-header", header])
                subprocess.run([*ordinary, "--stage-dir", inferred_miniz_installed], check=True)
                subprocess.run([*manual, "--stage-dir", explicit], check=True)
                expected_tree = {p.relative_to(explicit): p.read_bytes() for p in explicit.rglob("*") if p.is_file()}
                actual_tree = {p.relative_to(inferred_miniz_installed): p.read_bytes() for p in inferred_miniz_installed.rglob("*") if p.is_file()}
                if actual_tree != expected_tree or subprocess.check_output([*ordinary, "--print-manifest"]) != (explicit / "Package.swift").read_bytes():
                    raise RuntimeError("Inferred installed miniz headers differ from explicit export")
                (inferred_miniz_installed / "CMakeLists.txt").unlink()
                print("PASS: actual miniz installed header list inferred byte-for-byte", flush=True)
        if key == "libyaml":
            manifest = (source / "Package.swift").read_text()
            if "cLanguageStandard: .gnu99" not in manifest:
                raise RuntimeError("libyaml must retain the configured GNU C99 mode")
            if {path.name for path in (source / "SwiftPMHeaders/yaml").iterdir()} != {"yaml.h"}:
                raise RuntimeError("libyaml's generated config.h must remain private")
        if key == "yaml-cpp":
            manifest = (source / "Package.swift").read_text()
            if "cxxLanguageStandard: .gnucxx11" not in manifest:
                raise RuntimeError("yaml-cpp must retain the upstream GNU C++11 mode")
        cmakelists = source / cmake_source / "CMakeLists.txt"
        saved_cmakelists = cmakelists.rename(work / "original-CMakeLists.txt")
        block = work / "bin"
        block.mkdir()
        (block / "cmake").write_text("#!/bin/sh\necho 'Unexpected CMake invocation' >&2\nexit 99\n")
        (block / "cmake").chmod(0o755)
        env = dict(os.environ, PATH=str(block) + os.pathsep + os.environ["PATH"])
        if key in {"libpng", "libpng-build-header"}:
            consumer = work / "Consumer"
            shutil.copytree(ROOT / "examples/32-libpng/Consumer", consumer)
            for configuration in ("debug", "release"):
                for executable in ("SwiftConsumer", "CConsumer"):
                    subprocess.run(["swift", "run", "--package-path", str(consumer), "-c", configuration, executable],
                                   env=env, check=True)
                if key == "libpng":
                    print(f"PASS: {repo} {tag} configured header and native C/Swift PNG consumers ({configuration})", flush=True)
                else:
                    print(f"PASS: {repo} {tag} explicitly built AWK headers and native C/Swift PNG consumers ({configuration})", flush=True)
            label = "LIBPNG" if key == "libpng" else "LIBPNG-BUILD-HEADER"
            print(f"VERIFIED-{label}-{host.upper()}-{platform.machine()}-BEGIN\n{manifest}VERIFIED-{label}-END", flush=True)
            return
        if key in {"xxhsum", "md2html"}:
            manifest = (source / "Package.swift").read_text()
            expected_edges = {"xxhsum": ["xxhash"], "md2html": ["md4c_html", "md4c"]}
            if (f'.executable(name: "{module}", targets: ["{module}"])' not in manifest
                    or any(f'dependencies: ["{name}"]' not in manifest for name in expected_edges[key])):
                raise RuntimeError(f"{key} must use its in-tree static dependencies")
            options, input_text = (["-H0", "-"], "") if key == "xxhsum" else ([], "# SwiftPM\n\n**HTML**\n")
            for configuration in ("debug", "release"):
                result = subprocess.run(
                    ["swift", "run", "--package-path", str(source), "-c", configuration, module, *options],
                    env=env, input=input_text, capture_output=True, text=True)
                expected = (result.stdout.split()[:1] == ["02cc5d05"] if key == "xxhsum" else
                            result.stdout == "<h1>SwiftPM</h1>\n<p><strong>HTML</strong></p>\n")
                if result.returncode != 0 or not expected:
                    raise RuntimeError(f"{key} {configuration}: {result.stderr}\n{result.stdout}")
                print(f"PASS: {repo} {tag} {module} executable ({configuration})", flush=True)
            return
        consumer = work / "consumer"
        (consumer / "Sources" / "Smoke").mkdir(parents=True)
        settings = ", swiftSettings: [.interoperabilityMode(.Cxx)]" if key == "pugixml" else ""
        product = f'.product(name: "{module}", package: "Fixture")'
        if key == "md4c":
            product += ', .product(name: "md4cResources", package: "Fixture")'
        dialect = {"jsoncpp": "cxx11", "double-conversion": "cxx17", "pugixml": "cxx17", "fmt": "cxx17", "yaml-cpp": "gnucxx11"}.get(key)
        if key == "fmt-implicit":
            match = re.search(r"cxxLanguageStandard: \.((?:gnu)?cxx(?:11|14|17|20))",
                              (source / "Package.swift").read_text())
            if not match:
                raise RuntimeError("fmt without explicit C++ standard did not preserve a supported compiler mode")
            dialect = match.group(1)
        standard = f",\n    cxxLanguageStandard: .{dialect}" if dialect else ""
        (consumer / "Package.swift").write_text(f"""// swift-tools-version: 5.9
import PackageDescription
let package = Package(
    name: "Smoke",
    dependencies: [.package(name: "Fixture", path: "../{source.name}")],
    targets: [.executableTarget(name: "Smoke", dependencies: [{product}]{settings})]{standard}
)
""")
        source_dir = consumer / "Sources" / "Smoke"
        if key in {"fmt", "fmt-implicit", "yaml-cpp", "double-conversion", "jsoncpp"}:
            (source_dir / "main.cpp").write_text(body + "\n")
        else:
            (source_dir / "main.swift").write_text(f"import {module}\n{body}\n")
        extra = []
        if key in {"zziplib", "zziplib-package"}:
            manifest = (source / "Package.swift").read_text()
            if key == "zziplib-package":
                if ('.product(name: "SourceZlib", package: "zlib-fixture")' not in manifest
                        or '.linkedLibrary("z")' in manifest or str(work / "zlib-upstream") in manifest):
                    raise RuntimeError("ZZIPlib must depend on the pinned source product, not system zlib")
            elif manifest.count('.linkedLibrary("z")') != 1 or str(work) in manifest:
                raise RuntimeError("ZZIPlib must link destination zlib without embedded paths")
            if ".binaryTarget(" in manifest:
                raise RuntimeError("ZZIPlib must be built from source")
            with ZipFile(work / "payload.zip", "w", ZIP_DEFLATED) as archive:
                archive.writestr("member", b"SwiftPM external zlib")
                if archive.getinfo("member").compress_type != ZIP_DEFLATED:
                    raise RuntimeError("ZZIPlib exercise requires a compressed ZIP member")
            extra = [str(work / "payload" / "member")]
        for configuration in ("debug", "release"):
            command = ["swift", "run", "--package-path", str(consumer), "-c", configuration, "Smoke", *extra]
            if key == "cmark":
                result = subprocess.run(command, env=env, text=True, stdout=subprocess.PIPE,
                                        stderr=subprocess.STDOUT)
                print(result.stdout, end="", flush=True)
                result.check_returncode()
                if "umbrella header" in result.stdout:
                    raise RuntimeError("CMark Swift import reported an umbrella-header warning")
            else:
                subprocess.run(command, env=env, check=True)
            if key == "md4c":
                bin_path = Path(subprocess.check_output(
                    ["swift", "build", "--package-path", str(consumer), "-c", configuration, "--show-bin-path"],
                    env=env, text=True).strip())
                suffix = "dylib" if sys.platform == "darwin" else "so"
                if not (bin_path / f"libmd4c.{suffix}").is_file():
                    raise RuntimeError("SwiftPM did not build the expected shared library")
            print(f"PASS: {repo} {tag} ({configuration})", flush=True)
        if key == "miniz" and inferred_miniz_installed is not None:
            installed_consumer = work / "installed-consumer"
            shutil.copytree(consumer, installed_consumer, ignore=shutil.ignore_patterns(".build", ".swiftpm"))
            package = installed_consumer / "Package.swift"
            package.write_text(package.read_text().replace(f"../{source.name}", f"../{inferred_miniz_installed.name}"))
            for configuration in ("debug", "release"):
                subprocess.run(["swift", "run", "--package-path", str(installed_consumer), "-c", configuration, "Smoke"],
                               env=env, check=True)
                print(f"PASS: real miniz installed-header inference independent Swift consumer ({configuration})", flush=True)
        if key == "fmt-implicit":
            print("PASS: fmt builds with the evaluated CMake C++ mode without an explicit standard option", flush=True)
        if key == "pugixml":
            narrow_consumer = work / "narrow-consumer"
            (narrow_consumer / "Sources" / "Smoke").mkdir(parents=True)
            dependency_path = f'path: "../{source.name}"'
            consumer_manifest = (consumer / "Package.swift").read_text()
            if consumer_manifest.count(dependency_path) != 1:
                raise RuntimeError("Expected one pugixml fixture dependency")
            (narrow_consumer / "Package.swift").write_text(
                consumer_manifest.replace(dependency_path, f'path: "../{narrow.name}"'))
            (narrow_consumer / "Sources" / "Smoke" / "main.swift").write_text(
                (source_dir / "main.swift").read_text())
            for configuration in ("debug", "release"):
                subprocess.run(["swift", "run", "--package-path", str(narrow_consumer),
                                "-c", configuration, "Smoke"], env=env, check=True)
            print("PASS: pugixml narrows the target to its shared source and public header directory",
                  flush=True)
            verify_narrow_pugixml_private_link(work, original, saved_cmakelists, converter, args, env)
            verify_narrow_pugixml_public_link(work, original, converter, args, env)
            verify_narrow_pugixml_public_link(work, original, converter, args, env, standard=20)
            verify_scoped_private_pugixml(work, original, converter, env)
            verify_shared_private_pugixml_reference(work, original, converter, env)
            verify_nested_private_pugixml_reference(work, original, converter, env)
        if key == "xxhash":
            verify_scoped_private_xxhash(work, original, converter, env)
            verify_nested_private_xxhash_products(work, original, converter, env)
        if key == "zziplib-package":
            check_zlib_pin(consumer, mapped_revision)
            print("PASS: ZZIPlib resolved and used the mapped zlib source package", flush=True)
        if key == "zlib":
            verify_tagged_zlib(work, source, consumer, env)


if __name__ == "__main__":
    cases = sys.argv[1:] or list(CASES)
    with ThreadPoolExecutor(max_workers=3) as pool:
        list(pool.map(verify, cases))
