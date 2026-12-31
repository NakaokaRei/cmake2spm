#include "files.hpp"
#include "xcframework_discovery.hpp"

#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace cmake2spm;

namespace {

void check(bool condition, const char *reason) {
    if (!condition) throw std::runtime_error(reason);
}

struct Fixture {
    TempDirectory temp;
    fs::path root = fs::canonical(temp.path);
    fs::path bundle = "Vendor/Example.xcframework";
    fs::path archive = root / bundle / "ios-arm64/libExample.a";
    Json backtrace = {
        {"commands", Json::array({"target_link_libraries"})},
        {"nodes", Json::array({Json{{"command", 0}}})}
    };
    Json owner = {
        {"backtraceGraph", backtrace},
        {"linkLibraries", Json::array({Json{{"id", "binary"}, {"backtrace", 0}}})}
    };
    std::map<std::string, Json> entries = {{"binary", Json{{"jsonFile", "binary.json"}}}};

    Fixture() {
        fs::create_directories(archive.parent_path());
        write_import(archive);
    }

    void write_import(const fs::path &artifact) const {
        // Discovery establishes the path; later conversion validates archive bytes.
        create_file(artifact, "fixture");
        fs::remove(root / "binary.json");
        create_file(root / "binary.json", Json{
            {"imported", true}, {"type", "STATIC_LIBRARY"}, {"name", "Example::Binary"},
            {"artifacts", Json::array({Json{{"path", artifact.generic_string()}}})}
        }.dump());
    }

    auto discover(bool forward = false) const {
        return infer_existing_apple_bundles(root, owner, root, entries, forward);
    }
};

void direct() {
    Fixture fixture;
    const auto result = fixture.discover();
    check(result.size() == 1 && result.front().first == "Example::Binary",
          "a direct named import must be detected");
    const auto &mapping = result.front().second;
    check(mapping.name == "Example" && mapping.path == fixture.bundle && mapping.url.empty(),
          "an existing binary must use its local, package-relative XCFramework");
}

void not_an_existing_bundle() {
    Fixture fixture;
    fixture.owner["linkLibraries"][0]["fromDependency"] = "other";
    check(fixture.discover().empty(), "an inherited link cannot establish ownership");
    fixture.owner["linkLibraries"][0].erase("fromDependency");
    fixture.write_import(fixture.root / "libBare.a");
    check(fixture.discover().empty(), "a bare archive cannot establish an existing bundle");
}

void forwarded() {
    Fixture fixture;
    fixture.entries.emplace("wrapper", Json{{"jsonFile", "wrapper.json"}});
    fixture.owner["linkLibraries"][0]["id"] = "wrapper";
    create_file(fixture.root / "wrapper.json", Json{
        {"type", "INTERFACE_LIBRARY"}, {"backtraceGraph", fixture.backtrace},
        {"interfaceLinkLibraries", Json::array({Json{{"id", "binary"}, {"backtrace", 0}}})}
    }.dump());
    check(fixture.discover().empty(), "interface candidate discovery must be opt-in");
    const auto result = fixture.discover(true);
    check(result.size() == 1 && result.front().first == "Example::Binary" &&
          result.front().second.path == fixture.bundle, "discovery must resolve the named binary leaf");
}

void macos_forwarded_bare() {
    Fixture fixture;
    fixture.write_import(fixture.root / "libBare.a");
    check(infer_existing_macos_forwarded_bundles(fixture.root, fixture.owner, fixture.root,
          fixture.entries, "13.0").empty(), "direct imports must not enable automatic forwarding");
    fixture.entries.emplace("wrapper", Json{{"jsonFile", "wrapper.json"}});
    fixture.owner["linkLibraries"][0]["id"] = "wrapper";
    create_file(fixture.root / "wrapper.json", Json{
        {"type", "INTERFACE_LIBRARY"}, {"backtraceGraph", fixture.backtrace},
        {"interfaceLinkLibraries", Json::array({Json{{"id", "binary"}, {"backtrace", 0}}})}
    }.dump());
    const auto rejects = [&](std::string_view diagnostic) {
        try {
            (void)infer_existing_macos_forwarded_bundles(fixture.root, fixture.owner, fixture.root,
                fixture.entries, "13.0");
        } catch (const std::exception &error) {
            return std::string_view(error.what()).find(diagnostic) != std::string_view::npos;
        }
        return false;
    };
    check(rejects("requires a local named static XCFramework import"),
          "an archive outside a verified XCFramework must not be inferred");
    fixture.entries.emplace("inner", Json{{"jsonFile", "inner.json"}});
    fs::remove(fixture.root / "wrapper.json");
    create_file(fixture.root / "wrapper.json", Json{
        {"type", "INTERFACE_LIBRARY"}, {"backtraceGraph", fixture.backtrace},
        {"interfaceLinkLibraries", Json::array({Json{{"id", "inner"}, {"backtrace", 0}}})}
    }.dump());
    const auto write_inner = [&](const char *child) {
        fs::remove(fixture.root / "inner.json");
        create_file(fixture.root / "inner.json", Json{
            {"type", "INTERFACE_LIBRARY"}, {"backtraceGraph", fixture.backtrace},
            {"interfaceLinkLibraries", Json::array({Json{{"id", child}, {"backtrace", 0}}})}
        }.dump());
    };
    write_inner("binary");
    check(rejects("requires a local named static XCFramework import"),
          "nested discovery must reach the same invalid binary leaf");
    write_inner("wrapper");
    check(rejects("Repeated or cyclic macOS INTERFACE forwarding wrapper"),
          "discovery must reject a wrapper cycle");
}

} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2) throw std::runtime_error("expected one test name");
        const std::string_view name(argv[1]);
        if (name == "direct") direct();
        else if (name == "not_an_existing_bundle") not_an_existing_bundle();
        else if (name == "forwarded") forwarded();
        else if (name == "macos_forwarded_bare") macos_forwarded_bare();
        else throw std::runtime_error("unknown test");
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
