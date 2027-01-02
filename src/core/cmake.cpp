#include "cmake.hpp"
#include "files.hpp"
#include "binary_zip.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <cerrno>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <regex>
#include <system_error>

#include <dirent.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace cmake2spm {

namespace {
int spawn(pid_t &pid, const std::vector<char *> &argv, bool diagnostics_to_stderr) {
    if (!diagnostics_to_stderr)
        return posix_spawnp(&pid, argv[0], nullptr, nullptr, argv.data(), environ);
    posix_spawn_file_actions_t actions;
    const auto setup = posix_spawn_file_actions_init(&actions);
    if (setup != 0) return setup;
    const auto redirect = posix_spawn_file_actions_adddup2(&actions, STDERR_FILENO, STDOUT_FILENO);
    const auto result = redirect == 0
        ? posix_spawnp(&pid, argv[0], &actions, nullptr, argv.data(), environ)
        : redirect;
    posix_spawn_file_actions_destroy(&actions);
    return result;
}

void run(Strings command, bool diagnostics_to_stderr) {
    std::vector<char *> argv;
    for (auto &value : command) argv.push_back(value.data());
    argv.push_back(nullptr);
    pid_t pid;
    const int result = spawn(pid, argv, diagnostics_to_stderr);
    if (result != 0) throw std::system_error(result, std::generic_category(), command[0]);
    int status;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) os_error("waitpid");
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) fail(command[0] + " failed");
}
} // namespace

void verify_git_snapshot(const fs::path &source, const std::string &commit, const std::string &url) {
    const auto git = source / ".git";
    if (git != fs::weakly_canonical(git) || !fs::is_directory(git) || exists_any(source / ".gitmodules"))
        fail("Expected a materialized Git checkout without submodules.");
    const TempDirectory temp;
    const auto script = temp.path / "verify-git.cmake";
    create_file(script, R"cmake(
cmake_minimum_required(VERSION 4.2)
function(run_git out)
  execute_process(COMMAND git --no-optional-locks --no-replace-objects -c core.fsmonitor=false -C "${SOURCE}" ${ARGN}
    OUTPUT_VARIABLE result OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE code)
  if(NOT code STREQUAL "0")
    message(FATAL_ERROR "Could not verify FetchContent Git checkout")
  endif()
  set("${out}" "${result}" PARENT_SCOPE)
endfunction()
run_git(head rev-parse --verify HEAD)
run_git(top rev-parse --show-toplevel)
run_git(metadata rev-parse --absolute-git-dir)
run_git(shallow rev-parse --is-shallow-repository)
run_git(remote config --local --get remote.origin.url)
run_git(state status --porcelain=v1 --untracked-files=all --ignored)
run_git(index ls-files --stage)
run_git(tracked ls-files -v)
if(NOT head STREQUAL COMMIT OR NOT remote STREQUAL URL OR NOT state STREQUAL ""
   OR NOT top STREQUAL SOURCE OR NOT metadata STREQUAL "${SOURCE}/.git" OR NOT shallow STREQUAL "false"
   OR index MATCHES "(^|\n)160000 " OR tracked MATCHES "(^|\n)[a-zS] ")
  message(FATAL_ERROR "FetchContent Git checkout differs from the pinned, clean source tree")
endif()
)cmake");
    run({"cmake", "-DSOURCE=" + source.string(), "-DCOMMIT=" + commit, "-DURL=" + url, "-P", script.string()}, true);
}

void verify_binary_zip(const fs::path &archive, const fs::path &bundle, const std::string &checksum) {
    run({"python3", "-I", "-B", "-c", binary_zip_verifier, archive.string(), bundle.string(), checksum}, true);
}

