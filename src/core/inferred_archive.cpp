#include "inferred_archive.hpp"
#include "cmake.hpp"
#include "files.hpp"
#include "conversion.hpp"
#include "configured_headers.hpp"
#include "package_map.hpp"
#include "target_selection.hpp"
#include <algorithm>
#include <cctype>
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
bool cxx_header(const fs::path &path) {
    const auto ext = path.extension();
    return ext == ".hh" || ext == ".hpp" || ext == ".hxx";
}

cmake2spm::InferredArchive declared_headers(const fs::path &source, const Json &target,
                                            bool cxx_consumer) {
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
    require(sets.is_array(), "invalid imported target file set metadata");
    const bool directory_only = sets.empty();
    const auto includes = target.value("interfaceIncludes", Json::array());
    require(includes.is_array() && includes.size() == 1 && !includes[0].value("isSystem", false) &&
            !includes[0].contains("languages"), "need one ordinary include directory proven by CMake");
    fs::path directory;
    if (directory_only) {
        require(target.value("interfaceSources", Json::array()).empty(),
                "an inferred include directory may not have other interface sources");
        const fs::path path = includes[0].at("path").get<std::string>();
        require(path.is_absolute(), "inferred include root must be an absolute CMake path");
        directory = path.lexically_relative(source);
    } else {
        require(sets.size() == 1 && sets[0].value("type", "") == "HEADERS" &&
                sets[0].value("visibility", "") == "INTERFACE", "need exactly one INTERFACE HEADERS file set");
        const auto dirs = sets[0].value("baseDirectories", Json::array());
        require(dirs.is_array() && dirs.size() == 1, "need one public header root");
        directory = dirs[0].get<std::string>();
    }
    const auto root = source / directory;
    require(relative_path(directory) && root == fs::weakly_canonical(root) && fs::is_directory(root) &&
            includes[0].value("path", "") == root.generic_string(),
            "header root is not a canonical project directory");
    const auto folded = [](const fs::path &path) {
        auto key = path.generic_string();
        std::transform(key.begin(), key.end(), key.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return key;
    };
    std::set<fs::path> files;
    if (directory_only) {
        // Without a FILE_SET, the evaluated public include directory is the
        // declaration. Accept only an unambiguous, complete header tree,
        // with C++ suffixes permitted for exclusively C++ Apple consumers.
        // Do not guess around implementation files, symlinks or
        // arbitrary ancillary contents.
        std::set<std::string> tree_entries;
        for (const auto &entry : fs::recursive_directory_iterator(root)) {
            const auto path = entry.path();
            const auto relative = path.lexically_relative(root);
            const auto type = entry.symlink_status().type();
            require(relative_path(relative) && path == fs::weakly_canonical(path) &&
                    tree_entries.insert(folded(relative)).second &&
                    (type == fs::file_type::directory || type == fs::file_type::regular),
                    "inferred include directory contains an unsafe or ambiguous entry");
            if (type == fs::file_type::directory) continue;
            if (relative == "module.modulemap") continue;
            require(relative.extension() == ".h" || (cxx_consumer && cxx_header(relative)),
                    "inferred include directory must contain only C .h headers (or proven C++ headers) and an optional root module map");
            files.insert(relative);
        }
    } else {
        for (const auto &member : target.value("interfaceSources", Json::array())) {
            const fs::path rel = member.at("path").get<std::string>();
            const auto path = source / rel;
            const auto ext = rel.extension();
            require(member.value("fileSetIndex", -1) == 0 &&
                    member.value("fileSetIndexes", Json::array()) == Json::array({0}) &&
                    relative_path(rel) && strict_child(path, root) &&
                    path == fs::weakly_canonical(path) && fs::is_regular_file(path) &&
                    (ext == ".h" || cxx_header(rel)),
                    "unproven header or path outside the file set");
            require(files.insert(path.lexically_relative(root)).second, "duplicate header");
        }
    }
    require(!files.empty(), directory_only ? "inferred include directory has no headers" : "file set has no headers");
    const auto modulemap = root / "module.modulemap";
    if (fs::symlink_status(modulemap).type() == fs::file_type::not_found) {
        // The explicit file set or complete include tree identifies the
        // exact headers. For C++ require an explicit C++ suffix and
        // exclusively C++ compilation. Never rewrite an existing module map.
        const bool has_cxx_header = std::any_of(files.begin(), files.end(), cxx_header);
        const bool cxx_module = cxx_consumer && has_cxx_header;
        require(!has_cxx_header || cxx_module,
                "automatic module map requires declared C .h headers or an exclusively C++ consumer with a C++ header file set");
        for (const auto &entry : fs::recursive_directory_iterator(root)) {
            auto name = entry.path().filename().string();
            std::transform(name.begin(), name.end(), name.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            require(name != "module.modulemap", "automatic module map cannot replace another declared module map");
        }
        const auto target_name = target.at("name").get<std::string>();
        const auto separator = target_name.rfind("::");
        const auto name = separator == std::string::npos ? target_name : target_name.substr(separator + 2);
        require(std::regex_match(name, std::regex("[A-Za-z][A-Za-z0-9_]*")),
                "automatic module map requires a valid imported module name");
        std::string contents = "module " + name + " {\n";
        if (cxx_module) contents += "  requires cplusplus\n";
        for (const auto &file : files)
            contents += "  header \"" + file.generic_string() + "\"\n";
        contents += "  export *\n}\n";
        require(contents.size() <= 16 * 1024, "generated module map is too large");
        return {{}, root, std::move(files), name, contents, directory_only};
    }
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
    require(published == files, directory_only ?
            "modulemap lists different headers from the CMake include directory" :
            "modulemap lists different headers from the CMake file set");
    return {{}, root, std::move(files), syntax[1].str(), {}, directory_only};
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
                                                          const Json &imported,
                                                          bool allow_cxx_module_map) {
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
    const auto groups = consumer.at("compileGroups");
    require(groups.is_array() && !groups.empty(), "consumer has no evaluated compile groups");
    const bool cxx_consumer = allow_cxx_module_map &&
        std::all_of(groups.begin(), groups.end(), [](const Json &group) {
            return group.value("language", "") == "CXX";
        });
    auto output = declared_headers(source, imported, cxx_consumer);
    const bool cxx_headers = cxx_consumer &&
        std::any_of(output.exported_headers.begin(), output.exported_headers.end(), cxx_header);
    for (const auto &group : groups) {
        const auto language = group.at("language").get<std::string>();
        require(language == "C" || language == "CXX", "unsupported consumer language");
        if (output.directory_headers)
            require(language == "C" || cxx_headers,
                    "inferred include directory requires an ordinary C consumer or a proven C++ header tree");
        if (!output.generated_modulemap.empty())
            require(language == "C" || cxx_headers,
                    "automatic module map requires an ordinary C consumer or a proven C++ header tree");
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
    if (!output.generated_modulemap.empty())
        require(archive.filename() == "lib" + output.module + ".a" ||
                archive.filename() == output.module + ".a",
                "automatic module map requires matching imported target and archive names");
    output.archive = archive;
    return output;
}


void cmake2spm::validate_inferred_archive_set(const InferredArchives &archives,
                                               const std::set<std::string> &consumer_modules) {
    const auto folded = [](const fs::path &path) {
        auto spelling = path.generic_string();
        std::transform(spelling.begin(), spelling.end(), spelling.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return fs::path(spelling);
    };
    const auto overlaps = [](const fs::path &left, const fs::path &right) {
        const auto inside = [](const fs::path &parent, const fs::path &child) {
            auto relative = child.lexically_relative(parent);
            return !relative.empty() && !relative.is_absolute() && *relative.begin() != "..";
        };
        return inside(left, right) || inside(right, left);
    };
    std::map<std::string, std::set<fs::path>> header_entries;
    std::set<fs::path> modules;
    for (const auto &module : consumer_modules)
        require(modules.insert(folded(module)).second, "duplicate or colliding source product module");
    for (const auto &[archive_id, archive] : archives) {
        std::set<fs::path> tree_entries;
        for (const auto &member : fs::recursive_directory_iterator(archive.headers_root))
            tree_entries.insert(folded(member.path().lexically_relative(archive.headers_root)));
        require(modules.insert(folded(archive.module)).second,
                "duplicate or colliding inferred binary module");
        for (const auto &[id, existing_headers] : header_entries) {
            const auto &other = archives.at(id);
            require(folded(archive.archive) != folded(other.archive),
                    "duplicate inferred archive path");
            require(!overlaps(folded(archive.headers_root), folded(other.headers_root)),
                    "overlapping inferred archive header roots");
            // Independent module maps may be installed in either search
            // order. Do not let one root shadow a header in another root.
            for (const auto &file : archive.exported_headers)
                require(existing_headers.count(folded(file)) == 0,
                        "colliding inferred archive public header names");
            for (const auto &file : other.exported_headers)
                require(tree_entries.count(folded(file)) == 0,
                        "colliding inferred archive public header names");
        }
        header_entries.emplace(archive_id, std::move(tree_entries));
    }
}


void cmake2spm::validate_mixed_archive_headers(const InferredArchives &archives,
    const std::map<std::string, fs::path> &existing_headers, const std::string &consumer_module) {
    const auto fold = [](const fs::path &value) {
        auto result = value.generic_string();
        std::transform(result.begin(), result.end(), result.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return fs::path(result);
    };
    const auto inside = [](const fs::path &parent, const fs::path &child) {
        const auto relative = child.lexically_relative(parent);
        return !relative.empty() && !relative.is_absolute() && *relative.begin() != "..";
    };
    std::set<fs::path> modules{fold(consumer_module)};
    using HeaderTree = std::pair<std::set<fs::path>, std::set<fs::path>>; // all entries, regular files
    std::map<fs::path, HeaderTree> trees;
    const auto add = [&](const std::string &module, const fs::path &root) {
        require(modules.insert(fold(module)).second, "colliding mixed static binary module");
        require(fs::is_directory(root) && root == fs::canonical(root), "expected canonical mixed static binary headers");
        std::set<fs::path> entries, files;
        for (const auto &member : fs::recursive_directory_iterator(root)) {
            const auto relative = fold(member.path().lexically_relative(root));
            const auto status = member.symlink_status();
            require(fs::is_directory(status) || fs::is_regular_file(status),
                    "mixed static binary headers must be regular files and directories");
            require(entries.insert(relative).second, "case-colliding mixed static binary headers");
            if (fs::is_regular_file(status) && relative != "module.modulemap") files.insert(relative);
        }
        for (const auto &[previous, tree] : trees) {
            require(!inside(previous, fold(root)) && !inside(fold(root), previous),
                    "overlapping mixed static binary header roots");
            for (const auto &file : files)
                require(!tree.first.count(file), "colliding mixed static binary public header names");
            for (const auto &file : tree.second)
                require(!entries.count(file), "colliding mixed static binary public header names");
        }
        trees.emplace(fold(root), HeaderTree{std::move(entries), std::move(files)});
    };
    for (const auto &[id, archive] : archives) add(archive.module, archive.headers_root);
    for (const auto &[module, headers] : existing_headers) add(module, headers);
}

void cmake2spm::merge_inferred_archive_owner(InferredArchives &archives, InferredArchives owner_archives,
                                             const std::string &owner) {
    for (auto &[id, archive] : owner_archives) {
        const auto previous = archives.find(id);
        if (previous == archives.end()) {
            archive.owners.insert(owner);
            archives.emplace(id, std::move(archive));
        } else {
            auto &existing = previous->second;
            require(existing.archive == archive.archive && existing.headers_root == archive.headers_root &&
                    existing.exported_headers == archive.exported_headers && existing.module == archive.module &&
                    existing.generated_modulemap == archive.generated_modulemap &&
                    existing.directory_headers == archive.directory_headers,
                    "shared imported archive resolves to conflicting inputs");
            require(existing.owners.insert(owner).second, "duplicate inferred archive owner");
        }
    }
}

cmake2spm::InferredArchives cmake2spm::infer_private_archives(
    const fs::path &source, const Json &consumer, const std::vector<Json> &imports,
    const std::string &consumer_module, bool allow_cxx_module_map) {
    InferredArchives archives;
    for (const auto &entry : imports)
        require(archives.emplace(entry.at("id").get<std::string>(),
                                 infer_private_archive(source, consumer, entry, allow_cxx_module_map)).second,
                "duplicate inferred CMake archive target");
    validate_inferred_archive_set(archives, {consumer_module});
    return archives;
}

cmake2spm::InferredArchives cmake2spm::infer_mixed_private_archives(
    const fs::path &root, const fs::path &build_root, const fs::path &reply,
    const Json &owner, const std::map<std::string, Json> &abstract_entries,
    const std::string &configuration_name, const std::string &consumer_module,
    const std::string &selected_id) {
    InferredArchives mixed_raw_archives;
    const auto links = owner.value("linkLibraries", Json::array());
    bool eligible = owner.value("type", "") == "STATIC_LIBRARY" &&
        !populated(owner, "archive") && !populated(owner, "objectDependencies") &&
        !populated(owner, "dependencies") && !populated(owner, "orderDependencies") &&
        owner.value("interfaceCompileDependencies", Json::array()).empty();
    // An actual existing STATIC bundle link is required before resolving
    // unrelated UNKNOWN imports. This keeps raw-only conversions on
    // their original, independently validated path.
    const bool has_bundle = std::any_of(links.begin(), links.end(), [&](const Json &edge) {
        const auto found = abstract_entries.find(edge.value("id", ""));
        if (found == abstract_entries.end()) return false;
        const auto node = read_reply(reply_file(reply, found->second));
        const auto artifacts = node.value("artifacts", Json::array());
        if (!node.value("imported", false) || node.value("type", "") != "STATIC_LIBRARY" ||
            artifacts.size() != 1) return false;
        const fs::path archive = artifacts.front().value("path", "");
        return std::any_of(archive.begin(), archive.end(),
            [](const auto &part) { return part.extension() == ".xcframework"; });
    });
    eligible = eligible && has_bundle;
    std::vector<Json> raw;
    bool existing = false;
    for (const auto &edge : links) {
        const auto candidate = abstract_entries.find(edge.value("id", ""));
        if (!eligible || candidate == abstract_entries.end() || edge.contains("fragment") ||
            !is_direct_link(owner, edge)) { eligible = false; break; }
        auto imported = read_reply(reply_file(reply, candidate->second));
        if (!imported.value("imported", false)) { eligible = false; break; }
        if (imported.value("type", "") == "UNKNOWN_LIBRARY")
            imported = resolve_unknown_archive(imported, build_root, configuration_name);
        if (imported.value("type", "") != "STATIC_LIBRARY" ||
            imported.value("artifacts", Json::array()).size() != 1) { eligible = false; break; }
        const fs::path archive = imported.at("artifacts").front().at("path").get<std::string>();
        const auto bundled = std::any_of(archive.begin(), archive.end(),
            [](const auto &part) { return part.extension() == ".xcframework"; });
        if (bundled) {
            const auto direct_at = [&](const char *key) {
                const auto edges = owner.value(key, Json::array());
                return std::count_if(edges.begin(), edges.end(), [&](const Json &link) {
                    return link.value("id", "") == imported.value("id", "") &&
                        !link.contains("fragment") && is_direct_link(owner, link) &&
                        link.value("backtrace", -1) == edge.value("backtrace", -2);
                }) == 1;
            };
            if (!direct_at("compileDependencies") || !direct_at("interfaceLinkLibraries")) {
                eligible = false; break;
            }
            existing = true;
        } else {
            if (!populated(imported, "interfaceIncludes")) { eligible = false; break; }
            raw.push_back(std::move(imported));
        }
    }
    if (eligible && existing && !raw.empty()) {
        merge_inferred_archive_owner(mixed_raw_archives,
            infer_private_archives(root, owner, raw, consumer_module, true), selected_id);
    }
    return mixed_raw_archives;
}

bool cmake2spm::bare_staged_apple_archive_options(const Options &o) {
    // A bare staged invocation is deliberately the only entry point for this
    // first automatic mode. Do not reinterpret a different explicit mode.
    if (!o.multiple_products || !o.auto_headers || !o.product_targets.empty() ||
        o.stage_dir.empty() || o.print_manifest || o.cmake_source != "." ||
        !o.configuration.empty() || !o.defines.empty() || o.executable || o.list_targets ||
        !o.module_name.empty() || !o.target.empty() ||
        o.auto_xcframework || o.ios_device_and_simulator || !o.artifact_triple.empty() || !o.artifact_version.empty() ||
        !o.package_map.empty() || !o.macos_minimum.empty() ||
        o.auto_fetchcontent || !o.fetchcontent_sources.empty() || o.private_interfaces ||
        o.public_interface_headers || o.forward_private_interfaces || o.export_dependency_headers ||
        o.narrow_target_path || o.system_zlib || o.system_sqlite3 || o.preserve_native_link_libraries ||
        o.auto_configured_headers || o.auto_module_header || !o.module_header.empty() ||
        !o.headers.empty() || !o.header.empty() || !o.exported_headers.empty() ||
        !o.public_header_preludes.empty() || !o.generated_headers.empty() ||
        !o.generated_sources.empty() || !o.prebuilt_headers.empty() || !o.build_headers.empty() ||
        !o.build_header_utilities.empty() || !o.fetch_generated_headers.empty() ||
        !o.resources.empty() || !o.resource_dirs.empty() || !o.configured_resources.empty() || !o.resource_extensions.empty() ||
        !o.stage_excludes.empty() || !o.target_excludes.empty() || !o.extra_libraries.empty() ||
        !o.omit.empty() || o.omit_standard_flags || !o.preserve_compiler_flags.empty() ||
        !o.compile_definition_edits.empty() || o.treat_fetched_system_includes_as_normal) return false;
    return true;
}

bool cmake2spm::can_infer_native_apple_archives(const Options &o, const fs::path &root,
                                                const fs::path &build) {
#if !defined(__APPLE__) || !defined(__aarch64__)
    return false;
#endif
    if (!bare_staged_apple_archive_options(o) || fs::is_directory(build / "_deps") ||
        exists_any(root / "SwiftPMBinaryArtifacts")) return false;
    try {
        const auto reply = build / ".cmake/api/v1/reply";
        const auto configuration = read_configuration(reply, o.configuration, nullptr,
                                                        "Automatic native Apple archives");
        const auto selection = select_targets(o, configuration, reply, root, build);
        InferredArchives archives;
        std::set<std::string> modules;
        std::set<fs::path> source_headers;
        for (const auto &id : selection.selected_products) {
            const auto owner = read_reply(reply_file(reply, selection.entries.at(id)));
            if (owner.value("type", "") != "STATIC_LIBRARY" ||
                populated(owner, "archive") || populated(owner, "objectDependencies") ||
                populated(owner, "dependencies") || populated(owner, "orderDependencies") ||
                populated(owner, "interfaceCompileDependencies"))
                return false;
            auto module = owner.at("name").get<std::string>();
            std::replace(module.begin(), module.end(), '-', '_');
            if (!modules.insert(module).second) return false;
            const auto headers = read_public_include(owner, root, build);
            for (const auto &other : source_headers)
                if (within(headers, other) || within(other, headers)) return false;
            source_headers.insert(headers);
            for (const auto &source : owner.at("sources"))
                if (source.value("isGenerated", false) ||
                    within(build, fs::weakly_canonical(root / source.at("path").get<std::string>())))
                    return false;
            std::vector<Json> imports;
            for (const auto &edge : owner.value("linkLibraries", Json::array())) {
                const auto found = selection.abstract_entries.find(edge.value("id", ""));
                if (found == selection.abstract_entries.end() || !is_direct_link(owner, edge) ||
                    edge.contains("fragment")) return false;
                auto imported = read_reply(reply_file(reply, found->second));
                // UNKNOWN needs trace/replay proof; existing bundles have a
                // different selection/verification contract. Neither is guessed.
                if (!imported.value("imported", false) || imported.value("type", "") != "STATIC_LIBRARY" ||
                    imported.value("artifacts", Json::array()).size() != 1)
                    return false;
                const fs::path artifact = imported.at("artifacts").front().at("path").get<std::string>();
                if (std::any_of(artifact.begin(), artifact.end(),
                    [](const auto &part) { return part.extension() == ".xcframework"; }))
                    return false;
                imports.push_back(std::move(imported));
            }
            merge_inferred_archive_owner(archives, infer_private_archives(root, owner, imports, module, true), id);
        }
        if (archives.empty()) return false;
        validate_inferred_archive_set(archives, modules);
        VerifiedMacosToolchain toolchain;
        if (macos_binary_architecture(build, &toolchain, true) != "arm64" ||
            toolchain.sdk_root.empty() || toolchain.minimum.empty()) return false;
        for (const auto &[id, archive] : archives) {
            for (const auto &headers : source_headers)
                if (within(archive.headers_root, headers) || within(headers, archive.headers_root))
                    return false;
            verify_thin_apple_archive(archive.archive, AppleBinaryPlatform::macos, toolchain.minimum);
        }
        return true;
    } catch (const std::exception &) {
        // No mutation or acquisition: normal conversion will diagnose any
        // unsupported import instead of silently generating binary targets.
        return false;
    }
}
