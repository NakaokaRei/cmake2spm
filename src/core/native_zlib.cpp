#include "native_zlib.hpp"
#include "files.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <cstdlib>

namespace cmake2spm {
namespace {
Json zlib_configured_graph(const fs::path &build, const std::string &requested, bool *has_zlib) {
    const auto reply = build / ".cmake/api/v1/reply";
    std::string generator;
    auto configuration = read_configuration(reply, requested, &generator);
    Json targets = Json::object();
    for (const auto *key : {"targets", "abstractTargets"}) {
        for (auto &entry : configuration[key]) {
            auto target = read_reply(reply_file(reply, entry));
            const auto id = entry.at("id").get<std::string>();
            if (target.at("id") != id || targets.contains(id))
                fail("Ambiguous native zlib replay target.");
            // CMake inserts build-directory rpaths when an executable links
            // an in-tree shared library. Different temporary build roots are
            // expected; compare only the generated rpath relative to each
            // root, preserving every suffix, external path and other flag.
            // User-authored fragments (which carry a backtrace) are unchanged.
            if (target.contains("link")) {
                auto &fragments = target["link"]["commandFragments"];
                for (auto &fragment : fragments) {
                    if (fragment.value("role", "") != "libraries" || fragment.contains("backtrace")) continue;
                    auto value = fragment.value("fragment", "");
                    constexpr const char *prefix = "-Wl,-rpath,";
                    if (value.rfind(prefix, 0) != 0) continue;
                    const auto root = build.generic_string();
                    Json paths = Json::array();
                    std::size_t start = std::char_traits<char>::length(prefix);
                    while (true) {
                        const auto end = value.find(':', start);
                        const auto path = value.substr(start, end - start);
                        if (path == root || path.rfind(root + "/", 0) == 0)
                            paths.push_back(Json{{"relativeToBuild", path.substr(root.size())}});
                        else paths.push_back(path);
                        if (end == std::string::npos) break;
                        start = end + 1;
                    }
                    fragment["fragment"] = Json{{"generatedRpath", paths}};
                }
            }
            if (target.contains("dependencies"))
                std::sort(target["dependencies"].begin(), target["dependencies"].end());
            targets[id] = std::move(target);
            entry.erase("jsonFile");
        }
    }
    if (has_zlib) *has_zlib = has_linked_native_zlib(targets);
    for (auto &directory : configuration["directories"]) directory.erase("jsonFile");
    return Json{{"generator", generator}, {"configuration", configuration}, {"targets", targets}};
}
} // namespace

bool has_linked_native_zlib(const Json &targets) {
    // A Find module can create an unused imported target even when the
    // project links a raw library path or does not use zlib at all.
    // Only run the native import probe when a named link actually refers
    // to that target. Raw fragments still take their usual conversion path.
    for (const auto &[id, imported] : targets.items()) {
        if (!plain_imported_zlib(imported)) continue;
        for (const auto &consumer : targets) {
            for (const auto *key : {"linkLibraries", "interfaceLinkLibraries"}) {
                for (const auto &edge : consumer.value(key, Json::array())) {
                    if (edge.value("id", "") == id) return true;
                }
            }
        }
    }
    return false;
}

bool configured_native_zlib_candidate(const fs::path &build, const std::string &requested) {
    try {
        bool has_zlib = false;
        (void)zlib_configured_graph(build, requested, &has_zlib);
        return has_zlib;
    } catch (const std::exception &) { return false; }
}

void require_matching_native_zlib_graphs(const fs::path &normal, const fs::path &probed,
                                         const std::string &requested) {
    if (zlib_configured_graph(normal, requested, nullptr) != zlib_configured_graph(probed, requested, nullptr))
        fail("Normal CMake target graph differs from the native zlib probe replay.");
}

namespace {
// A static library's File API graph does not expose IMPORTED_LOCATION.
// Compare expanded target property writes in the original and inspected
// configure, and accept only writes by CMake's own FindZLIB module.
Json native_zlib_import_writes(const fs::path &trace, const fs::path &module) {
    const auto reject = [] {
        fail("Unsupported imported CMake dependency: ZLIB::ZLIB. Native zlib import properties are not proven.");
    };
    if (!fs::is_regular_file(trace) || fs::file_size(trace) > 128 * 1024 * 1024) reject();
    std::ifstream input(trace);
    Json writes = Json::array();
    std::string line;
    bool created = false;
    while (std::getline(input, line)) {
        const auto event = Json::parse(line, nullptr, false);
        if (!event.is_object()) reject();
        if (event.contains("version")) continue;
        const auto command = event.value("cmd", "");
        const auto args = event.value("args", Strings{});
        if (args.empty()) continue;
        auto target_list_contains_zlib = [](const std::string &value) {
            for (std::size_t start = 0; start < value.size();) {
                const auto end = value.find(';', start);
                if (value.substr(start, end - start) == "ZLIB::ZLIB") return true;
                if (end == std::string::npos) break;
                start = end + 1;
            }
            return false;
        };
        bool writes_target = false;
        if (command == "set_target_properties") {
            for (auto it = args.begin(); it != args.end() && *it != "PROPERTIES"; ++it)
                writes_target |= target_list_contains_zlib(*it);
        } else if (command == "set_property" && args.front() == "TARGET") {
            for (auto it = args.begin() + 1; it != args.end() && *it != "PROPERTY"; ++it)
                writes_target |= target_list_contains_zlib(*it);
        } else if (command == "add_library" || command.rfind("target_", 0) == 0) {
            writes_target = args.front() == "ZLIB::ZLIB";
        }
        if (!writes_target) continue;
        if (fs::weakly_canonical(event.at("file").get<std::string>()) != module) reject();
        if (command == "add_library") {
            if (created || args != Strings{"ZLIB::ZLIB", "UNKNOWN", "IMPORTED"}) reject();
            created = true;
        } else if (!created || (command != "set_target_properties" && command != "set_property")) {
            reject();
        }
        writes.push_back(Json{{"command", command}, {"args", args}});
    }
    if (input.bad() || !created || writes.size() < 3) reject();
    return writes;
}
} // namespace

void require_matching_native_zlib_imports(const fs::path &normal_trace, const fs::path &probe_trace,
                                          const fs::path &build, const std::string &requested) {
    const auto reply = build / ".cmake/api/v1/reply";
    auto configuration = read_configuration(reply, requested);
    fs::path module;
    for (const auto &entry : configuration["abstractTargets"]) {
        const auto target = read_reply(reply_file(reply, entry));
        if (!plain_imported_zlib(target)) continue;
        const auto &graph = target.at("backtraceGraph");
        const auto &node = graph.at("nodes").at(target.at("backtrace").get<std::size_t>());
        const auto path = fs::weakly_canonical(graph.at("files").at(node.at("file").get<std::size_t>()).get<std::string>());
        if (!module.empty() && module != path)
            fail("Unsupported imported CMake dependency: ZLIB::ZLIB. Ambiguous FindZLIB provenance.");
        module = path;
    }
    if (module.empty() || native_zlib_import_writes(normal_trace, module) != native_zlib_import_writes(probe_trace, module))
        fail("Unsupported imported CMake dependency: ZLIB::ZLIB. Normal native zlib import differs from probe replay.");
}

namespace {
constexpr char native_zlib_probe_script[] = R"cmake(
function(_cmake2spm_probe_native_zlib)
  if(NOT TARGET ZLIB::ZLIB OR CMAKE_CROSSCOMPILING OR
     NOT CMAKE_SYSTEM_NAME STREQUAL CMAKE_HOST_SYSTEM_NAME OR
     NOT CMAKE_SYSTEM_PROCESSOR STREQUAL CMAKE_HOST_SYSTEM_PROCESSOR)
    return()
  endif()
  foreach(_key IN ITEMS CMAKE_TOOLCHAIN_FILE CMAKE_SYSROOT CMAKE_SYSROOT_COMPILE
      CMAKE_SYSROOT_LINK CMAKE_C_COMPILER_TARGET CMAKE_CXX_COMPILER_TARGET)
    if(DEFINED ${_key} AND NOT "${${_key}}" STREQUAL "")
      return()
    endif()
  endforeach()
  set(_sdk "")
  if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    if(NOT CMAKE_C_COMPILER_ID STREQUAL "AppleClang")
      return()
    endif()
    execute_process(COMMAND /usr/bin/xcrun --sdk macosx --show-sdk-path
      OUTPUT_VARIABLE _sdk OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE _status ERROR_QUIET)
    if(NOT _status EQUAL 0 OR NOT IS_ABSOLUTE "${_sdk}")
      return()
    endif()
    if(CMAKE_OSX_SYSROOT AND NOT CMAKE_OSX_SYSROOT STREQUAL "macosx")
      file(REAL_PATH "${CMAKE_OSX_SYSROOT}" _actual_sdk)
      file(REAL_PATH "${_sdk}" _expected_sdk)
      if(NOT _actual_sdk STREQUAL _expected_sdk)
        return()
      endif()
    endif()
    if(CMAKE_OSX_ARCHITECTURES AND NOT CMAKE_OSX_ARCHITECTURES STREQUAL CMAKE_HOST_SYSTEM_PROCESSOR)
      return()
    endif()
    if(CMAKE_OSX_DEPLOYMENT_TARGET)
      return()
    endif()
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(NOT CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang)$")
      return()
    endif()
    set(_native_headers FALSE)
    foreach(_include IN LISTS CMAKE_C_IMPLICIT_INCLUDE_DIRECTORIES)
      if(IS_DIRECTORY "${_include}")
        file(REAL_PATH "${_include}" _canonical)
        if(_canonical STREQUAL "/usr/include")
          set(_native_headers TRUE)
        endif()
      endif()
    endforeach()
    if(NOT _native_headers)
      return()
    endif()
  else()
    return()
  endif()
  get_property(_imported TARGET ZLIB::ZLIB PROPERTY IMPORTED)
  get_property(_type TARGET ZLIB::ZLIB PROPERTY TYPE)
  if(NOT _imported OR NOT _type STREQUAL "UNKNOWN_LIBRARY")
    return()
  endif()
  set(_unsupported "")
  foreach(_property IN ITEMS INTERFACE_COMPILE_DEFINITIONS INTERFACE_COMPILE_OPTIONS
      INTERFACE_COMPILE_FEATURES INTERFACE_LINK_LIBRARIES INTERFACE_LINK_OPTIONS
      INTERFACE_LINK_DIRECTORIES INTERFACE_LINK_DEPENDS INTERFACE_SOURCES
      INTERFACE_PRECOMPILE_HEADERS INTERFACE_POSITION_INDEPENDENT_CODE
      INTERFACE_SYSTEM_INCLUDE_DIRECTORIES INTERFACE_HEADER_SETS
      INTERFACE_LINK_LIBRARIES_DIRECT INTERFACE_LINK_LIBRARIES_DIRECT_EXCLUDE
      COMPATIBLE_INTERFACE_BOOL COMPATIBLE_INTERFACE_STRING COMPATIBLE_INTERFACE_NUMBER_MIN
      COMPATIBLE_INTERFACE_NUMBER_MAX TRANSITIVE_COMPILE_PROPERTIES TRANSITIVE_LINK_PROPERTIES
      IMPORTED_LINK_INTERFACE_LIBRARIES IMPORTED_LINK_DEPENDENT_LIBRARIES
      IMPORTED_NO_SONAME IMPORTED_SONAME IMPORTED_IMPLIB IMPORTED_LIBNAME)
    # Reject even configuration-dependent properties rather than guessing how
    # they affect the imported library in other build configurations.
    get_property(_value TARGET ZLIB::ZLIB PROPERTY "${_property}")
    string(APPEND _unsupported "${_value}")
    get_property(_configurations TARGET ZLIB::ZLIB PROPERTY IMPORTED_CONFIGURATIONS)
    foreach(_config IN LISTS _configurations)
      string(TOUPPER "${_config}" _config)
      get_property(_value TARGET ZLIB::ZLIB PROPERTY "${_property}_${_config}")
      string(APPEND _unsupported "${_value}")
    endforeach()
  endforeach()
  if(NOT _unsupported STREQUAL "")
    return()
  endif()
  # All imported configurations must resolve to the same installed library.
  # SwiftPM cannot express a debug/release choice of unrelated binary files.
  get_property(_configs TARGET ZLIB::ZLIB PROPERTY IMPORTED_CONFIGURATIONS)
  list(APPEND _configs ${CMAKE_CONFIGURATION_TYPES} "${CMAKE_BUILD_TYPE}" DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  list(REMOVE_DUPLICATES _configs)
  get_property(_locations TARGET ZLIB::ZLIB PROPERTY IMPORTED_LOCATION)
  foreach(_config IN LISTS _configs)
    string(TOUPPER "${_config}" _config)
    get_property(_location TARGET ZLIB::ZLIB PROPERTY "IMPORTED_LOCATION_${_config}")
    if(NOT _location STREQUAL "")
      list(APPEND _locations "${_location}")
    endif()
  endforeach()
  list(REMOVE_ITEM _locations "")
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/cmake2spm-native-zlib/$<CONFIG>/zlib.txt"
    CONTENT "$<TARGET_FILE:ZLIB::ZLIB>\n$<TARGET_PROPERTY:ZLIB::ZLIB,INTERFACE_INCLUDE_DIRECTORIES>\n${CMAKE_ROOT}\n${CMAKE_LIBRARY_ARCHITECTURE}\n${_sdk}\n${_locations}\n")
endfunction()
cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _cmake2spm_probe_native_zlib)
)cmake";
}

