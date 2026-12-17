#include "manifest.hpp"

#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace cmake2spm;

namespace {
const fs::path root = "/example";

void check(bool condition, const char *reason) {
    if (!condition) throw std::runtime_error(reason);
}

std::string manifest(const Target &target, const PackageMappings &mappings = {},
                     const Strings &resources = {}, const std::string &macos_minimum = {}) {
    return render_manifest(root, target.name, {{target.name, target}}, target,
                           target.cxx ? "" : "c17", target.cxx ? "cxx17" : "",
                           mappings, resources, macos_minimum);
}

Target library() {
    Target target;
    target.name = "Adder";
    target.headers = root / "include";
    target.sources = {swift("src/adder.c")};
    return target;
}

void static_library() {
    const auto result = manifest(library());
    check(result == R"(// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "Adder",
    products: [.library(name: "Adder", targets: ["Adder"])],
    targets: [
        .target(
            name: "Adder",
            path: ".",
            sources: ["src/adder.c"],
            publicHeadersPath: "include",
            cSettings: [],
            linkerSettings: []
        )
    ],
    cLanguageStandard: .c17
)
)", "unexpected C static library manifest");
}

void executable() {
    Target target;
    target.name = "Tool";
    target.executable = true;
    target.cxx = true;
    target.sources = {swift("src/main.cpp")};
    target.settings = {R"(.headerSearchPath("deps/include"))"};
    const auto result = manifest(target, {}, {}, "10.15");
    check(result.find(R"(platforms: [.macOS("10.15")])") != std::string::npos,
          "missing explicit macOS minimum");
    check(result.find(".executableTarget(") != std::string::npos &&
              result.find("publicHeadersPath") == std::string::npos,
          "executable should have no public headers");
    check(result.find(R"(cxxSettings: [.headerSearchPath("deps/include")])") != std::string::npos &&
              result.find("cxxLanguageStandard: .cxx17") != std::string::npos &&
              result.find("cSettings:") == std::string::npos,
          "C++ settings should remain on the executable");
}

void multiple_products() {
    const auto core = library();
    auto tool = core;
    tool.name = "Tool";
    tool.executable = true;
    tool.dependencies = {swift(core.name)};
    auto shared = core;
    shared.name = "Shared";
    shared.dynamic = true;
    const auto result = render_manifest(root, "Multi", {{"core", core}, {"tool", tool}, {"shared", shared}},
                                        core, "c17", "", {}, {}, "", false, {"tool", "shared"});
    check(result.find(R"(name: "Multi",)") != std::string::npos, "wrong package name");
    check(result.find(R"(products: [.executable(name: "Tool", targets: ["Tool"]), .library(name: "Shared", type: .dynamic, targets: ["Shared"])])")
          != std::string::npos, "invalid product list for library and executable");
    check(result.find(R"(dependencies: ["Adder"])") != std::string::npos &&
          result.find(R"(.library(name: "Adder")") == std::string::npos,
          "a shared dependency must be a target but not an extra product");
}

void binary_resources() {
    PackageMappings mappings;
    mappings.binaries.emplace("Math::Math", BinaryMapping{"Math", "Vendor/Math.xcframework", "", "", {}});
    auto target = library();
    target.dependencies = {swift("Math")};
    const auto binary_only = manifest(target, mappings);
    check(binary_only.find(R"(dependencies: ["Math"])") != std::string::npos &&
              binary_only.find(R"(.binaryTarget(name: "Math", path: "Vendor/Math.xcframework"))") != std::string::npos,
          "missing local binary target or dependency edge");

    const auto data_only = manifest(library(), {}, {"assets/table.csv"});
    check(data_only.find(R"(.library(name: "AdderResources", targets: ["AdderResources"]))") != std::string::npos &&
              data_only.find(R"(exclude: ["SwiftPMResources", "assets/table.csv"])") != std::string::npos &&
              data_only.find(R"(resources: [.copy("Data")])") != std::string::npos,
          "resources should be staged in a separate product");
}

void ios_deployment() {
    const auto target = library();
    const auto ios = render_manifest(root, target.name, {{target.name, target}}, target,
                                     "c17", "", {}, {}, "", false, {}, {}, "16.0");
    check(ios.find(R"(platforms: [.iOS("16.0")])") != std::string::npos,
          "missing explicit iOS deployment minimum");
    const auto both = render_manifest(root, target.name, {{target.name, target}}, target,
                                      "c17", "", {}, {}, "13.0", false, {}, {}, "16.0");
    check(both.find(R"(platforms: [.macOS("13.0"), .iOS("16.0")])") != std::string::npos,
          "missing macOS plus iOS deployment minimums");
}

void invalid_string() {
    try {
        swift("unsafe\"file.cpp");
    } catch (const std::runtime_error &error) {
        check(std::string_view(error.what()).find("Unsupported Swift string") == 0,
              "wrong diagnostic for an unsupported Swift string");
        return;
    }
    throw std::runtime_error("an unsupported Swift string was accepted");
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name = argv[1];
        if (name == "static_library") static_library();
        else if (name == "executable") executable();
        else if (name == "multiple_products") multiple_products();
        else if (name == "binary_resources") binary_resources();
        else if (name == "ios_deployment") ios_deployment();
        else if (name == "invalid_string") invalid_string();
        else return 2;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
