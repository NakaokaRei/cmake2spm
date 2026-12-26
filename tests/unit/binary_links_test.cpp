#include "binary_links.hpp"
#include "files.hpp"

#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace cmake2spm;

namespace {
void check(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}
template<class Action>
void rejects(Action action, std::string_view expected) {
    try {
        action();
    } catch (const std::runtime_error &error) {
        check(std::string_view(error.what()).find(expected) != std::string_view::npos, error.what());
        return;
    }
    throw std::runtime_error("Expected rejection: " + std::string(expected));
}

struct Fixture {
    TempDirectory temporary;
    fs::path root = fs::canonical(temporary.path);
    Options options;
    std::string id = "owner", type = "STATIC_LIBRARY", arch = "arm64", minimum;
    std::map<std::string, BinaryMapping> binaries;
    std::vector<FetchContentSource> fetched;
    std::optional<IosDestination> ios;
    VerifiedMacosToolchain toolchain;
    std::map<fs::path, BinarySlice> slices;
    std::map<fs::path, ArchivePackInput> packs;
    std::map<std::string, std::string> used;
    std::set<std::string> names;
    std::set<fs::path> payloads;
    BinaryLinkContext context{options, root, id, binaries, fetched, ios, toolchain, arch,
                              AppleBinaryPlatform::macos, minimum, false, false, false,
                              [](const fs::path &) {}};
    BinaryLinkState state{slices, packs, used, names, payloads};
    TargetBinaryLinks links;
    Target result;
    Json edge = {{"id", "import"}, {"backtrace", 4}};
    Json target = {{"compileDependencies", Json::array({edge})},
                   {"interfaceCompileDependencies", Json::array({edge})},
                   {"interfaceLinkLibraries", Json::array({edge})}};
    Json public_compile = target.at("interfaceCompileDependencies");
    TargetBinaryLinker linker{context, state, links, target, id, type, false, result, public_compile};
};

void provenance() {
    Fixture f;
    check(f.linker.one_edge_at("compileDependencies", "import", 4), "Direct edge not found");
    check(f.linker.publishes_binary_headers("import", 4), "Matching public edges not found");
    check(!f.linker.one_edge_at("compileDependencies", "import", 5), "Wrong link site accepted");
    check(!f.linker.one_edge_at("compileDependencies", "other", 4), "Wrong target accepted");
    f.target["compileDependencies"].push_back(f.edge);
    check(!f.linker.publishes_binary_headers("import", 4), "Duplicate edge accepted");
    f.target["compileDependencies"] = Json::array({Json{{"id", "import"}, {"backtrace", 4}, {"fromDependency", "wrapper"}}});
    check(!f.linker.one_edge_at("compileDependencies", "import", 4), "Transitive edge accepted as direct");
    f.target["compileDependencies"] = Json::array({Json{{"id", "import"}, {"backtrace", 4}, {"fragment", "-lfoo"}}});
    check(!f.linker.one_edge_at("compileDependencies", "import", 4), "Raw fragment accepted as direct");
}

void duplicate_raw() {
    Fixture f;
    const auto archive = f.root / "libRaw.a";
    f.links.used_raw_links.insert(archive);
    rejects([&] { f.linker.add_raw(archive, "file:libRaw.a"); }, "requires a unique archive link");
    check(f.used.empty() && f.slices.empty() && f.packs.empty() && f.result.dependencies.empty(),
          "Rejected raw link changed conversion results");
}

void duplicate_named() {
    Fixture f;
    f.links.binary_links.emplace("import", 4);
    const auto imported = Json{{"name", "Binary"}};
    BinaryMapping mapping;
    mapping.name = "Binary";
    rejects([&] { f.linker.add_named(imported, mapping, "import", 4, false); }, "Duplicate mapped binary link");
    check(f.used.empty() && f.slices.empty() && f.packs.empty() && f.result.dependencies.empty(),
          "Rejected named link changed conversion results");
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name(argv[1]);
        if (name == "provenance") provenance();
        else if (name == "duplicate_raw") duplicate_raw();
        else if (name == "duplicate_named") duplicate_named();
        else return 2;
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
