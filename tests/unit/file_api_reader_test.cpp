#include "cmake.hpp"
#include "files.hpp"

#include <iostream>
#include <stdexcept>
#include <string_view>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace cmake2spm;

namespace {
void check(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}

template<class Action>
void rejects(Action action, std::string_view expected) {
    try {
        action();
    } catch (const std::exception &error) {
        check(std::string_view(error.what()).find(expected) != std::string_view::npos, error.what());
        return;
    }
    throw std::runtime_error("Expected rejection: " + std::string(expected));
}

struct Fixture {
    TempDirectory temporary;
    fs::path root = temporary.path;
    fs::path reply = root / "build/.cmake/api/v1/reply";
    fs::path outside = root / "outside";
    Fixture() {
        fs::create_directories(reply);
        fs::create_directories(outside);
        create_file(reply / "valid.json", R"({"value":42})");
        create_file(outside / "marker.json", R"({"value":73})");
    }
};

void valid() {
    Fixture f;
    const auto file = reply_file(f.reply, Json{{"jsonFile", "valid.json"}});
    check(read_reply(file).at("value") == 42, "Regular metadata read failed");
    create_file(f.reply / "index-one.json", R"({"version":1})");
    check(read_file_api_index(f.reply).at("version") == 1, "Regular index read failed");
    // A trusted temp parent alias is resolved at creation, before CMake runs.
    fs::create_directory_symlink(f.outside, f.root / "temporary-alias");
    TempDirectory aliased(f.root / "temporary-alias");
    check(aliased.path == fs::canonical(aliased.path), "Temporary path was not canonicalized");
    create_file(aliased.path / "meta.json", "{}");
    check(read_reply(aliased.path / "meta.json").is_object(), "Canonical temporary path failed");
}

void symlinks() {
    Fixture f;
    fs::create_symlink(f.outside / "marker.json", f.reply / "alias.json");
    rejects([&]{ read_reply(reply_file(f.reply, Json{{"jsonFile", "alias.json"}})); }, "without symlinks");
    fs::create_symlink(f.outside / "marker.json", f.reply / "index-link.json");
    rejects([&]{ read_file_api_index(f.reply); }, "without symlinks");
    fs::remove(f.reply / "index-link.json");

    // An aliased directory containing otherwise regular JSON is rejected.
    create_file(f.outside / "index-one.json", "{}");
    fs::remove_all(f.reply);
    fs::create_directory_symlink(f.outside, f.reply);
    rejects([&]{ read_file_api_index(f.reply); }, "without symlinks");
    rejects([&]{ read_reply(reply_file(f.reply, Json{{"jsonFile", "marker.json"}})); }, "without symlinks");
}

void filenames() {
    Fixture f;
    create_file(f.reply / "ordinary", "{}");
    auto nul_name = std::string("ordinary");
    nul_name.push_back('\0');
    nul_name += ".json";
    for (const auto &name : {nul_name, std::string("../marker.json"), std::string("/marker.json"),
                            std::string("ordinary"), std::string("bad\n.json")}) {
        rejects([&]{ reply_file(f.reply, Json{{"jsonFile", name}}); }, "Invalid File API reply filename");
    }
    rejects([&]{ read_reply(f.reply / fs::path(nul_name)); }, "Invalid metadata file path");
    rejects([&]{ reply_file(f.reply, Json{{"jsonFile", 17}}); }, "type_error");
    rejects([&]{ read_reply(f.reply / "../reply/valid.json"); }, "Invalid metadata directory path");
}

void special_files() {
    Fixture f;
    const auto fifo = f.reply / "fifo.json";
    check(mkfifo(fifo.c_str(), 0600) == 0, "Cannot create controlled FIFO");
    rejects([&]{ read_reply(fifo); }, "Expected regular metadata file");
    fs::create_directory(f.reply / "directory.json");
    rejects([&]{ read_reply(f.reply / "directory.json"); }, "Expected regular metadata file");
    const auto big = f.reply / "oversize.json";
    const int fd = open(big.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    check(fd >= 0, "Cannot create controlled sparse file");
    const int resized = ftruncate(fd, 64LL * 1024 * 1024 + 1);
    close(fd);
    check(resized == 0, "Cannot size controlled sparse file");
    rejects([&]{ read_reply(big); }, "64 MiB size limit");
}

void malformed() {
    Fixture f;
    create_file(f.reply / "malformed.json", "{not-json");
    rejects([&]{ read_reply(f.reply / "malformed.json"); }, "parse_error");
    create_file(f.reply / "index-one.json", "{}");
    create_file(f.reply / "index-two.json", "{}");
    rejects([&]{ read_file_api_index(f.reply); }, "Multiple CMake File API indexes");
}
} // namespace

int main(int argc, char **argv) {
    try {
        check(argc == 2, "Expected test case");
        const std::string_view which(argv[1]);
        if (which == "valid") valid();
        else if (which == "symlinks") symlinks();
        else if (which == "filenames") filenames();
        else if (which == "special_files") special_files();
        else if (which == "malformed") malformed();
        else throw std::runtime_error("Unknown test case");
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
