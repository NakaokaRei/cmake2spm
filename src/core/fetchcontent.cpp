#include "fetchcontent.hpp"
#include "cmake.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <regex>
#include <set>

namespace cmake2spm {

namespace {

bool contains_explicit_archive(const fs::path &source, const std::vector<fs::path> &archives) {
    return std::any_of(archives.begin(), archives.end(), [&](const auto &archive) {
        return within(source, archive);
    });
}

// Observe the effective declaration without fulfilling it: CMake performs the
// actual download, checksum verification, extraction, and add_subdirectory.
constexpr const char *provider = R"cmake(
if(CMAKE_VERSION VERSION_LESS 4.2)
  message(FATAL_ERROR "--auto-fetchcontent requires CMake 4.2+")
endif()
if(NOT CMAKE_PROJECT_TOP_LEVEL_INCLUDES STREQUAL CMAKE_CURRENT_LIST_FILE)
  message(FATAL_ERROR "--auto-fetchcontent cannot replace existing top-level CMake includes")
endif()
function(_cmake2spm_observe method name)
  if(NOT name MATCHES "^[A-Za-z][A-Za-z0-9_]*$")
    message(FATAL_ERROR "Unsupported FetchContent name for automatic staging")
  endif()
  string(TOLOWER "${name}" lower)
  set(seen "${CMAKE_BINARY_DIR}/cmake2spm-fetch-name")
  get_property(names GLOBAL PROPERTY _cmake2spm_fetch_names)
  # Reject duplicate keys before parsing; otherwise the two CMake parsers
  # might not agree about which value is effective.
  set(keywords)
  math(EXPR last "${ARGC} - 1")
  foreach(i RANGE 2 "${last}")
    set(token "${ARGV${i}}")
    if(token MATCHES "^(URL|URL_HASH|SOURCE_DIR|BINARY_DIR|SOURCE_SUBDIR|DOWNLOAD_EXTRACT_TIMESTAMP|GIT_REPOSITORY|GIT_TAG|GIT_SUBMODULES|GIT_SUBMODULES_RECURSE)$")
      if(token IN_LIST keywords)
        message(FATAL_ERROR "--auto-fetchcontent cannot use duplicate declaration keys")
      endif()
      list(APPEND keywords "${token}")
    endif()
  endforeach()
  # CMake can insert this separator between default paths and declared arguments.
  cmake_parse_arguments(PARSE_ARGV 2 dep
    "EXTERNALPROJECT_INTERNAL_ARGUMENT_SEPARATOR"
    "SOURCE_DIR;BINARY_DIR;SOURCE_SUBDIR;DOWNLOAD_EXTRACT_TIMESTAMP;URL;URL_HASH;GIT_REPOSITORY;GIT_TAG;GIT_SUBMODULES;GIT_SUBMODULES_RECURSE" "")
  if(dep_UNPARSED_ARGUMENTS OR dep_KEYWORDS_MISSING_VALUES)
    message(FATAL_ERROR "--auto-fetchcontent does not support custom download options")
  endif()
  if("SOURCE_SUBDIR" IN_LIST keywords)
    if(NOT dep_SOURCE_SUBDIR MATCHES "^([A-Za-z0-9_][A-Za-z0-9_.-]*/)*[A-Za-z0-9_][A-Za-z0-9_.-]*$")
      message(FATAL_ERROR "Automatic FetchContent discovery requires a canonical relative SOURCE_SUBDIR")
    endif()
  endif()
  set(observation "${name}")
  set(git_observation "")
  if("GIT_REPOSITORY" IN_LIST keywords OR "GIT_TAG" IN_LIST keywords
     OR "GIT_SUBMODULES" IN_LIST keywords OR "GIT_SUBMODULES_RECURSE" IN_LIST keywords)
    string(LENGTH "${dep_GIT_TAG}" commit_length)
    if("URL" IN_LIST keywords OR "URL_HASH" IN_LIST keywords OR "DOWNLOAD_EXTRACT_TIMESTAMP" IN_LIST keywords
       OR NOT dep_GIT_REPOSITORY MATCHES "^https://[A-Za-z0-9.-]+/[A-Za-z0-9/_.+~-]+[.]git$"
       OR NOT dep_GIT_TAG MATCHES "^[0-9a-fA-F]+$" OR NOT commit_length EQUAL 40)
      message(FATAL_ERROR "--auto-fetchcontent Git requires one HTTPS Git URL and a full commit SHA")
    endif()
    if(NOT "GIT_SUBMODULES" IN_LIST keywords OR NOT "${dep_GIT_SUBMODULES}" STREQUAL ""
       OR ("GIT_SUBMODULES_RECURSE" IN_LIST keywords AND NOT "${dep_GIT_SUBMODULES_RECURSE}" STREQUAL "FALSE"))
      message(FATAL_ERROR "--auto-fetchcontent Git requires explicit GIT_SUBMODULES \"\" and no recursion")
    endif()
    string(TOLOWER "${dep_GIT_TAG}" git_commit)
    set(observation "${name}|${git_commit}|${dep_GIT_REPOSITORY}")
    set(git_observation "${observation}")
    string(SHA256 identity "git|${git_commit}|${dep_GIT_REPOSITORY}|${dep_SOURCE_SUBDIR}")
  else()
    string(LENGTH "${dep_URL_HASH}" hash_length)
    if(NOT dep_URL MATCHES "^https://[A-Za-z0-9.-]+/[A-Za-z0-9/_.%+~-]+$"
       OR NOT dep_URL_HASH MATCHES "^SHA256=[0-9a-fA-F]+$" OR NOT hash_length EQUAL 71)
      message(FATAL_ERROR "--auto-fetchcontent requires a single HTTPS URL and a SHA256 URL_HASH with no custom download options")
    endif()
    string(SHA256 identity "archive|${dep_URL}|${dep_URL_HASH}|${dep_DOWNLOAD_EXTRACT_TIMESTAMP}|${dep_SOURCE_SUBDIR}")
  endif()
  set(base "${CMAKE_BINARY_DIR}/_deps")
  if(NOT FETCHCONTENT_BASE_DIR STREQUAL base
     OR NOT dep_SOURCE_DIR STREQUAL "${base}/${lower}-src"
     OR NOT dep_BINARY_DIR STREQUAL "${base}/${lower}-build"
     OR IS_SYMLINK "${dep_SOURCE_DIR}" OR IS_SYMLINK "${dep_BINARY_DIR}"
     OR FETCHCONTENT_FULLY_DISCONNECTED OR FETCHCONTENT_UPDATES_DISCONNECTED
     OR (_cmake2spm_normal_resolution AND DEFINED FETCHCONTENT_TRY_FIND_PACKAGE_MODE
         AND NOT FETCHCONTENT_TRY_FIND_PACKAGE_MODE STREQUAL "OPT_IN")
     OR (_cmake2spm_normal_resolution AND DEFINED CMAKE_TLS_VERIFY AND NOT CMAKE_TLS_VERIFY)
     OR (NOT _cmake2spm_normal_resolution AND
         (NOT FETCHCONTENT_TRY_FIND_PACKAGE_MODE STREQUAL "NEVER" OR NOT CMAKE_TLS_VERIFY)))
    message(FATAL_ERROR "--auto-fetchcontent requires fresh default FetchContent paths and acquisition settings")
  endif()
  include(FetchContent)
  FetchContent_GetProperties("${name}" POPULATED was_populated
    SOURCE_DIR materialized_source BINARY_DIR materialized_build)
  if(lower IN_LIST names)
    get_property(previous GLOBAL PROPERTY "_cmake2spm_fetch_identity_${lower}")
    if(NOT previous STREQUAL identity OR NOT was_populated
       OR NOT materialized_source STREQUAL dep_SOURCE_DIR
       OR NOT materialized_build STREQUAL dep_BINARY_DIR
       OR NOT IS_DIRECTORY "${dep_SOURCE_DIR}"
       OR NOT IS_DIRECTORY "${dep_BINARY_DIR}"
       OR IS_SYMLINK "${dep_SOURCE_DIR}/CMakeLists.txt")
      message(FATAL_ERROR "--auto-fetchcontent repeated request does not match a verified dependency")
    endif()
    return()
  endif()
  if(was_populated)
    message(FATAL_ERROR "--auto-fetchcontent cannot use a previously populated dependency")
  endif()
  if(EXISTS "${dep_SOURCE_DIR}" OR EXISTS "${dep_BINARY_DIR}")
    message(FATAL_ERROR "--auto-fetchcontent requires fresh default FetchContent paths and acquisition settings")
  endif()
  set_property(GLOBAL PROPERTY "_cmake2spm_fetch_identity_${lower}" "${identity}")
  set_property(GLOBAL APPEND PROPERTY _cmake2spm_fetch_names "${lower}")
  set_property(GLOBAL PROPERTY "_cmake2spm_fetch_subdir_${lower}" "${dep_SOURCE_SUBDIR}")
  if(_cmake2spm_normal_resolution)
    file(APPEND "${seen}" "${name}|${dep_SOURCE_SUBDIR}\n")
    if(NOT git_observation STREQUAL "")
      file(APPEND "${CMAKE_BINARY_DIR}/cmake2spm-fetch-git" "${git_observation}\n")
    endif()
  else()
    file(APPEND "${seen}" "${observation}\n")
    if(NOT "${dep_SOURCE_SUBDIR}" STREQUAL "")
      file(APPEND "${CMAKE_BINARY_DIR}/cmake2spm-fetch-subdir" "${name}|${dep_SOURCE_SUBDIR}\n")
    endif()
  endif()
endfunction()
cmake_language(SET_DEPENDENCY_PROVIDER _cmake2spm_observe
  SUPPORTED_METHODS FETCHCONTENT_MAKEAVAILABLE_SERIAL)
if(_cmake2spm_normal_resolution)
  function(_cmake2spm_require_materialized)
    include(FetchContent)
    get_property(names GLOBAL PROPERTY _cmake2spm_fetch_names)
    foreach(name IN LISTS names)
      FetchContent_GetProperties("${name}" POPULATED populated SOURCE_DIR source BINARY_DIR build)
      set(base "${CMAKE_BINARY_DIR}/_deps")
      get_property(subdir GLOBAL PROPERTY "_cmake2spm_fetch_subdir_${name}")
      set(cmake_source "${source}")
      if(NOT subdir STREQUAL "")
        string(APPEND cmake_source "/${subdir}")
      endif()
      file(REAL_PATH "${cmake_source}" canonical_subdir)
      if(NOT populated OR NOT source STREQUAL "${base}/${name}-src"
         OR NOT build STREQUAL "${base}/${name}-build"
         OR NOT IS_DIRECTORY "${source}" OR NOT IS_DIRECTORY "${build}"
         OR IS_SYMLINK "${source}" OR IS_SYMLINK "${build}"
         OR NOT canonical_subdir STREQUAL cmake_source
         OR NOT EXISTS "${cmake_source}/CMakeLists.txt" OR IS_SYMLINK "${cmake_source}/CMakeLists.txt")
        message(FATAL_ERROR "Normal CMake resolution did not acquire a supported source dependency")
      endif()
    endforeach()
  endfunction()
  cmake_language(DEFER CALL _cmake2spm_require_materialized)
endif()
)cmake";

} // namespace