std::optional<fs::path> inert_native_zlib_probe_metadata(const fs::path &build) {
    const auto script = build / "cmake2spm-native-zlib.cmake";
    // This script was emitted by the converter, but configure may have
    // replaced it. Only an unchanged, canonical file from an inert probe
    // is unrelated build metadata, never a generated compilation input.
    if (script != fs::weakly_canonical(script) || !fs::is_regular_file(script) ||
        fs::file_size(script) != sizeof(native_zlib_probe_script) - 1 ||
        exists_any(build / "cmake2spm-native-zlib")) return {};
    std::ifstream stream(script, std::ios::binary);
    const std::string contents{std::istreambuf_iterator<char>(stream), {}};
    if (stream.bad() || contents != native_zlib_probe_script) return {};
    return script;
}

bool add_native_zlib_probe(const fs::path &build, Strings &defines) {
    if (const auto *existing = std::getenv("CMAKE_PROJECT_TOP_LEVEL_INCLUDES"); existing && *existing) return false;
    for (const auto &define : defines)
        if (define.substr(0, define.find_first_of(":=")) == "CMAKE_PROJECT_TOP_LEVEL_INCLUDES")
            return false;
#if !defined(__linux__) && !defined(__APPLE__)
    return false;
#else
    const auto script = build / "cmake2spm-native-zlib.cmake";
    create_file(script, native_zlib_probe_script);
    defines.push_back("CMAKE_PROJECT_TOP_LEVEL_INCLUDES:FILEPATH=" + script.string());
    return true;
#endif
}

