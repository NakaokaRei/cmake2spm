#include "cmake.hpp"
#include "files.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace cmake2spm;

namespace {
struct Fixture {
    TempDirectory scratch;
    fs::path root = fs::canonical(scratch.path);
    std::vector<fs::path> archives;
    Json target = {{"paths", {{"build", "tools"}}}, {"link", {{"commandFragments", Json::array()}}}};

    Fixture(bool makefiles) {
        fs::create_directories(root / "tools");
        for (const auto *name : {"One", "Two", "Three", "Four"}) {
            auto archive = root / (std::string("lib") + name + ".a");
            archives.push_back(archive);
            target["link"]["commandFragments"].push_back({{"role", "libraries"},
                {"fragment", (makefiles ? fs::path("..") / archive.filename() : archive.filename()).generic_string()}});
        }
    }
};

template<class Action>
void rejects(Action action, std::string_view diagnostic) {
    try { action(); }
    catch (const std::runtime_error &error) {
        if (std::string_view(error.what()).find(diagnostic) != std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("Expected rejection: " + std::string(diagnostic));
}

void valid_chain() {
    Fixture ninja(false), make(true);
    validate_executable_link(ninja.target, ninja.root, "Ninja", ninja.archives);
    validate_executable_link(make.target, make.root, "Unix Makefiles", make.archives);
}

void invalid_chain() {
    Fixture fixture(false);
    auto &fragments = fixture.target["link"]["commandFragments"];
    auto original = fragments;
    std::swap(fragments[1], fragments[2]);
    auto check = [&] { validate_executable_link(fixture.target, fixture.root, "Ninja", fixture.archives); };
    rejects(check, "Unsupported executable link fragment");
    fragments = original;
    fragments.erase(fragments.end() - 1);
    rejects(check, "full declared archive chain");
    fragments = original;
    fragments.push_back(original[0]);
    rejects(check, "Unsupported executable link fragment");
    fragments = original;
    fragments.push_back({{"role", "libraries"}, {"fragment", "-lm"}});
    rejects(check, "Unsupported executable link fragment");
}
}

int main(int argc, char **argv) {
    try {
        if (argc != 2) throw std::runtime_error("Expected a test case");
        const std::string_view name(argv[1]);
        if (name == "valid_chain") valid_chain();
        else if (name == "invalid_chain") invalid_chain();
        else throw std::runtime_error("Unknown test case");
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