std::optional<fs::path> resolved_fetch_cmake_source(const fs::path &source_root,
    const fs::path &build_root, const fs::path &target_source, const fs::path &target_build) {
    if (!within(source_root, target_source) || !within(build_root, target_build))
        return std::nullopt;
    for (const auto &path : {source_root, build_root, target_source, target_build})
        if (!fs::is_directory(fs::symlink_status(path)) || path != fs::canonical(path))
            return std::nullopt;
    auto entry = target_source;
    if (target_build != build_root) {
        const auto suffix = target_build.lexically_relative(build_root);
        if (!std::regex_match(suffix.generic_string(),
            std::regex("([A-Za-z0-9_][A-Za-z0-9_.-]*/)*[A-Za-z0-9_][A-Za-z0-9_.-]*")))
            return std::nullopt;
        // Each nested source folder must correspond to the same binary
        // folder. Reject add_subdirectory(source unrelated_binary_dir).
        std::vector<fs::path> components(suffix.begin(), suffix.end());
        for (auto it = components.rbegin(); it != components.rend(); ++it) {
            if (entry == source_root || entry.filename() != *it) return std::nullopt;
            entry = entry.parent_path();
        }
    }
    if (!within(source_root, entry) ||
        !fs::is_regular_file(fs::symlink_status(entry / "CMakeLists.txt")) ||
        !fs::is_regular_file(fs::symlink_status(target_source / "CMakeLists.txt")))
        return std::nullopt;
    return entry;
}