fs::path verify_native_zlib(const Json &target, const fs::path &build, const std::string &configuration) {
    const auto reject = [] {
        fail("Unsupported imported CMake dependency: ZLIB::ZLIB. Automatic linking requires the native toolchain zlib from FindZLIB; use --system-zlib or an explicit mapping for other cases.");
    };
    if (!plain_imported_zlib(target)) reject();
    const fs::path config(configuration);
    if (config.has_parent_path() || config == "." || config == "..") reject();
    const auto evidence = build / "cmake2spm-native-zlib" / config / "zlib.txt";
    if (!fs::is_regular_file(evidence) || fs::weakly_canonical(evidence) != evidence) reject();
    std::ifstream stream(evidence);
    std::string library, includes, cmake_root, arch, sdk, locations;
    if (!std::getline(stream, library) || !std::getline(stream, includes) ||
        !std::getline(stream, cmake_root) || !std::getline(stream, arch) ||
        !std::getline(stream, sdk) || !std::getline(stream, locations) || stream.peek() != std::char_traits<char>::eof() || stream.bad())
        reject();
    const auto &graph = target.at("backtraceGraph");
    const auto &node = graph.at("nodes").at(target.at("backtrace").get<std::size_t>());
    const fs::path module = graph.at("files").at(node.at("file").get<std::size_t>()).get<std::string>();
    const fs::path path(library), headers(includes), cmake(cmake_root);
    if (!cmake.is_absolute() ||
        fs::weakly_canonical(module) != fs::weakly_canonical(cmake / "Modules/FindZLIB.cmake") ||
        !path.is_absolute() || !headers.is_absolute() || includes.find(';') != std::string::npos ||
        !fs::is_regular_file(path) || !fs::is_regular_file(headers / "zlib.h"))
        reject();
    if (locations.empty()) reject();
    for (std::size_t start = 0; start < locations.size();) {
        const auto end = locations.find(';', start);
        const fs::path location(locations.substr(start, end - start));
        if (!location.is_absolute() || !fs::is_regular_file(location) ||
            fs::canonical(location) != fs::canonical(path)) reject();
        if (end == std::string::npos) break;
        start = end + 1;
    }
    const auto public_includes = target.value("interfaceIncludes", Json::array());
    if (public_includes.size() != 1 || !public_includes.front().value("isSystem", false) ||
        public_includes.front().contains("languages") ||
        fs::weakly_canonical(public_includes.front().at("path").get<std::string>()) != fs::canonical(headers))
        reject();
#if defined(__linux__)
    const auto actual = fs::canonical(path);
    const auto lib = fs::canonical("/usr/lib");
#if defined(__x86_64__)
    const auto expected_arch = "x86_64-linux-gnu";
#elif defined(__aarch64__)
    const auto expected_arch = "aarch64-linux-gnu";
#else
    const auto expected_arch = "";
#endif
    if (fs::canonical(headers) == fs::canonical("/usr/include") && path.filename() == "libz.so" &&
        (actual.parent_path() == lib || (arch == expected_arch && actual.parent_path() == lib / arch)) &&
        actual.filename().string().rfind("libz.so.", 0) == 0)
        return fs::canonical(headers);
#elif defined(__APPLE__)
    const fs::path sdk_path(sdk);
    if (sdk_path.is_absolute() && fs::is_regular_file(sdk_path / "usr/lib/libz.tbd") &&
        fs::canonical(path) == fs::canonical(sdk_path / "usr/lib/libz.tbd") &&
        fs::canonical(headers) == fs::canonical(sdk_path / "usr/include"))
        return fs::canonical(headers);
#endif
    reject();
    return {};
}

