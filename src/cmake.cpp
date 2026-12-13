#include "cmake.hpp"
#include "files.hpp"

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <fstream>
#include <system_error>

#include <spawn.h>
#include <sys/utsname.h>
#include <sys/wait.h>

extern char **environ;

namespace cmake2spm {

namespace {
void run(Strings command) {
    std::vector<char *> argv;
    for (auto &value : command) argv.push_back(value.data());
    argv.push_back(nullptr);
    pid_t pid;
    const int result = posix_spawnp(&pid, argv[0], nullptr, nullptr, argv.data(), environ);
    if (result != 0) throw std::system_error(result, std::generic_category(), command[0]);
    int status;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) os_error("waitpid");
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) fail(command[0] + " failed");
}
} // namespace

void configure(const fs::path &source, const fs::path &build, const Strings &defines) {
    const auto query = build / ".cmake/api/v1/query/codemodel-v2";
    fs::create_directories(query.parent_path());
    create_file(query, "");
    Strings command{"cmake", "-S", source.string(), "-B", build.string()};
    for (const auto &d : defines) command.push_back("-D" + d);
    run(command);
}

fs::path find_reply_index(const fs::path &reply) {
    fs::path index_path;
    for (const auto &entry : fs::directory_iterator(reply)) {
        if (entry.path().filename().string().rfind("index-", 0) == 0 &&
            entry.path().extension() == ".json") {
            if (!index_path.empty()) fail("Multiple CMake File API indexes in temporary build.");
            index_path = entry.path();
        }
    }
    if (index_path.empty()) fail("Missing CMake File API index.");
    return index_path;
}

fs::path reply_file(const fs::path &reply, const Json &entry) {
    const auto filename = fs::path(entry.at("jsonFile").get<std::string>());
    if (filename.filename() != filename || filename.extension() != ".json")
        fail("Invalid File API reply filename.");
    return reply / filename;
}

Json read_reply(const fs::path &path) {
    std::ifstream stream(path);
    if (!stream) fail("Cannot read " + path.string());
    return Json::parse(stream);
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

} // namespace cmake2spm