std::map<std::string, fs::path> observe_normal_fetchcontent(const fs::path &root,
                                                           const fs::path &build, const Strings &defines, FetchSubdirs &subdirs,
                                                           FetchGitPins &git_pins) {
    const auto script = build / "observe-normal-fetch.cmake";
    create_file(script, std::string("set(_cmake2spm_normal_resolution TRUE)\n") + provider);
    auto settings = defines;
    settings.push_back("CMAKE_PROJECT_TOP_LEVEL_INCLUDES:FILEPATH=" + script.string());
    configure(root, build, settings, true);
    std::ifstream observation(build / "cmake2spm-fetch-name");
    if (!observation) fail("No supported FetchContent requests were observed in the normal configuration.");
    std::map<std::string, fs::path> result;
    for (std::string row; std::getline(observation, row);) {
        const auto divider = row.find('|');
        if (divider == std::string::npos) fail("Invalid FetchContent subdirectory observation.");
        auto name = row.substr(0, divider);
        const auto subdir = row.substr(divider + 1);
        if (!subdir.empty() &&
            !std::regex_match(subdir, std::regex("([A-Za-z0-9_][A-Za-z0-9_.-]*/)*[A-Za-z0-9_][A-Za-z0-9_.-]*")))
            fail("Invalid FetchContent subdirectory observation.");
        if (!std::regex_match(name, std::regex("[A-Za-z][A-Za-z0-9_]*")))
            fail("Invalid FetchContent source observation.");
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const auto path = build / "_deps" / (name + "-src");
        if (path != fs::canonical(path) || !fs::is_directory(path) ||
            !result.emplace(name, path).second || !subdirs.emplace(name, fs::path(subdir)).second)
            fail("Invalid or duplicate materialized FetchContent source.");
    }
    if (!observation.eof() || result.empty())
        fail("No supported FetchContent source requests were observed.");
    const auto git_record = build / "cmake2spm-fetch-git";
    if (exists_any(git_record)) {
        if (!fs::is_regular_file(fs::symlink_status(git_record)))
            fail("Invalid normal FetchContent Git observation.");
        std::ifstream git_reader(git_record);
        static const std::regex git_row(R"(^([A-Za-z][A-Za-z0-9_]*)[|]([0-9a-f]{40})[|](https://[A-Za-z0-9.-]+/[A-Za-z0-9/_.+~-]+[.]git)$)");
        for (std::string row; std::getline(git_reader, row);) {
            std::smatch fields;
            if (!std::regex_match(row, fields, git_row))
                fail("Invalid normal FetchContent Git observation.");
            auto name = fields[1].str();
            for (auto &c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (!result.count(name) || !git_pins.emplace(name, std::make_pair(fields[2].str(), fields[3].str())).second)
                fail("Invalid or duplicate normal FetchContent Git observation.");
        }
        if (!git_reader.eof() || git_pins.empty()) fail("Invalid normal FetchContent Git observation.");
    }
    return result;
}

Strings acquire_fetchcontent(const fs::path &root, const fs::path &cmake_root, const Strings &defines,
                              const std::vector<fs::path> &explicit_archives, FetchSubdirs &subdirs) {
    if (cmake_root != root)
        fail("--auto-fetchcontent requires a root CMakeLists.txt.");
    if (const auto *toolchain = std::getenv("CMAKE_TOOLCHAIN_FILE"); toolchain && *toolchain)
        fail("--auto-fetchcontent cannot be combined with a CMake toolchain file.");
    const auto destination = root / "SwiftPMFetchContent";
    if (exists_any(destination))
        fail("SwiftPMFetchContent already exists; refusing to overwrite it.");
    const std::regex override_key(
        R"(^[ \t]*(FETCHCONTENT_|CMAKE_PROJECT_|CMAKE_TOOLCHAIN_FILE[:=]|CMAKE_TLS_|CMAKE_NETRC|CMAKE_POLICY_.*CMP0168))");
    for (const auto &define : defines)
        if (std::regex_search(define, override_key))
            fail("--auto-fetchcontent cannot be combined with CMake acquisition or project hook overrides.");

    const TempDirectory acquire;
    const auto scratch = fs::canonical(acquire.path);
    if (scratch.string().find(';') != std::string::npos)
        fail("--auto-fetchcontent cannot use semicolons in CMake paths.");
    const auto include = scratch / "observe-fetch.cmake";
    const auto base = scratch / "_deps";
    create_file(include, std::string("set(_cmake2spm_normal_resolution FALSE)\n") + provider);
    auto settings = defines;
    settings.push_back("CMAKE_PROJECT_TOP_LEVEL_INCLUDES:FILEPATH=" + include.string());
    settings.push_back("FETCHCONTENT_BASE_DIR:PATH=" + base.string());
    settings.push_back("FETCHCONTENT_TRY_FIND_PACKAGE_MODE:STRING=NEVER");
    settings.push_back("FETCHCONTENT_FULLY_DISCONNECTED:BOOL=OFF");
    settings.push_back("FETCHCONTENT_UPDATES_DISCONNECTED:BOOL=OFF");
    settings.push_back("CMAKE_TLS_VERIFY:BOOL=ON");
    configure(root, scratch, settings, true);
    const auto record = scratch / "cmake2spm-fetch-name";
    const auto subdir_record = scratch / "cmake2spm-fetch-subdir";
    if (exists_any(subdir_record)) {
        if (!fs::is_regular_file(fs::symlink_status(subdir_record)))
            fail("Invalid FetchContent source subdirectory observation.");
        std::ifstream subdir_reader(subdir_record);
        for (std::string row; std::getline(subdir_reader, row);) {
            const auto divider = row.find('|');
            if (divider == std::string::npos) fail("Invalid FetchContent source subdirectory observation.");
            auto name = row.substr(0, divider);
            const auto subdir = row.substr(divider + 1);
            if (!std::regex_match(name, std::regex("[A-Za-z][A-Za-z0-9_]*")) ||
                !std::regex_match(subdir, std::regex("([A-Za-z0-9_][A-Za-z0-9_.-]*/)*[A-Za-z0-9_][A-Za-z0-9_.-]*")))
                fail("Invalid FetchContent source subdirectory observation.");
            std::transform(name.begin(), name.end(), name.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (!subdirs.emplace(name, fs::path(subdir)).second)
                fail("Duplicate FetchContent source subdirectory observation.");
        }
        if (!subdir_reader.eof()) fail("Invalid FetchContent source subdirectory observation.");
    }
    std::string name;
    if (!fs::is_regular_file(fs::symlink_status(record)))
        fail("No supported FetchContent_MakeAvailable request reached the CMake dependency provider.");
    std::ifstream observation(record);
    Strings specs;
    std::set<std::string> names;
    if (!fs::create_directory(destination)) fail("Cannot stage the acquired FetchContent dependencies.");
    std::string row;
    static const std::regex git_row(R"(^([A-Za-z][A-Za-z0-9_]*)[|]([0-9a-f]{40})[|](https://[A-Za-z0-9.-]+/[A-Za-z0-9/_.+~-]+[.]git)$)");
    while (std::getline(observation, row)) {
        std::smatch git_fields;
        const bool git = std::regex_match(row, git_fields, git_row);
        name = git ? git_fields[1].str() : row;
        if (!std::regex_match(name, std::regex("[A-Za-z][A-Za-z0-9_]*")))
            fail("Invalid FetchContent dependency observation.");
        auto lower = name;
        for (auto &c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (!names.insert(lower).second) fail("Duplicate FetchContent dependency observation.");
        const auto source = base / (lower + "-src");
        const auto staged = destination / lower;
        const auto subdir = subdirs.find(lower);
        const auto cmake_source = subdir == subdirs.end() ? source : source / subdir->second;
        if (cmake_source != source &&
            (cmake_source != fs::canonical(cmake_source) || !fs::is_directory(cmake_source)))
            fail("Invalid canonical FetchContent source subdirectory.");
        const auto cmake_file = fs::symlink_status(cmake_source / "CMakeLists.txt");
        const bool binary_only = cmake_source == source && cmake_file.type() == fs::file_type::not_found &&
            contains_explicit_archive(staged, explicit_archives);
        if (source != fs::weakly_canonical(source) || !fs::is_directory(source) ||
            (!fs::is_regular_file(cmake_file) && !binary_only))
            fail("CMake did not materialize a source dependency or explicitly mapped binary payload.");
        if (git) verify_git_snapshot(source, git_fields[2].str(), git_fields[3].str());
        if (!fs::create_directory(staged)) fail("Cannot stage the acquired FetchContent dependency.");
        copy_checkout(source, staged, {});
        specs.push_back(name + "=" + staged.lexically_relative(root).generic_string());
    }
    if (specs.empty() || !observation.eof() ||
        std::any_of(subdirs.begin(), subdirs.end(), [&](const auto &item) {return !names.count(item.first);}))
        fail("Invalid FetchContent dependency observation.");
    return specs;
}

std::vector<FetchContentSource> prepare_fetchcontent(const Strings &specs, const fs::path &root,
                                                     const fs::path &build, Strings &defines,
                                                     const std::vector<fs::path> &explicit_archives, const FetchSubdirs &subdirs) {
    if (specs.empty()) return {};
    for (const auto &d : defines) {
        const auto start = d.find_first_not_of(" \t\r\n");
        if (start != std::string::npos && d.compare(start, 13, "FETCHCONTENT_") == 0)
            fail("--fetchcontent-source cannot be combined with -DFETCHCONTENT_ overrides.");
    }
    const auto base = build / "_deps";
    std::vector<FetchContentSource> sources;
    std::set<std::string> content_names;
    std::set<fs::path> source_directories;
    for (const auto &spec : specs) {
        const auto split = spec.find('=');
        const auto name = spec.substr(0, split);
        if (split == std::string::npos || !std::regex_match(name, std::regex("[A-Za-z][A-Za-z0-9_]*")))
            fail("Expected --fetchcontent-source NAME=DIR.");
        const fs::path relative = spec.substr(split + 1);
        if (relative.empty() || relative.is_absolute() ||
            std::any_of(relative.begin(), relative.end(), [](const fs::path &part) { return part == ".."; }))
            fail("--fetchcontent-source requires a relative, in-project source directory.");
        auto candidate = (root / relative).lexically_normal();
        if (!candidate.has_filename()) candidate = candidate.parent_path();
        const auto source = fs::weakly_canonical(candidate);
        std::string upper = name, lower = name;
        for (auto &c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        for (auto &c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const auto subdir = subdirs.find(lower);
        fs::path cmake_source = source;
        if (subdir != subdirs.end() && !subdir->second.empty()) {
            const auto relative_subdir = subdir->second;
            if (!std::regex_match(relative_subdir.generic_string(),
                    std::regex("([A-Za-z0-9_][A-Za-z0-9_.-]*/)*[A-Za-z0-9_][A-Za-z0-9_.-]*")))
                fail("Invalid FetchContent source subdirectory.");
            cmake_source = source / relative_subdir;
            if (cmake_source != fs::canonical(cmake_source) || !fs::is_directory(cmake_source))
                fail("Invalid canonical FetchContent source subdirectory.");
        }
        const auto cmake_file = fs::symlink_status(cmake_source / "CMakeLists.txt");
        const bool binary_only = cmake_source == source && cmake_file.type() == fs::file_type::not_found &&
            contains_explicit_archive(source, explicit_archives);
        const bool infer_subdir = subdir == subdirs.end() && !binary_only &&
                                 cmake_file.type() == fs::file_type::not_found;
        if (source == root || source != candidate || !within(root, source)
            || !fs::is_directory(source) || (!fs::is_regular_file(cmake_file) && !binary_only && !infer_subdir))
            fail("--fetchcontent-source requires an existing source subdirectory in the staged project.");
        if (source.string().find(';') != std::string::npos || build.string().find(';') != std::string::npos)
            fail("--fetchcontent-source cannot use semicolons in CMake paths.");
        if (!content_names.insert(lower).second)
            fail("Duplicate case-insensitive FetchContent name: " + name);
        if (!source_directories.insert(source).second)
            fail("Multiple FetchContent names cannot use the same source directory.");
        for (const auto &other : sources)
            if ((binary_only || other.binary_only) &&
                (within(source, other.source) || within(other.source, source)))
                fail("FetchContent binary payloads must use distinct, non-overlapping directories.");
        defines.push_back("FETCHCONTENT_SOURCE_DIR_" + upper + ":PATH=" + source.string());
        sources.push_back({source, base / (lower + "-build"), binary_only, cmake_source, infer_subdir});
    }
    defines.push_back("FETCHCONTENT_BASE_DIR:PATH=" + base.string());
    defines.push_back("FETCHCONTENT_FULLY_DISCONNECTED:BOOL=ON");
    return sources;
}

} // namespace cmake2spm