Json read_plist_json(const fs::path &plist) {
    const auto canonical = fs::weakly_canonical(plist);
    if (plist != canonical || !fs::is_regular_file(plist) || fs::file_size(plist) > 128 * 1024)
        fail("Expected a regular XCFramework Info.plist of at most 128 KiB.");
    const TempDirectory temp;
    const auto output = temp.path / "xcframework.json";
#if defined(__APPLE__)
    run({"/usr/bin/plutil", "-convert", "json", "-o", output.string(), "--", plist.string()}, true);
#else
    // Linux can inspect Apple archive metadata without requiring Apple's
    // plutil (some implementations lack JSON conversion). Keep the same
    // bounded regular-file input/output and reject non-JSON plist values.
    run({"python3", "-I", "-B", "-c", R"python(
import json
import plistlib
import sys

class UniqueDict(dict):
    def __setitem__(self, key, value):
        if key in self:
            raise ValueError("Duplicate plist key")
        super().__setitem__(key, value)

with open(sys.argv[1], "rb") as source:
    value = plistlib.load(source, dict_type=UniqueDict)
data = json.dumps(value, ensure_ascii=False, allow_nan=False, separators=(",", ":")).encode("utf-8")
if len(data) > 128 * 1024:
    raise ValueError("XCFramework plist JSON exceeds size limit")
with open(sys.argv[2], "xb") as output:
    output.write(data)
)python", plist.string(), output.string()}, true);
#endif
    if (!fs::is_regular_file(output) || fs::file_size(output) > 128 * 1024)
        fail("Invalid XCFramework Info.plist metadata.");
    return read_reply(output);
}

// Trace bounded canonical project-local CMakeLists files, including direct
// grandchildren. A later layout proof must account for evaluated directories;
// collecting a trace is not evidence that a file was executed.
std::vector<fs::path> local_configure_scripts(const fs::path &source) {
    std::vector<fs::path> children, grandchildren;
    const auto append_script = [](const fs::path &directory, auto &files) {
        const auto file = directory / "CMakeLists.txt";
        if (fs::is_regular_file(file) && file == fs::weakly_canonical(file) &&
            fs::file_size(file) <= 2 * 1024 * 1024) files.push_back(file);
    };
    for (const auto &item : fs::directory_iterator(source)) {
        if (item.symlink_status().type() != fs::file_type::directory) continue;
        const auto before = children.size();
        append_script(item.path(), children);
        if (children.size() == before) continue;
        for (const auto &nested : fs::directory_iterator(item.path())) {
            if (nested.symlink_status().type() != fs::file_type::directory) continue;
            append_script(nested.path(), grandchildren);
            if (grandchildren.size() > 32) break;
        }
    }
    if (children.size() > 32) return {};
    if (children.size() + grandchildren.size() <= 32)
        children.insert(children.end(), grandchildren.begin(), grandchildren.end());
    std::sort(children.begin(), children.end());
    return children;
}

void configure(const fs::path &source, const fs::path &build, const Strings &defines,
               bool diagnostics_to_stderr, const fs::path &trace, const fs::path &trace_source) {
    const auto query = build / ".cmake/api/v1/query/codemodel-v2";
    fs::create_directories(query.parent_path());
    create_file(query, "");
    create_file(query.parent_path() / "toolchains-v1", "");
    Strings command{"cmake", "-S", source.string(), "-B", build.string()};

    for (const auto &d : defines) command.push_back("-D" + d);
    if (!trace.empty()) {
        command.push_back("--trace-expand");
        command.push_back("--trace-format=json-v1");
        if (!trace_source.empty()) {
            command.push_back("--trace-source=" + trace_source.string());
            if (trace_source == source / "CMakeLists.txt") {
                // Bounded local child CMakeLists evidence is used only when a later
                // install/layout proof accounts for every evaluated child directory.
                // Other trace consumers still inspect just the top-level records.
                for (const auto &file : local_configure_scripts(source))
                    command.push_back("--trace-source=" + file.string());
                // Collect bounded direct project-local .cmake include scripts
                // only for the root configure trace. Full native import and
                // archive provenance traces remain untouched.
                std::vector<fs::path> include_scripts;
                for (const auto &directory : fs::directory_iterator(source)) {
                    if (directory.symlink_status().type() != fs::file_type::directory) continue;
                    for (const auto &item : fs::directory_iterator(directory.path())) {
                        const auto file = item.path();
                        if (file.extension() == ".cmake" && item.symlink_status().type() == fs::file_type::regular &&
                            file == fs::weakly_canonical(file) && fs::file_size(file) <= 2 * 1024 * 1024)
                            include_scripts.push_back(file);
                    }
                }
                if (include_scripts.size() <= 64) {
                    std::sort(include_scripts.begin(), include_scripts.end());
                    for (const auto &file : include_scripts) command.push_back("--trace-source=" + file.string());
                }
            }
        }
        command.push_back("--trace-redirect=" + trace.string());
    }
    run(command, diagnostics_to_stderr);
}

void build_cmake_utility(const fs::path &build, const std::string &target,
                         const std::string &configuration, bool diagnostics_to_stderr) {
    Strings command{"cmake", "--build", build.string(), "--target", target};
    if (!configuration.empty()) {
        command.push_back("--config");
        command.push_back(configuration);
    }
    run(command, diagnostics_to_stderr);
}

namespace {
class ReplyDescriptor {
public:
    explicit ReplyDescriptor(int fd) : fd_(fd) {}
    ~ReplyDescriptor() { if (fd_ >= 0) close(fd_); }
    ReplyDescriptor(const ReplyDescriptor &) = delete;
    ReplyDescriptor &operator=(const ReplyDescriptor &) = delete;
    int get() const { return fd_; }
    int release() { const int fd = fd_; fd_ = -1; return fd; }
    void reset(int fd) { if (fd_ >= 0) close(fd_); fd_ = fd; }
private:
    int fd_;
};

bool valid_reply_path_text(const std::string &text) {
    return !text.empty() && std::none_of(text.begin(), text.end(), [](unsigned char c) {
        return c < 0x20 || c == 0x7f;
    });
}

// Open each component relative to a held directory descriptor. A pathname
// check alone does not prevent a directory from being replaced by a symlink
// before open(). TempDirectory canonicalizes its trusted parent first.
int open_reply_directory(const fs::path &path) {
    if (!path.is_absolute() || !valid_reply_path_text(path.string()) || path != path.lexically_normal())
        fail("Invalid metadata directory path.");
    ReplyDescriptor current(open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (current.get() < 0) os_error("Cannot open metadata directory root");
    for (const auto &component : path.relative_path()) {
        if (component.empty() || component == "." || component == "..")
            fail("Invalid metadata directory component.");
        const int next = openat(current.get(), component.c_str(),
                                O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (next < 0) fail("Expected real metadata directory without symlinks: " + path.string());
        current.reset(next);
    }
    return current.release();
}

constexpr std::size_t max_reply_bytes = 64 * 1024 * 1024;

Json read_reply_at(int directory, const fs::path &filename) {
    if (filename.filename() != filename || !valid_reply_path_text(filename.string()))
        fail("Invalid metadata filename.");
    struct stat before {};
    if (fstatat(directory, filename.c_str(), &before, AT_SYMLINK_NOFOLLOW) != 0 ||
        !S_ISREG(before.st_mode))
        fail("Expected regular metadata file without symlinks: " + filename.string());
    // Check again on the opened descriptor. O_NONBLOCK avoids blocking on
    // a FIFO if the directory entry changes after the initial type check.
    ReplyDescriptor file(openat(directory, filename.c_str(),
                               O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    if (file.get() < 0) fail("Cannot read regular metadata file without symlinks: " + filename.string());
    struct stat status {};
    if (fstat(file.get(), &status) != 0 || !S_ISREG(status.st_mode) ||
        status.st_dev != before.st_dev || status.st_ino != before.st_ino)
        fail("Expected unchanged regular metadata file: " + filename.string());
    if (status.st_size < 0 || static_cast<std::uintmax_t>(status.st_size) > max_reply_bytes)
        fail("Metadata JSON exceeds 64 MiB size limit.");
    std::string content;
    content.reserve(static_cast<std::size_t>(status.st_size));
    std::array<char, 64 * 1024> buffer{};
    for (;;) {
        const auto count = read(file.get(), buffer.data(), buffer.size());
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) os_error("Cannot read metadata file");
        if (!count) break;
        if (static_cast<std::size_t>(count) > max_reply_bytes - content.size())
            fail("Metadata JSON exceeds 64 MiB size limit.");
        content.append(buffer.data(), static_cast<std::size_t>(count));
    }
    return Json::parse(content);
}

struct DirectoryCloser { void operator()(DIR *directory) const { closedir(directory); } };
} // namespace

Json read_file_api_index(const fs::path &reply) {
    ReplyDescriptor descriptor(open_reply_directory(reply));
    DIR *raw = fdopendir(descriptor.get());
    if (!raw) os_error("Cannot enumerate CMake File API directory");
    descriptor.release(); // fdopendir owns the descriptor on success.
    const std::unique_ptr<DIR, DirectoryCloser> directory(raw);
    fs::path index;
    for (;;) {
        errno = 0;
        const auto *entry = readdir(directory.get());
        if (!entry) {
            if (errno != 0) os_error("Cannot enumerate CMake File API directory");
            break;
        }
        const fs::path filename(entry->d_name);
        if (filename.string().rfind("index-", 0) != 0 || filename.extension() != ".json") continue;
        if (!index.empty()) fail("Multiple CMake File API indexes in temporary build.");
        index = filename;
    }
    if (index.empty()) fail("Missing CMake File API index.");
    return read_reply_at(dirfd(directory.get()), index);
}

Json read_configuration(const fs::path &reply, const std::string &requested, std::string *generator, const char *interface_option) {
    const auto index = read_file_api_index(reply);
    if (generator) *generator = index.at("cmake").at("generator").at("name").get<std::string>();
    const auto model = read_reply(reply_file(reply, index.at("reply").at("codemodel-v2")));
    if (model.at("version").at("major") != 2 || model.at("version").at("minor").get<int>() < 9)
        fail("CMake 4.2+ (codemodel v2.9+) is required.");
    if (interface_option && model.at("version").at("minor").get<int>() < 12)
        fail(std::string(interface_option) + " requires CMake 4.5+ (codemodel v2.12+).");
    const auto &configurations = model.at("configurations");
    if (configurations.empty()) fail("CMake reported no configurations.");
    if (requested.empty() && configurations.size() == 1) return configurations.at(0);

    Strings names;
    const Json *selected = nullptr;
    for (const auto &configuration : configurations) {
        const auto name = configuration.at("name").get<std::string>();
        names.push_back(name.empty() ? "(unnamed)" : name);
        if (!requested.empty() && name == requested) {
            if (selected) fail("CMake reported duplicate configuration names: " + requested);
            selected = &configuration;
        }
    }
    if (selected) return *selected;
    const auto available = " Available: " + join(names);
    if (requested.empty()) fail("Multiple CMake configurations; specify --configuration." + available);
    fail("CMake configuration not found: " + requested + "." + available);
}

void add_interface_probe(const fs::path &build, Strings &defines, bool public_headers) {
    for (const auto &define : defines)
        if (define.find_first_of(":=") != std::string::npos &&
            define.substr(0, define.find_first_of(":=")) == "CMAKE_PROJECT_TOP_LEVEL_INCLUDES")
            fail("INTERFACE inspection cannot replace CMAKE_PROJECT_TOP_LEVEL_INCLUDES.");
    // A static consumer's File API reply omits interface link options and directories.
    // file(GENERATE) checks the final values after deferred configuration has run.
    const auto script = build / "cmake2spm-inspect-interface.cmake";
    create_file(script, std::string(public_headers ? "set(_cmake2spm_public_headers TRUE)\n" : "") + R"cmake(
function(_cmake2spm_probe_header_only directory)
  get_property(_targets DIRECTORY "${directory}" PROPERTY BUILDSYSTEM_TARGETS)
  foreach(_target IN LISTS _targets)
    get_property(_type TARGET "${_target}" PROPERTY TYPE)
    if(NOT _type STREQUAL "INTERFACE_LIBRARY" AND
       NOT (_cmake2spm_public_headers AND _type STREQUAL "STATIC_LIBRARY"))
      continue()
    endif()
    if(NOT _target MATCHES "^[A-Za-z0-9_.+-]+$")
      continue()
    endif()
    set(_evidence "")
    foreach(_property IN ITEMS
        INTERFACE_LINK_OPTIONS INTERFACE_LINK_DIRECTORIES INTERFACE_LINK_DEPENDS
        INTERFACE_LINK_LIBRARIES_DIRECT INTERFACE_LINK_LIBRARIES_DIRECT_EXCLUDE
        INTERFACE_SOURCES INTERFACE_PRECOMPILE_HEADERS INTERFACE_POSITION_INDEPENDENT_CODE
        INTERFACE_HEADER_SETS
        COMPATIBLE_INTERFACE_BOOL COMPATIBLE_INTERFACE_STRING
        COMPATIBLE_INTERFACE_NUMBER_MIN COMPATIBLE_INTERFACE_NUMBER_MAX
        TRANSITIVE_COMPILE_PROPERTIES TRANSITIVE_LINK_PROPERTIES)
      string(APPEND _evidence "$<TARGET_PROPERTY:${_target},${_property}>")
    endforeach()
    if(_cmake2spm_public_headers)
      foreach(_property IN ITEMS INTERFACE_COMPILE_DEFINITIONS INTERFACE_COMPILE_OPTIONS
          INTERFACE_COMPILE_FEATURES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES)
        string(APPEND _evidence "$<TARGET_PROPERTY:${_target},${_property}>")
      endforeach()
    endif()
    if(_type STREQUAL "STATIC_LIBRARY")
      # Distinct proof for explicit utility leaves: all other usage requirements
      # must remain empty. The File API independently verifies the order edge.
      file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/cmake2spm-interface-utility/$<CONFIG>/${_target}.txt" CONTENT "${_evidence}")
    endif()
    file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/cmake2spm-interface/$<CONFIG>/${_target}.txt" CONTENT "${_evidence}$<TARGET_PROPERTY:${_target},MANUALLY_ADDED_DEPENDENCIES>")
  endforeach()
  get_property(_children DIRECTORY "${directory}" PROPERTY SUBDIRECTORIES)
  foreach(_child IN LISTS _children)
    _cmake2spm_probe_header_only("${_child}")
  endforeach()
endfunction()
function(_cmake2spm_probe_all_header_only)
  _cmake2spm_probe_header_only("${CMAKE_SOURCE_DIR}")
endfunction()
cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _cmake2spm_probe_all_header_only)
)cmake");
    defines.push_back("CMAKE_PROJECT_TOP_LEVEL_INCLUDES:FILEPATH=" + script.string());
}

bool is_direct_link(const Json &target, const Json &link) {
    if (link.contains("fromDependency") || !link.contains("backtrace")) return false;
    const auto &graph = target.at("backtraceGraph");
    const auto &node = graph.at("nodes").at(link.at("backtrace").get<std::size_t>());
    return node.contains("command")
        && graph.at("commands").at(node.at("command").get<std::size_t>()) == "target_link_libraries";
}

bool plain_imported_library(const Json &target) {
    const auto &type = target.at("type");
    if (!target.value("imported", false) ||
        (type != "UNKNOWN_LIBRARY" && type != "STATIC_LIBRARY" && type != "SHARED_LIBRARY")) return false;
    for (const auto *key : {"linkLibraries", "interfaceLinkLibraries", "dependencies", "orderDependencies",
                            "objectDependencies", "compileDependencies", "interfaceCompileDependencies",
                            "sources", "interfaceSourceIndexes", "link", "archive"})
        if (populated(target, key)) return false;
    return true;
}

bool plain_imported_zlib(const Json &target) {
    if (!plain_imported_library(target) || target.at("name") != "ZLIB::ZLIB" ||
        target.at("type") != "UNKNOWN_LIBRARY") return false;
    const auto &graph = target.at("backtraceGraph");
    const auto &node = graph.at("nodes").at(target.at("backtrace").get<std::size_t>());
    const fs::path file = graph.at("files").at(node.at("file").get<std::size_t>()).get<std::string>();
    return file.filename() == "FindZLIB.cmake" && file.parent_path().filename() == "Modules";
}

bool sqlite_import_name(const std::string &name) {
    return name == "SQLite3::SQLite3" || name == "SQLite::SQLite3";
}

void add_sqlite_probe(const fs::path &build, Strings &defines) {
    for (const auto &define : defines)
        if (define.substr(0, define.find_first_of(":=")) == "CMAKE_PROJECT_TOP_LEVEL_INCLUDES")
            fail("--system-sqlite3 cannot replace CMAKE_PROJECT_TOP_LEVEL_INCLUDES.");
    const auto script = build / "cmake2spm-inspect-sqlite.cmake";
    create_file(script, R"cmake(
function(_cmake2spm_probe_sqlite_imports)
  if(CMAKE_CROSSCOMPILING)
    return()
  endif()
  set(_sdk "")
  if(APPLE)
    execute_process(COMMAND /usr/bin/xcrun --sdk macosx --show-sdk-path
      OUTPUT_VARIABLE _sdk OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE _sdk_status
      ERROR_QUIET)
    if(NOT _sdk_status EQUAL 0 OR NOT IS_ABSOLUTE "${_sdk}")
      return()
    endif()
  endif()
  foreach(_name IN ITEMS SQLite3::SQLite3 SQLite::SQLite3)
    if(NOT TARGET "${_name}")
      continue()
    endif()
    get_property(_imported TARGET "${_name}" PROPERTY IMPORTED)
    get_property(_type TARGET "${_name}" PROPERTY TYPE)
    if(NOT _imported OR NOT _type STREQUAL "UNKNOWN_LIBRARY")
      continue()
    endif()
    string(REPLACE "::" "-" _id "${_name}")
    set(_unsupported "")
    foreach(_property IN ITEMS INTERFACE_COMPILE_DEFINITIONS INTERFACE_COMPILE_OPTIONS
      INTERFACE_COMPILE_FEATURES INTERFACE_LINK_LIBRARIES INTERFACE_LINK_OPTIONS
      INTERFACE_LINK_DIRECTORIES INTERFACE_LINK_DEPENDS INTERFACE_SOURCES
      INTERFACE_PRECOMPILE_HEADERS INTERFACE_POSITION_INDEPENDENT_CODE
      INTERFACE_SYSTEM_INCLUDE_DIRECTORIES INTERFACE_HEADER_SETS
      INTERFACE_LINK_LIBRARIES_DIRECT INTERFACE_LINK_LIBRARIES_DIRECT_EXCLUDE
      COMPATIBLE_INTERFACE_BOOL COMPATIBLE_INTERFACE_STRING
      COMPATIBLE_INTERFACE_NUMBER_MIN COMPATIBLE_INTERFACE_NUMBER_MAX
      TRANSITIVE_COMPILE_PROPERTIES TRANSITIVE_LINK_PROPERTIES)
      string(APPEND _unsupported "$<TARGET_PROPERTY:${_name},${_property}>")
    endforeach()
    file(GENERATE
      OUTPUT "${CMAKE_BINARY_DIR}/cmake2spm-sqlite/$<CONFIG>/${_id}.txt"
      CONTENT "$<TARGET_FILE:${_name}>\n$<TARGET_PROPERTY:${_name},INTERFACE_INCLUDE_DIRECTORIES>\n${CMAKE_ROOT}\n${CMAKE_LIBRARY_ARCHITECTURE}\n${_sdk}\n${_unsupported}")
  endforeach()
endfunction()
cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _cmake2spm_probe_sqlite_imports)
)cmake");
    defines.push_back("CMAKE_PROJECT_TOP_LEVEL_INCLUDES:FILEPATH=" + script.string());
}

fs::path verify_system_sqlite(const Json &target, const fs::path &build, const std::string &configuration) {
    const auto name = target.at("name").get<std::string>();
    if (!sqlite_import_name(name) || !plain_imported_library(target) ||
        target.at("type") != "UNKNOWN_LIBRARY")
        fail("--system-sqlite3 requires the imported target from FindSQLite3.");
    const auto &graph = target.at("backtraceGraph");
    const auto &node = graph.at("nodes").at(target.at("backtrace").get<std::size_t>());
    const fs::path file = graph.at("files").at(node.at("file").get<std::size_t>()).get<std::string>();
    const fs::path component(configuration);
    if (component.has_parent_path() || component == "." || component == "..")
        fail("Unsupported configuration name for SQLite3 inspection.");
    const auto id = name == "SQLite::SQLite3" ? "SQLite-SQLite3.txt" : "SQLite3-SQLite3.txt";
    const auto evidence = build / "cmake2spm-sqlite" / component / id;
    if (!fs::is_regular_file(evidence) || fs::weakly_canonical(evidence) != evidence)
        fail("--system-sqlite3 needs an evaluated SQLite3 import visible from the CMake root.");
    std::ifstream stream(evidence);
    std::string library, includes, cmake_root, arch, sdk;
    if (!std::getline(stream, library) || !std::getline(stream, includes) ||
        !std::getline(stream, cmake_root) || !std::getline(stream, arch) || !std::getline(stream, sdk) ||
        stream.peek() != std::char_traits<char>::eof() || stream.bad() ||
        cmake_root.empty() || !fs::path(cmake_root).is_absolute() ||
        fs::weakly_canonical(file) != fs::weakly_canonical(fs::path(cmake_root) / "Modules/FindSQLite3.cmake"))
        fail("--system-sqlite3 requires the unmodified usage requirements from FindSQLite3.");
    const fs::path path(library), headers(includes);
    if (!path.is_absolute() || !headers.is_absolute() || includes.find(';') != std::string::npos ||
        !fs::is_regular_file(path) || !fs::is_regular_file(headers / "sqlite3.h"))
        fail("--system-sqlite3 requires one installed SQLite3 library and include directory.");
#if defined(__linux__)
    const auto actual = fs::canonical(path);
    const auto lib = fs::canonical("/usr/lib");
    const bool valid_arch = !arch.empty() && fs::path(arch).filename() == arch &&
        arch != "." && arch != "..";
    if (fs::canonical(headers) == fs::canonical("/usr/include") &&
        path.filename() == "libsqlite3.so" &&
        (actual.parent_path() == lib ||
         (valid_arch && actual.parent_path() == lib / arch)) &&
        actual.filename().string().rfind("libsqlite3.so", 0) == 0)
        return fs::canonical(headers);
#elif defined(__APPLE__)
    const fs::path sdk_path(sdk);
    if (sdk_path.is_absolute() && fs::is_regular_file(sdk_path / "usr/lib/libsqlite3.tbd") &&
        fs::canonical(path) == fs::canonical(sdk_path / "usr/lib/libsqlite3.tbd") &&
        fs::canonical(headers) == fs::canonical(sdk_path / "usr/include"))
        return fs::canonical(headers);
#endif
    fail("--system-sqlite3 does not replace a custom SQLite3 installation or static archive.");
}

fs::path reply_file(const fs::path &reply, const Json &entry) {
    const auto name = entry.at("jsonFile").get<std::string>();
    if (!valid_reply_path_text(name)) fail("Invalid File API reply filename.");
    const fs::path filename(name);
    if (filename.filename() != filename || filename.extension() != ".json")
        fail("Invalid File API reply filename.");
    return reply / filename;
}

Json read_reply(const fs::path &path) {
    if (!path.is_absolute() || !valid_reply_path_text(path.string()))
        fail("Invalid metadata file path.");
    const ReplyDescriptor directory(open_reply_directory(path.parent_path()));
    return read_reply_at(directory.get(), path.filename());
}

bool populated(const Json &obj, const std::string &key) {
    if (!obj.contains(key) || obj.at(key).is_null()) return false;
    const auto &value = obj.at(key);
    return value.is_boolean() ? value.get<bool>() : !value.empty();
}

Strings split_flags(const std::string &flags) {
    Strings result;
    std::string token;
    char quote = 0;
    bool started = false;
    for (std::size_t i = 0; i < flags.size(); ++i) {
        char ch = flags[i];
        if (ch == '\\' && quote != '\'') {
            if (++i == flags.size()) fail("Truncated escape in compile flags");
            if (quote == '"' && flags[i] != '"' && flags[i] != '\\') token += '\\';
            token += flags[i]; started = true;
        } else if (quote) {
            if (ch == quote) quote = 0;
            else token += ch;
        } else if (ch == '\'' || ch == '"') {
            started = true; quote = ch;
        } else if (std::isspace(static_cast<unsigned char>(ch))) {
            if (started) { result.push_back(token); token.clear(); started = false; }
        } else {
            token += ch; started = true;
        }
    }
    if (quote) fail("Unterminated quote in compile flags");
    if (started) result.push_back(token);
    return result;
}

#if defined(__APPLE__)
fs::path verify_native_macos_toolchain(const fs::path &build, const std::string &architecture,
                                      const std::string &requested_sdk) {
    struct utsname host {};
    if (uname(&host) != 0) os_error("uname");
    if (std::string(host.sysname) != "Darwin" || architecture != host.machine)
        fail("A macOS toolchain file must use the host architecture.");
    fs::path system_directory;
    for (const auto &entry : fs::directory_iterator(build / "CMakeFiles")) {
        std::ifstream system(entry.path() / "CMakeSystem.cmake");
        if (!system) continue;
        if (!system_directory.empty()) fail("Expected one evaluated macOS CMake system.");
        std::set<std::string> values;
        for (std::string line; std::getline(system, line);) values.insert(line);
        const auto processor = "set(CMAKE_SYSTEM_PROCESSOR \"" + architecture + "\")";
        // Some native Apple Silicon toolchains use the AArch64 name for the
        // CMake system processor. The SDK, compiler, and archive are still verified independently.
        const bool native_processor = values.count(processor) ||
            (architecture == "arm64" && values.count("set(CMAKE_SYSTEM_PROCESSOR \"aarch64\")"));
        if (!values.count("set(CMAKE_HOST_SYSTEM_NAME \"Darwin\")") ||
            !values.count("set(CMAKE_SYSTEM_NAME \"Darwin\")") || !native_processor)
            fail("XCFramework toolchain files must evaluate to native macOS.");
        system_directory = entry.path();
    }
    if (system_directory.empty()) fail("Missing evaluated macOS CMake system.");

    const TempDirectory temp;
    const auto probe = temp.path / "verify-toolchain.cmake";
    const auto result = temp.path / "paths";
    create_file(probe, R"cmake(
foreach(key IN ITEMS sdk clang clangxx)
    if(key STREQUAL "sdk")
        set(args --show-sdk-path)
    elseif(key STREQUAL "clang")
        set(args --find clang)
    else()
        set(args --find clang++)
    endif()
    execute_process(COMMAND /usr/bin/xcrun --sdk macosx ${args}
        RESULT_VARIABLE status OUTPUT_VARIABLE path OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT status STREQUAL "0" OR NOT IS_ABSOLUTE "${path}" OR NOT EXISTS "${path}")
        message(FATAL_ERROR "Unable to identify the selected macOS Xcode SDK and compiler")
    endif()
    file(APPEND "${OUTPUT}" "${path}\n")
endforeach()
)cmake");
    run({"cmake", "-DOUTPUT=" + result.string(), "-P", probe.string()}, true);
    std::ifstream paths(result);
    std::string sdk, clang, clangxx;
    if (!std::getline(paths, sdk) || !std::getline(paths, clang) || !std::getline(paths, clangxx) ||
        paths.peek() != std::ifstream::traits_type::eof())
        fail("Expected one Xcode macOS SDK and its default compilers.");
    const auto sdk_root = fs::canonical(sdk);
    if (!requested_sdk.empty() && requested_sdk != "macosx" &&
        (!fs::path(requested_sdk).is_absolute() || fs::canonical(requested_sdk) != sdk_root))
        fail("The CMake toolchain SDK is not the selected Xcode macOS SDK.");
    int compilers = 0;
    for (const auto *lang : {"C", "CXX"}) {
        const std::string key = std::string("CMAKE_") + lang;
        const auto metadata = system_directory / (std::string("CMake") + lang + "Compiler.cmake");
        std::ifstream compiler(metadata);
        if (!compiler) continue;
        std::string path;
        bool apple = false;
        const auto prefix = "set(" + key + "_COMPILER \"";
        for (std::string line; std::getline(compiler, line);) {
            if (line == "set(" + key + "_COMPILER_ID \"AppleClang\")") apple = true;
            if (line.rfind("set(" + key + "_COMPILER_ARG1 ", 0) == 0 &&
                line != "set(" + key + "_COMPILER_ARG1 \"\")")
                fail("XCFramework toolchain files cannot add compiler driver arguments.");
            if (line.rfind(prefix, 0) == 0 && line.size() > prefix.size() + 2 &&
                line.compare(line.size() - 2, 2, "\")") == 0) {
                if (!path.empty()) fail("Ambiguous evaluated macOS CMake compiler.");
                path = line.substr(prefix.size(), line.size() - prefix.size() - 2);
            }
        }
        const bool c = std::string_view(lang) == "C";
        const fs::path expected = c ? clang : clangxx;
        const std::string shim = c ? "/usr/bin/clang" : "/usr/bin/clang++";
        const std::string default_shim = c ? "/usr/bin/cc" : "/usr/bin/c++";
        if (!apple || !fs::path(path).is_absolute() ||
            (path != shim && path != default_shim && fs::canonical(path) != fs::canonical(expected)))
            fail("XCFramework toolchain files must use the selected Xcode AppleClang compilers.");
        ++compilers;
    }
    if (!compilers) fail("Missing evaluated macOS CMake compilers.");
    return sdk_root;
}
#endif

std::optional<IosDestination> read_inferred_ios_destination(const fs::path &build) {
    std::ifstream cache(build / "CMakeCache.txt");
    if (!cache) fail("Missing CMake cache for XCFramework destination.");
    std::map<std::string, std::string> values;
    for (std::string line; std::getline(cache, line);) {
        if (line.empty() || line[0] == '#' || line[0] == '/') continue;
        const auto colon = line.find(':'), equals = line.find('=');
        if (colon < equals && equals != std::string::npos)
            values[line.substr(0, colon)] = line.substr(equals + 1);
    }
    const auto &system = values["CMAKE_SYSTEM_NAME"];
    const auto &requested_sdk = values["CMAKE_OSX_SYSROOT"];
    if (system != "iOS" && requested_sdk != "iphoneos" && requested_sdk != "iphonesimulator") return std::nullopt;
#if !defined(__APPLE__) || !defined(__aarch64__)
    fail("Automatic iOS XCFramework packaging requires Apple Silicon and Xcode.");
#else
    const fs::path requested_root = requested_sdk;
    auto sdk = requested_sdk;
    if (requested_root.is_absolute()) {
        const auto name = requested_root.filename().string();
        if (std::regex_match(name, std::regex(R"(iPhoneOS([0-9.]+)?[.]sdk)"))) sdk = "iphoneos";
        if (std::regex_match(name, std::regex(R"(iPhoneSimulator([0-9.]+)?[.]sdk)"))) sdk = "iphonesimulator";
    }
    if (system != "iOS" || (sdk != "iphoneos" && sdk != "iphonesimulator") ||
        values["CMAKE_OSX_ARCHITECTURES"] != "arm64")
        fail("Automatic iOS packaging requires CMAKE_SYSTEM_NAME=iOS, one arm64 architecture, and iphoneos or iphonesimulator.");
    static const std::regex deployment(R"([1-9][0-9]?\.[0-9]{1,2}(\.[0-9]{1,2})?)");
    const auto &minimum = values["CMAKE_OSX_DEPLOYMENT_TARGET"];
    if (!std::regex_match(minimum, deployment))
        fail("Automatic iOS packaging requires an explicit CMAKE_OSX_DEPLOYMENT_TARGET.");
    for (const auto *key : {"CMAKE_TOOLCHAIN_FILE", "CMAKE_SYSROOT", "CMAKE_SYSROOT_COMPILE", "CMAKE_SYSROOT_LINK",
                            "CMAKE_C_COMPILER_TARGET", "CMAKE_CXX_COMPILER_TARGET"})
        if (!values[key].empty()) fail("Automatic iOS packaging does not support overriding " + std::string(key) + ".");
    unsigned systems = 0;
    for (const auto &entry : fs::directory_iterator(build / "CMakeFiles")) {
        if (!std::regex_match(entry.path().filename().string(), std::regex(R"([0-9]+\.[0-9]+\.[0-9]+([-A-Za-z0-9.]*)?)")))
            continue;
        std::ifstream input(entry.path() / "CMakeSystem.cmake");
        if (!input) continue;
        std::set<std::string> evaluations;
        for (std::string line; std::getline(input, line);) evaluations.insert(line);
        if (!evaluations.count("set(CMAKE_SYSTEM_NAME \"iOS\")") ||
            !evaluations.count("set(CMAKE_HOST_SYSTEM_NAME \"Darwin\")"))
            fail("The evaluated CMake destination is not iOS on macOS.");
        ++systems;
    }
    if (systems != 1) fail("Expected one evaluated iOS CMake system file.");
    const TempDirectory temp;
    const auto script = temp.path / "sdk.cmake", output = temp.path / "sdk-path";
    create_file(script, R"cmake(
execute_process(COMMAND /usr/bin/xcrun --sdk "${SDK}" --show-sdk-path
    RESULT_VARIABLE status OUTPUT_VARIABLE path OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT status STREQUAL "0" OR NOT IS_ABSOLUTE "${path}" OR NOT IS_DIRECTORY "${path}")
    message(FATAL_ERROR "Unable to identify the selected Xcode SDK")
endif()
file(WRITE "${OUTPUT}" "${path}")
)cmake");
    run({"cmake", "-DSDK=" + sdk, "-DOUTPUT=" + output.string(), "-P", script.string()}, true);
    std::ifstream result(output);
    std::string path;
    if (!std::getline(result, path) || result.peek() != std::ifstream::traits_type::eof())
        fail("Expected the canonical path to one Xcode SDK.");
    const auto sdk_root = fs::canonical(path);
    if (requested_root.is_absolute() && fs::canonical(requested_root) != sdk_root)
        fail("The CMake SDK path does not match the selected Xcode SDK.");
    return IosDestination{sdk_root, minimum, sdk == "iphonesimulator"};
#endif
}

void strip_native_arch(Strings &flags) {
    const auto arch = std::find(flags.begin(), flags.end(), "-arch");
    if (arch == flags.end()) return;
    utsname host{};
    if (uname(&host) != 0) os_error("uname");
    const std::string machine = host.machine;
    if (std::string(host.sysname) != "Darwin" ||
        std::count(flags.begin(), flags.end(), "-arch") != 1 || arch + 1 == flags.end() ||
        (machine != "arm64" && machine != "x86_64") || *(arch + 1) != machine)
        fail("Cross-architecture or universal CMake compilation is not supported.");
    flags.erase(arch, arch + 2);
}

std::string normalize_macos_deployment_target(const std::string &version) {
    if (version.empty()) return {};
    static const std::regex syntax(R"(([1-9][0-9]?)[.]([0-9]{1,2})([.]([0-9]{1,2}))?)");
    std::smatch parts;
    if (!std::regex_match(version, parts, syntax))
        fail("Expected a macOS deployment target in MAJOR.MINOR[.PATCH] format.");
    const auto minor = std::stoul(parts[2].str());
    const auto patch = parts[4].matched ? std::stoul(parts[4].str()) : 0;
    return parts[1].str() + "." + std::to_string(minor) + (patch ? "." + std::to_string(patch) : "");
}

void strip_verified_macos_toolchain_flags(Strings &flags, const fs::path &sdk_root,
                                          const std::string &minimum) {
    strip_native_arch(flags);
    bool sdk = false, deployment = false;
    unsigned targets = 0;
    auto verify_version = [&](const std::string &version) {
        if (minimum.empty() || version.empty() || normalize_macos_deployment_target(version) != minimum)
            fail("The macOS compile deployment target does not match CMAKE_OSX_DEPLOYMENT_TARGET.");
    };
    const std::string deployment_prefix = "-mmacosx-version-min=";
    static const std::regex triple(R"(arm64-apple-macosx?([0-9.]+))");
    Strings remaining;
    for (size_t i = 0; i < flags.size(); ++i) {
        const auto &flag = flags[i];
        if (flag == "-isysroot") {
            if (sdk || i + 1 == flags.size()) fail("Expected at most one macOS compile SDK path.");
            const fs::path path = flags[++i];
            std::error_code ec;
            if (!path.is_absolute() || fs::canonical(path, ec) != sdk_root || ec)
                fail("The macOS compile sysroot does not match the selected Xcode SDK.");
            sdk = true;
        } else if (!minimum.empty() && flag.rfind(deployment_prefix, 0) == 0) {
            if (deployment) fail("Repeated macOS compile deployment flag.");
            verify_version(flag.substr(deployment_prefix.size()));
            deployment = true;
        } else if (!minimum.empty() &&
                   (flag == "-target" || flag == "--target" || flag.rfind("--target=", 0) == 0)) {
            std::string value;
            if (flag.rfind("--target=", 0) == 0) value = flag.substr(9);
            else if (i + 1 < flags.size()) value = flags[++i];
            std::smatch match;
            if (!std::regex_match(value, match, triple))
                fail("Expected a native arm64 macOS compile target triple.");
            verify_version(match[1].str());
            // Ninja may emit both the verified compiler target and the same
            // target from the toolchain's flags. Validate each one before omitting it.
            if (++targets > 2) fail("Too many macOS compile target flags.");
        } else if (flag.rfind("-target", 0) == 0 || flag.rfind("--target", 0) == 0 ||
                   flag.rfind("-isysroot", 0) == 0 || flag.rfind("--sysroot", 0) == 0 ||
                   (flag.rfind("-m", 0) == 0 && flag.find("-version-min") != std::string::npos)) {
            fail("Unexpected target or deployment override in the macOS toolchain compile flags: " + flag);
        } else {
            remaining.push_back(flag);
        }
    }
    if (!minimum.empty() && !deployment && targets == 0)
        fail("The CMake compile flags do not confirm CMAKE_OSX_DEPLOYMENT_TARGET.");
    flags = std::move(remaining);
}

void strip_verified_ios_flags(Strings &flags, const fs::path &sdk_root,
                              const std::string &minimum, bool simulator) {
    const auto deployment = (simulator ? std::string("-mios-simulator-version-min=")
                                       : std::string("-miphoneos-version-min=")) + minimum;
    bool arch = false, sdk = false, version = false;
    Strings remaining;
    for (size_t i = 0; i < flags.size(); ++i) {
        const auto &flag = flags[i];
        if (flag == "-arch") {
            if (arch || i + 1 == flags.size() || flags[++i] != "arm64")
                fail("Expected one arm64 architecture in the iOS CMake compile flags.");
            arch = true;
        } else if (flag == "-isysroot") {
            if (sdk || i + 1 == flags.size())
                fail("Expected one SDK path in the iOS CMake compile flags.");
            const fs::path path = flags[++i];
            std::error_code ec;
            if (!path.is_absolute() || fs::canonical(path, ec) != sdk_root || ec)
                fail("The iOS compile sysroot does not match the selected Xcode SDK.");
            sdk = true;
        } else if (flag == deployment) {
            if (version) fail("Multiple iOS deployment flags in the CMake compile group.");
            version = true;
        } else if (flag == "-target" || flag.rfind("-target=", 0) == 0 ||
                   flag == "--target" || flag.rfind("--target=", 0) == 0 ||
                   (flag.rfind("-m", 0) == 0 && flag.find("-version-min") != std::string::npos)) {
            fail("Unexpected target or deployment override in the iOS CMake compile flags: " + flag);
        } else {
            remaining.push_back(flag);
        }
    }
    if (!arch || !sdk || !version)
        fail("Expected architecture, SDK and deployment flags in the iOS CMake compile group.");
    flags = std::move(remaining);
}

void validate_shared_link(const Json &link) {
    if (populated(link, "lto") || populated(link, "sysroot"))
        fail("LTO and custom sysroots are not supported for shared libraries.");
    Strings flags;
    for (const auto &entry : link.value("commandFragments", Json::array())) {
        const auto &fragment = entry.at("fragment").get<std::string>();
        const auto tokens = split_flags(fragment);
        if (tokens.empty()) continue;
        if (entry.at("role") != "flags") fail("Unsupported shared link fragment: " + fragment);
        flags.insert(flags.end(), tokens.begin(), tokens.end());
    }
    strip_native_arch(flags);
    for (const auto &flag : flags) {
#if defined(__APPLE__)
        if (flag == "-dynamiclib" || flag == "-Wl,-headerpad_max_install_names") continue;
#else
        if (flag == "-shared") continue;
#endif
        fail("Unsupported shared link flag: " + flag);
    }
}

fs::path read_static_archive(const Json &target, const fs::path &build_root) {
    const auto artifacts = target.value("artifacts", Json::array());
    if (artifacts.size() != 1) fail("Expected exactly one static dependency archive.");
    const auto path = fs::weakly_canonical(build_root / artifacts.at(0).at("path").get<std::string>());
    if (!within(build_root, path) || path.extension() != ".a")
        fail("Invalid static dependency archive: " + path.string());
    return path;
}

void validate_executable_link(const Json &target, const fs::path &build_root,
                              const std::string &generator, const std::vector<fs::path> &archives) {
    const auto &link = target.at("link");
    if (populated(link, "lto") || populated(link, "sysroot"))
        fail("LTO and custom sysroots are not supported for executables.");
    // Makefiles runs link.txt in the target's build subdirectory; Ninja starts at the top.
    auto working_directory = build_root;
    if (generator == "Unix Makefiles") {
        const auto subdirectory = target.at("paths").at("build").get<std::string>();
        working_directory = fs::weakly_canonical(build_root / subdirectory);
        if (!within(build_root, working_directory))
            fail("Executable link working directory is outside the build tree.");
    } else if (generator != "Ninja" && generator != "Ninja Multi-Config") {
        fail("Unsupported CMake generator for executables: " + generator);
    }
    std::size_t matched = 0;
    Strings flags;
    for (const auto &entry : link.value("commandFragments", Json::array())) {
        const auto &fragment = entry.at("fragment").get<std::string>();
        const auto tokens = split_flags(fragment);
        if (tokens.empty()) continue;
        const auto &role = entry.at("role");
        if (role == "flags") {
            flags.insert(flags.end(), tokens.begin(), tokens.end());
        } else if (role == "libraries" && tokens.size() == 1 && matched < archives.size() &&
                   !tokens.front().empty() && tokens.front().front() != '-' &&
                   fs::weakly_canonical(working_directory / tokens.front()) == archives.at(matched)) {
            ++matched;
        } else {
            fail("Unsupported executable link fragment: " + fragment);
        }
    }
    strip_native_arch(flags);
    for (const auto &flag : flags) {
#if defined(__APPLE__)
        // CMake's Darwin driver defaults. No search paths or dylib inputs are accepted.
        if (flag == "-Wl,-search_paths_first" || flag == "-Wl,-headerpad_max_install_names") continue;
#endif
        fail("Unsupported executable link flag: " + flag);
    }
    if (matched != archives.size())
        fail("Executable link command did not contain its full declared archive chain.");
}

std::set<fs::path> read_object_artifacts(const Json &target, const fs::path &build_root) {
    const auto name = target.at("name").get<std::string>();
    std::set<fs::path> artifacts;
    for (const auto &artifact : target.value("artifacts", Json::array())) {
        const auto path = fs::weakly_canonical(build_root / artifact.at("path").get<std::string>());
        if (!within(build_root, path) || path.extension() != ".o" || !artifacts.insert(path).second)
            fail("Invalid object artifact for " + name + ": " + path.string());
    }
    if (artifacts.empty()) fail("Object library has no reported artifacts: " + name);
    return artifacts;
}

} // namespace cmake2spm
