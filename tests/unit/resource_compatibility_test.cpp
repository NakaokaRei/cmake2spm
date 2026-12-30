#include "resource_compatibility.hpp"
#include "files.hpp"

#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace cmake2spm;

namespace {
template <class Action>
void rejects(Action action, std::string_view expected) {
    try {
        action();
    } catch (const std::runtime_error &error) {
        if (std::string_view(error.what()).find(expected) == std::string_view::npos)
            throw;
        return;
    }
    throw std::runtime_error("Expected rejection: " + std::string(expected));
}

void mappings() {
    PackageMappings mappings;
    mappings.package = PackageMapping{};
    // Configured-only resources also require the binary mapping restriction.
    rejects([&] { ResourceCompatibility checked(true, "/project", {}, mappings); },
            "require binaryTarget mappings");
    ResourceCompatibility disabled(false, "/project", {"Vendor/lib.a"}, mappings);
    disabled.reject_archive("/project/Vendor/lib.a");
    disabled.reject_bundle("Vendor");
    mappings.package.reset();
    BinaryMapping binary;
    binary.name = "Vendor";
    binary.path = "Vendor/Vendor.xcframework";
    binary.url = "https://example.invalid/vendor.zip";
    mappings.binaries.emplace("Imported", binary);
    rejects([&] { ResourceCompatibility checked(true, "/project", {}, mappings); },
            "require a local XCFramework");
    mappings.binaries.at("Imported").url.clear();
    rejects([&] { ResourceCompatibility checked(true, "/project", {"vendor/vendor.xcframework/Data.json"}, mappings); },
            "overlaps an XCFramework mapping: vendor/vendor.xcframework/data.json");
    ResourceCompatibility checked(true, "/project", {"Vendor/Vendor.xcframework2/other.json"}, mappings);
    checked.reject_bundle("Vendor/Vendor.xcframework");
}

void path_collisions() {
    ResourceCompatibility checked(true, "/project",
        {"Vendor/Archive.a", "Bundles/Kit.xcframework/Resources/data.bin", "Deps/Lib/data.txt"}, {});
    rejects([&] { checked.reject_archive("/project/vendor/archive.a"); }, "overlaps a linked binary archive");
    rejects([&] { checked.reject_bundle("bundles/KIT.xcframework"); }, "overlaps an XCFramework mapping");
    rejects([&] { checked.reject_fetched_tree("/project/deps/lib"); }, "overlaps a FetchContent source tree");
    checked.reject_archive("/other/Vendor/Archive.a");
    checked.reject_archive("/project/Vendor/Other.a");
    checked.reject_bundle("Bundles/Kit.xcframework2");
    checked.reject_fetched_tree("/project/Deps/Lib2");
}

void target_collisions() {
    ResourceCompatibility checked(true, "/project", {"Source/reader.c", "data.txt"}, {});
    Target root;
    root.name = "Reader";
    std::map<std::string, Target> targets{{"root", root}};
    checked.validate_targets("Reader", {}, targets, {"src/reader.c"});
    rejects([&] { checked.validate_targets("Reader", {}, targets, {"source/READER.c"}); },
            "overlaps a compiled source: Source/reader.c");
    BinaryMapping binary;
    binary.name = "readerRESOURCES";
    rejects([&] { checked.validate_targets("Reader", {{"binary", binary}}, targets, {}); },
            "collides with a mapped binary target");
    Target leaf;
    leaf.name = "ReaderResources";
    targets.emplace("leaf", leaf);
    rejects([&] { checked.validate_targets("Reader", {}, targets, {}); },
            "collides with a converted CMake target");
    targets.erase("leaf");
    targets.at("root").executable = true;
    rejects([&] { checked.validate_targets("Reader", {}, targets, {}); },
            "require local static libraries or one standalone shared library");
    targets.at("root").executable = false;
    targets.at("root").object_artifacts.insert("object.o");
    rejects([&] { checked.validate_targets("Reader", {}, targets, {}); },
            "require local static libraries or one standalone shared library");
    targets.at("root").object_artifacts.clear();
    targets.at("root").dynamic = true;
    checked.validate_targets("Reader", {}, targets, {});
    binary.name = "Other";
    rejects([&] { checked.validate_targets("Reader", {{"binary", binary}}, targets, {}); },
            "with a mapped binary require local static libraries");
    leaf.name = "Other";
    targets.emplace("leaf", leaf);
    rejects([&] { checked.validate_targets("Reader", {}, targets, {}); },
            "require local static libraries or one standalone shared library");
    ResourceCompatibility disabled(false, "/project", {"Source/reader.c"}, {});
    disabled.validate_targets("Reader", {{"binary", binary}}, targets, {"source/reader.c"});
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name(argv[1]);
        if (name == "mappings") mappings();
        else if (name == "path_collisions") path_collisions();
        else if (name == "target_collisions") target_collisions();
        else return 2;
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
