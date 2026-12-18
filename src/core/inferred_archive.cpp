#include "inferred_archive.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>

namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {
cmake2spm::InferredArchive declared_headers(const fs::path &source, const Json &target) {
    static const std::regex component("[A-Za-z0-9_][A-Za-z0-9_.-]*");
    const auto require = [](bool ok, const char *message) {
        if (!ok) throw std::runtime_error(message);
    };
    const auto relative_path = [&](const fs::path &path) {
        return !path.empty() && !path.is_absolute() &&
               std::all_of(path.begin(), path.end(), [&](const auto &p) {
                   return std::regex_match(p.string(), component);
               });
    };
    const auto strict_child = [&](const fs::path &path, const fs::path &parent) {
        const auto rel = path.lexically_relative(parent);
        return relative_path(rel);
    };
    require(target.value("imported", false) && target.value("abstract", false) &&
            target.value("type", "") == "STATIC_LIBRARY", "expected an imported static target");
    const auto sets = target.value("fileSets", Json::array());
    require(sets.is_array() && sets.size() == 1 && sets[0].value("type", "") == "HEADERS" &&
            sets[0].value("visibility", "") == "INTERFACE", "need exactly one INTERFACE HEADERS file set");
    const auto dirs = sets[0].value("baseDirectories", Json::array());
    require(dirs.is_array() && dirs.size() == 1, "need one public header root");
    const fs::path directory = dirs[0].get<std::string>();
    const auto root = source / directory;
    require(relative_path(directory) && root == fs::weakly_canonical(root) && fs::is_directory(root),
            "header root is not a canonical project directory");
    const auto includes = target.value("interfaceIncludes", Json::array());
    require(includes.is_array() && includes.size() == 1 && !includes[0].value("isSystem", false) &&
            !includes[0].contains("languages") && includes[0].value("path", "") == root.generic_string(),
            "need one ordinary include directory proven by CMake");
    std::set<fs::path> files;
    for (const auto &member : target.value("interfaceSources", Json::array())) {
        const fs::path rel = member.at("path").get<std::string>();
        const auto path = source / rel;
        const auto ext = rel.extension();
        require(member.value("fileSetIndex", -1) == 0 &&
                member.value("fileSetIndexes", Json::array()) == Json::array({0}) &&
                relative_path(rel) && strict_child(path, root) &&
                path == fs::weakly_canonical(path) && fs::is_regular_file(path) &&
                (ext == ".h" || ext == ".hh" || ext == ".hpp" || ext == ".hxx"),
                "unproven header or path outside the file set");
        require(files.insert(path.lexically_relative(root)).second, "duplicate header");
    }
    require(!files.empty(), "file set has no headers");
    const auto modulemap = root / "module.modulemap";
    require(modulemap == fs::weakly_canonical(modulemap) &&
            fs::is_regular_file(modulemap) && fs::file_size(modulemap) <= 16 * 1024,
            "root module.modulemap is required");
    std::ifstream reader(modulemap);
    const std::string contents((std::istreambuf_iterator<char>(reader)), {});
    const std::regex simple(R"REGEX(^[[:space:]]*module[[:space:]]+([A-Za-z][A-Za-z0-9_]*)[[:space:]]*\{((?:[[:space:]]*header[[:space:]]+"[A-Za-z0-9_./-]+")+)[[:space:]]*export[[:space:]]+\*[[:space:]]*\}[[:space:]]*$)REGEX");
    std::smatch syntax;
    require(std::regex_match(contents, syntax, simple), "module map must enumerate headers without umbrella or other directives");
    const auto entries = syntax[2].str();
    const std::regex header(R"REGEX(header[[:space:]]+"([^"]+)")REGEX");
    std::set<fs::path> published;
    for (auto m = std::sregex_iterator(entries.begin(), entries.end(), header); m != std::sregex_iterator(); ++m)
        require(published.insert((*m)[1].str()).second, "duplicate modulemap header");
    require(published == files, "modulemap lists different headers from the CMake file set");
    return {{}, root, std::move(files), syntax[1].str()};
}

void require(bool passed, const char *message) {
    if (!passed) throw std::runtime_error(message);
}
bool link_site(const Json &consumer, int n) {
    const auto &trace = consumer.at("backtraceGraph");
    const auto &row = trace.at("nodes").at(n);
    return trace.at("commands").at(row.at("command").get<int>()) == "target_link_libraries";
}

bool has_edge(const Json &target, const char *field, const Json &id, int site) {
    const auto links = target.value(field, Json::array());
    const auto matches = [&](const auto &edge) { return edge.contains("id") && edge.at("id") == id; };
    if (std::count_if(links.begin(), links.end(), matches) != 1) return false;
    const auto edge = std::find_if(links.begin(), links.end(), matches);
    return !edge->contains("fromDependency") && !edge->contains("fragment") &&
           edge->value("backtrace", -1) == site;
}
} // namespace

cmake2spm::InferredArchive cmake2spm::infer_private_archive(const fs::path &source,
                                                          const Json &consumer,
                                                          const Json &imported) {
    require(consumer.value("type", "") == "STATIC_LIBRARY", "expected static consumer");
    require(source == fs::canonical(source) && fs::is_directory(source), "expected staged source root");
    const auto id = imported.at("id");
    const auto links = consumer.value("linkLibraries", Json::array());
    const auto link = std::find_if(links.begin(), links.end(), [&](const auto &row) {
        return row.contains("id") && row.at("id") == id && !row.contains("fromDependency");
    });
    require(link != links.end(), "no direct link to the imported archive");
    const auto site = link->value("backtrace", -1);
    require(site >= 0 && link_site(consumer, site) &&
            has_edge(consumer, "linkLibraries", id, site) &&
            has_edge(consumer, "interfaceLinkLibraries", id, site) &&
            has_edge(consumer, "compileDependencies", id, site),
            "no unique evaluated compile and link relationship");
    const auto public_compile = consumer.value("interfaceCompileDependencies", Json::array());
    require(std::none_of(public_compile.begin(), public_compile.end(), [&](const auto &row) {
        return row.contains("id") && row.at("id") == id;
    }), "public header dependency needs explicit mapping");
    for (const auto *field : {"linkLibraries", "interfaceLinkLibraries", "compileDependencies",
                              "interfaceCompileDependencies", "interfaceDefines", "dependencies",
                              "orderDependencies", "fileDependencies", "objectDependencies",
                              "link", "compileGroups"})
        require(!imported.contains(field) || imported.at(field).empty(),
                "the imported archive has additional usage requirements");
    auto output = declared_headers(source, imported);
    const auto groups = consumer.at("compileGroups");
    require(groups.is_array() && !groups.empty(), "consumer has no evaluated compile groups");
    for (const auto &group : groups) {
        const auto language = group.at("language").get<std::string>();
        require(language == "C" || language == "CXX", "unsupported consumer language");
        const auto includes = group.value("includes", Json::array());
        require(std::count_if(includes.begin(), includes.end(), [&](const auto &include) {
            return fs::path(include.value("path", "")) == output.headers_root &&
                   include.value("backtrace", -1) == site && !include.value("isSystem", false);
        }) == 1, "could not prove ownership of the include root");
    }
    const auto artifacts = imported.at("artifacts");
    require(artifacts.is_array() && artifacts.size() == 1, "expected one configured archive");
    const fs::path archive = artifacts[0].at("path").get<std::string>();
    const auto relative = archive.lexically_relative(source);
    require(archive.is_absolute() && !relative.empty() && !relative.is_absolute() &&
            *relative.begin() != ".." && archive == fs::canonical(archive) &&
            fs::is_regular_file(archive) && archive.extension() == ".a",
            "expected a canonical local static archive");
    output.archive = archive;
    return output;
}
