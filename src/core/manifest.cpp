#include "manifest.hpp"
#include "files.hpp"
#include "resources.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <regex>
#include <sstream>

namespace cmake2spm {

std::string swift(const std::string &value) {
    static const std::regex supported("[A-Za-z0-9_./+= -]*");
    if (!std::regex_match(value, supported)) fail("Unsupported Swift string: " + value);
    return nlohmann::json(value).dump();
}

std::string render_manifest(const fs::path &root, const std::string &module_name,
                            const std::map<std::string, Target> &converted, const Target &primary,
                            const std::string &c_dialect, const std::string &cxx_standard,
                            const PackageMappings &mappings, const Strings &resources,
                            const std::string &macos_minimum, bool has_configured_resources,
                            const Strings &product_ids, const Strings &target_excludes,
                            const std::string &ios_minimum) {
    const bool has_resources = has_configured_resources || !resources.empty();
    const auto name = swift(module_name);
    const auto resource_name = swift(module_name + "Resources");
    std::ostringstream output;
    const bool linux_artifact = std::any_of(mappings.binaries.begin(), mappings.binaries.end(),
                                           [](const auto &entry) { return entry.second.linux_artifact; });
    output << "// swift-tools-version: " << (linux_artifact ? "6.2" : "5.9") << '\n'
           << "// Generated from CMake File API. Do not edit by hand.\n"
           << "import PackageDescription\n\n"
           << "let package = Package(\n"
           << "    name: " << name << ",\n";
    if (!macos_minimum.empty() || !ios_minimum.empty()) {
        output << "    platforms: [";
        if (!macos_minimum.empty()) output << ".macOS(" << swift(macos_minimum) << ")";
        if (!ios_minimum.empty()) {
            if (!macos_minimum.empty()) output << ", ";
            output << ".iOS(" << swift(ios_minimum) << ")";
        }
        output << "],\n";
    }
    output << "    products: [";
    const auto emit_product = [&](const Target &target) {
        const auto product = swift(target.name);
        output << "." << (target.executable ? "executable" : "library")
               << "(name: " << product << (target.dynamic ? ", type: .dynamic" : "")
               << ", targets: [" << product << "])";
    };
    if (product_ids.empty()) emit_product(primary);
    else for (std::size_t i = 0; i < product_ids.size(); ++i) {
        if (i != 0) output << ", ";
        emit_product(converted.at(product_ids[i]));
    }
    if (has_resources) output << ", .library(name: " << resource_name << ", targets: [" << resource_name << "])";
    output << "],\n";
    const auto &package_map = mappings.package;
    if (package_map)
        output << "    dependencies: [.package(url: " << nlohmann::json(package_map->url).dump()
               << ", exact: " << swift(package_map->version) << ")],\n";
    output << "    targets: [\n";
    bool first = true;
    for (const auto &[id, target] : converted) {
        if (!first) output << ",\n";
        first = false;
        output << (target.executable ? "        .executableTarget(\n" : "        .target(\n")
               << "            name: " << swift(target.name) << ",\n";
        if (!target.dependencies.empty())
            output << "            dependencies: [" << join(target.dependencies) << "],\n";
        output << "            path: " << swift(target.directory.generic_string()) << ",\n";
        Strings excluded;
        if (has_resources) {
            excluded.push_back(swift(resource_target_directory));
            for (const auto &file : resources) excluded.push_back(swift(file));
        }
        for (const auto &path : target_excludes) excluded.push_back(swift(path));
        if (!excluded.empty()) output << "            exclude: [" << join(excluded) << "],\n";
        output << "            sources: [" << join(target.sources) << "],\n";
        if (!target.executable)
            output << "            publicHeadersPath: " << swift(target.headers.lexically_relative(root / target.directory).generic_string()) << ",\n";
        output << (target.cxx ? "            cxxSettings: [" : "            cSettings: [") << join(target.settings) << "],\n"
               << "            linkerSettings: [" << join(target.libraries) << "]\n"
               << "        )";
    }
    if (has_resources)
        output << ",\n        .target(name: " << resource_name << ", path: " << swift(resource_target_directory)
               << ", resources: [.copy(\"Data\")])";
    for (const auto &[target, binary] : mappings.binaries) {
        output << ",\n        .binaryTarget(name: " << swift(binary.name);
        if (binary.url.empty()) output << ", path: " << swift(binary.path.generic_string());
        else output << ", url: " << nlohmann::json(binary.url).dump()
                    << ", checksum: " << swift(binary.checksum);
        output << ")";
    }
    output << "\n    ]";
    if (!c_dialect.empty()) output << ",\n    cLanguageStandard: ." << c_dialect;
    if (!cxx_standard.empty()) output << ",\n    cxxLanguageStandard: ." << cxx_standard;
    output << "\n)\n";
    return output.str();
}

} // namespace cmake2spm