bool direct_private_native_zlib_edge(const Json &consumer, const Json &edge) {
    if (!edge.contains("id") || edge.contains("fragment") || !is_direct_link(consumer, edge) ||
        consumer.value("type", "") != "STATIC_LIBRARY") return false;
    const auto same = [&](const Json &other) {
        return other.value("id", "") == edge.at("id") && other.contains("backtrace") &&
               other.at("backtrace") == edge.at("backtrace") &&
               !other.contains("fragment") && !other.contains("fromDependency");
    };
    const auto links = consumer.value("linkLibraries", Json::array());
    const auto compile = consumer.value("compileDependencies", Json::array());
    if (compile.size() != 1 || !same(compile.front()) ||
        links != consumer.value("interfaceLinkLibraries", Json::array()) ||
        std::count_if(links.begin(), links.end(), same) != 1) return false;
    std::set<std::string> system_fragments;
    for (const auto &link : links) {
        if (same(link)) continue;
        // The existing fragment translator already handles the native math
        // and (on Linux) dynamic loader libraries. Prove these are direct
        // entries in the same static link interface, in the original order.
        if (link.contains("id") || !is_direct_link(consumer, link)) return false;
        auto name = link.value("fragment", "");
        if (name == "-lm") name = "m";
#if defined(__linux__)
        if (name == "-ldl") name = "dl";
        if (name != "m" && name != "dl") return false;
#else
        if (name != "m") return false;
#endif
        if (!system_fragments.insert(name).second) return false;
    }
    for (const auto *key : {"interfaceCompileDependencies", "dependencies", "orderDependencies", "objectDependencies"})
        if (populated(consumer, key)) return false;
    return true;
}
} // namespace cmake2spm
