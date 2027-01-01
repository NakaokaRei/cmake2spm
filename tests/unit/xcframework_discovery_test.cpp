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

void ios_flat_forwarded() {
    Fixture fixture;
    const auto write_wrapper = [&](const Json &links) {
        fs::remove(fixture.root / "wrapper.json");
        create_file(fixture.root / "wrapper.json", Json{
            {"type", "INTERFACE_LIBRARY"}, {"backtraceGraph", fixture.backtrace},
            {"interfaceLinkLibraries", links}
        }.dump());
    };
    fixture.entries.emplace("wrapper", Json{{"jsonFile", "wrapper.json"}});
    fixture.owner["linkLibraries"][0]["id"] = "wrapper";
    const Json binary{{"id", "binary"}, {"backtrace", 0}}, source{{"id", "local"}, {"backtrace", 0}};
    const auto discover = [&](AppleBinaryPlatform platform) {
        return infer_existing_ios_forwarded_bundles(fixture.root, fixture.owner, fixture.root,
            fixture.entries, platform, "16.0");
    };
    write_wrapper(Json::array({binary}));
    check(discover(AppleBinaryPlatform::ios_device).empty(), "single-leaf discovery stays separate");
    write_wrapper(Json::array({binary, source}));
    // Minimal synthetic Mach-O metadata in a regular ar member, not a linkable binary.
    const auto write_slice = [&](const fs::path &archive, unsigned platform) {
        std::string object;
        for (const auto word : {0xfeedfacfu, 0x0100000cu, 0u, 1u, 1u, 24u, 0u, 0u,
                                0x32u, 24u, platform, 0x00100000u, 0x00100000u, 0u})
            for (unsigned i = 0; i < 4; ++i) object.push_back(static_cast<char>((word >> (i * 8)) & 255));
        fs::create_directories(archive.parent_path() / "Headers");
        fs::remove(archive);
        std::string entry = "fixture.o/      ";
        entry += "0           0     0     100644  56        `\n";
        check(entry.size() == 60 && object.size() == 56, "synthetic archive metadata");
        create_file(archive, "!<arch>\n" + entry + object);
        fs::remove(archive.parent_path() / "Headers/module.modulemap");
        create_file(archive.parent_path() / "Headers/module.modulemap", "module Example {}\n");
    };
    const auto simulator = fixture.root / fixture.bundle / "ios-arm64-simulator/libExample.a";
    create_file(fixture.root / fixture.bundle / "Info.plist", R"plist(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict><key>AvailableLibraries</key><array>
<dict><key>LibraryIdentifier</key><string>ios-arm64</string><key>LibraryPath</key><string>libExample.a</string><key>HeadersPath</key><string>Headers</string><key>SupportedArchitectures</key><array><string>arm64</string></array><key>SupportedPlatform</key><string>ios</string></dict>
<dict><key>LibraryIdentifier</key><string>ios-arm64-simulator</string><key>LibraryPath</key><string>libExample.a</string><key>HeadersPath</key><string>Headers</string><key>SupportedArchitectures</key><array><string>arm64</string></array><key>SupportedPlatform</key><string>ios</string><key>SupportedPlatformVariant</key><string>simulator</string></dict>
</array></dict></plist>)plist");
    write_slice(fixture.archive, 2u);
    write_slice(simulator, 7u);
    const auto device = discover(AppleBinaryPlatform::ios_device);
    check(device.size() == 1 && device.front().first == "Example::Binary" &&
          device.front().second.path == fixture.bundle, "flat forwarding discovers validated device slice");
    const auto rejects = [&](AppleBinaryPlatform platform, std::string_view diagnostic) {
        try { (void)discover(platform); }
        catch (const std::exception &error) { return std::string_view(error.what()).find(diagnostic) != std::string_view::npos; }
        return false;
    };
    check(rejects(AppleBinaryPlatform::ios_simulator, "requires a local named static XCFramework import"),
          "wrong selected slice rejected");
    // Keep the synthetic simulator archive intact while changing File API metadata.
    fs::remove(fixture.root / "binary.json");
    create_file(fixture.root / "binary.json", Json{{"imported", true}, {"type", "STATIC_LIBRARY"},
        {"name", "Example::Binary"}, {"artifacts", Json::array({Json{{"path", simulator.generic_string()}}})}}.dump());
    check(discover(AppleBinaryPlatform::ios_simulator).size() == 1, "valid simulator import is discovered");
    write_slice(simulator, 2u);
    check(rejects(AppleBinaryPlatform::ios_simulator, "Mach-O platform"), "wrong Mach-O platform rejected");
    write_slice(simulator, 7u);
    write_wrapper(Json::array({binary, source, binary}));
    check(rejects(AppleBinaryPlatform::ios_simulator, "requires a local named static XCFramework import"), "duplicate import rejected");
    fixture.entries.emplace("inner", Json{{"jsonFile", "inner.json"}});
    create_file(fixture.root / "inner.json", Json{{"type", "INTERFACE_LIBRARY"}, {"backtraceGraph", fixture.backtrace},
        {"interfaceLinkLibraries", Json::array({source})}}.dump());
    write_wrapper(Json::array({binary, Json{{"id", "inner"}, {"backtrace", 0}}}));
    check(discover(AppleBinaryPlatform::ios_simulator).size() == 1, "nested source wrapper discovered");
    const Json inner{{"id", "inner"}, {"backtrace", 0}};
    const auto write_inner = [&](const Json &links) {
        fs::remove(fixture.root / "inner.json");
        create_file(fixture.root / "inner.json", Json{{"type", "INTERFACE_LIBRARY"},
            {"backtraceGraph", fixture.backtrace}, {"interfaceLinkLibraries", links}}.dump());
    };
    write_wrapper(Json::array({inner}));
    write_inner(Json::array({binary, source}));
    check(discover(AppleBinaryPlatform::ios_simulator).size() == 1, "singleton wrapper with nested binary and source leaves");
    write_inner(Json::array({binary, binary}));
    check(rejects(AppleBinaryPlatform::ios_simulator, "requires a local named static XCFramework import"), "nested duplicate import rejected");
    write_inner(Json::array({Json{{"id", "wrapper"}, {"backtrace", 0}}}));
    check(rejects(AppleBinaryPlatform::ios_simulator, "Repeated or cyclic iOS INTERFACE forwarding wrapper"), "nested cycle rejected");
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
        else if (name == "ios_flat_forwarded") ios_flat_forwarded();
        else throw std::runtime_error("unknown test");
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
