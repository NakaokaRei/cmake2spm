#include "public_header_fileset.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <regex>
#include <utility>
#include <vector>

namespace cmake2spm {
namespace {

bool portable_relative(const fs::path &path) {
    static const std::regex component("[A-Za-z0-9_][A-Za-z0-9_.+-]*");
    return !path.empty() && !path.is_absolute() && std::all_of(path.begin(), path.end(), [](const auto &part) {
        return std::regex_match(part.string(), component);
    });
}

// CMake frequently returns a literal BASE_DIRS "." or "../". Accept only
// existing canonical inputs whose raw path never traverses a symlink.
std::optional<fs::path> existing_path(const fs::path &raw) {
    if (!raw.is_absolute()) return {};
    auto cursor = raw.root_path();
    for (const auto &part : raw.relative_path()) {
        if (part.empty() || part == ".") continue;
        if (part == "..") {
            if (cursor == cursor.root_path()) return {};
            cursor = cursor.parent_path();
        } else {
            cursor /= part;
            if (fs::is_symlink(fs::symlink_status(cursor))) return {};
        }
    }
    if (cursor != fs::canonical(raw)) return {};
    return cursor;
}

std::optional<std::set<std::size_t>> member_sets(const Json &member, std::size_t count) {
    const auto index = member.value("fileSetIndex", -1);
    if (index < 0 || static_cast<std::size_t>(index) >= count) return {};
    const auto indexes = member.value("fileSetIndexes", Json::array());
    if (!indexes.is_array() || indexes.empty()) return {};
    std::set<std::size_t> result;
    for (const auto &entry : indexes) {
        if (!entry.is_number_integer()) return {};
        const auto id = entry.get<int>();
        if (id < 0 || static_cast<std::size_t>(id) >= count ||
            !result.insert(static_cast<std::size_t>(id)).second) return {};
    }
    if (!result.count(static_cast<std::size_t>(index))) return {};
    return result;
}

struct HeaderSet {
    bool is_public = false;
    std::set<fs::path> bases;
};

bool related_root(const fs::path &base, const fs::path &target_directory) {
    return within(base, target_directory) || within(target_directory, base);
}

std::optional<fs::path> member_base(const HeaderSet &set, const fs::path &file) {
    std::optional<fs::path> result;
    for (const auto &base : set.bases)
        if (within(base, file) && base != file) {
            if (result) return {};
            result = base;
        }
    return result;
}

bool direct_target_sources_site(const Json &target, const Json &site) {
    if (!site.is_number_unsigned() && !site.is_number_integer()) return false;
    const auto &trace = target.at("backtraceGraph");
    const auto &node = trace.at("nodes").at(site.get<std::size_t>());
    return node.contains("command") &&
        trace.at("commands").at(node.at("command").get<std::size_t>()) == "target_sources";
}

bool direct_target_sources(const Json &target, const Json &member, std::size_t memberships = 1) {
    if (!direct_target_sources_site(target, member.at("backtrace"))) return false;
    if (memberships == 1) return true;
    const auto &sites = member.at("backtraces");
    if (!sites.is_array() || sites.size() < memberships) return false;
    std::set<std::size_t> proven;
    for (const auto &site : sites) {
        if (!direct_target_sources_site(target, site)) return false;
        proven.insert(site.get<std::size_t>());
    }
    return proven.size() >= memberships && proven.count(member.at("backtrace").get<std::size_t>());
}

// CMake's singular index reports the latest set. For the narrowly supported
// overlap, every membership must refer to the exact same base directory,
// with one PUBLIC set and other PRIVATE sets. No generated PRIVATE overlap.
std::optional<std::size_t> public_member(const std::set<std::size_t> &indexes,
    const std::vector<HeaderSet> &sets, const fs::path &file, const fs::path &build_root) {
    std::optional<std::size_t> result;
    std::optional<fs::path> common;
    for (const auto index : indexes) {
        const auto base = member_base(sets[index], file);
        if (!base || (common && *common != *base)) return {};
        common = base;
        if (sets[index].is_public) {
            if (result) return {};
            result = index;
        } else if (within(build_root, *base)) return {};
    }
    return result;
}

std::string folded_name(const fs::path &path) {
    auto name = path.generic_string();
    std::transform(name.begin(), name.end(), name.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return name;
}
} // namespace

std::optional<InstalledHeaderPlan> infer_public_header_fileset(
    const Json &target, const fs::path &root, const fs::path &build_root) {
    try {
        if (target.value("type", "") != "STATIC_LIBRARY" || target.value("imported", false)) return {};
        for (const auto *key : {"link", "archive", "dependencies", "orderDependencies", "compileDependencies",
                               "interfaceCompileDependencies", "fileDependencies", "objectDependencies"})
            if (populated(target, key)) return {};
        // Native literal math/dl links remain the normal converter's concern.
        for (const auto *key : {"linkLibraries", "interfaceLinkLibraries"})
            for (const auto &link : target.value(key, Json::array()))
                if (link.contains("id") || link.contains("targetId") || !link.contains("backtrace") ||
                    (link.value("fragment", "") != "m" && link.value("fragment", "") != "-lm" &&
                     link.value("fragment", "") != "dl" && link.value("fragment", "") != "-ldl")) return {};

        const auto &groups = target.at("compileGroups");
        if (groups.size() != 1) return {};
        const auto language = groups.at(0).value("language", "");
        if (language != "C" && language != "CXX") return {};
        const auto &paths = target.at("paths");
        const auto target_source = existing_path(root / paths.at("source").get<std::string>());
        const auto target_build = existing_path(build_root / paths.at("build").get<std::string>());
        if (!target_source || !target_build || !within(root, *target_source) || !within(build_root, *target_build) ||
            within(build_root / "_deps", *target_build) ||
            target_source->lexically_relative(root) != target_build->lexically_relative(build_root)) return {};

        const auto &sets = target.at("fileSets");
        if (sets.empty()) return {};
        std::vector<HeaderSet> header_sets;
        std::set<fs::path> public_bases, compile_bases, build_bases, source_bases;
        std::set<std::string> set_names;
        for (const auto &set : sets) {
            const auto visibility = set.value("visibility", "");
            if (set.value("type", "") != "HEADERS" ||
                (visibility != "PUBLIC" && visibility != "PRIVATE") ||
                set.value("name", "").empty() || !set_names.insert(set.at("name").get<std::string>()).second)
                return {};
            HeaderSet header_set{visibility == "PUBLIC", {}};
            for (const auto &dir : set.at("baseDirectories")) {
                const auto base = existing_path(root / dir.get<std::string>());
                if (!base || !fs::is_directory(*base)) return {};
                if (within(build_root, *base)) {
                    if (!header_set.is_public || !related_root(*base, *target_build)) return {};
                    build_bases.insert(*base);
                } else if (within(root, *base)) {
                    if (!related_root(*base, *target_source)) return {};
                    source_bases.insert(*base);
                } else return {};
                for (const auto &other : header_set.bases)
                    if (related_root(*base, other)) return {};
                header_set.bases.insert(*base);
                compile_bases.insert(*base);
                if (header_set.is_public) public_bases.insert(*base);
            }
            if (header_set.bases.empty()) return {};
            header_sets.push_back(std::move(header_set));
        }
        if (public_bases.empty() || std::none_of(public_bases.begin(), public_bases.end(),
            [&](const fs::path &base) { return source_bases.count(base) != 0; })) return {};
        for (const auto &base : build_bases) {
            // The same relative directory is mirrored into the staged
            // source tree. A pre-existing include directory must itself be a
            // declared source base, not a new implicit search directory.
            const auto mirror = (root / base.lexically_relative(build_root)).lexically_normal();
            const auto canonical = fs::weakly_canonical(mirror);
            if (!within(root, canonical) || (exists_any(mirror) &&
                (!existing_path(mirror) || !fs::is_directory(mirror) || !public_bases.count(canonical)))) return {};
            for (const auto &other : build_bases)
                if (base != other && related_root(base, other)) return {};
        }
        const auto exact_includes = [&](const Json &includes, const std::set<fs::path> &expected) {
            std::set<fs::path> found;
            for (const auto &include : includes) {
                if (include.value("isSystem", false) || include.contains("languages") ||
                    include.contains("fromDependency")) return false;
                const auto path = existing_path(include.at("path").get<std::string>());
                if (!path || !expected.count(*path) || !found.insert(*path).second) return false;
            }
            return found == expected;
        };
        if (!exact_includes(target.at("interfaceIncludes"), public_bases) ||
            !exact_includes(groups.at(0).at("includes"), compile_bases)) return {};

        InstalledHeaderPlan plan;
        std::map<fs::path, std::set<std::size_t>> selected;
        std::set<std::size_t> public_members, private_members;
        std::set<fs::path> generated_bases, member_bases;
        std::set<std::string> exported_names;
        std::map<std::string, fs::path> exported_components;
        // When the last declared membership is PRIVATE, CMake 4.5 can omit
        // a shared header from interfaceSources even though sources contains
        // its complete PUBLIC and PRIVATE membership and install exports it.
        // Use that exact source evidence only for a proven overlap.
        auto members = target.value("interfaceSources", Json::array());
        if (!members.is_array()) return {};
        std::set<fs::path> interface_files;
        for (const auto &member : members) {
            const auto file = existing_path(root / member.at("path").get<std::string>());
            if (!file || !interface_files.insert(*file).second) return {};
        }
        for (const auto &member : target.at("sources")) {
            if (!member.contains("fileSetIndex") && !member.contains("fileSetIndexes")) continue;
            const auto indexes = member_sets(member, header_sets.size());
            if (!indexes) return {};
            if (indexes->size() == 1) continue;
            const auto file = existing_path(root / member.at("path").get<std::string>());
            if (!file || member.contains("compileGroupIndex") ||
                !direct_target_sources(target, member, indexes->size())) return {};
            const auto index = public_member(*indexes, header_sets, *file, build_root);
            if (!index || !within(*target_source, *file)) return {};
            if (!interface_files.count(*file)) {
                // A missing interface entry is only explained by the last
                // membership being private, not by inconsistent PUBLIC data.
                const auto latest = member.at("fileSetIndex").get<std::size_t>();
                if (header_sets[latest].is_public) return {};
                members.push_back(member);
                interface_files.insert(*file);
            }
        }
        for (const auto &member : members) {
            const auto indexes = member_sets(member, header_sets.size());
            const auto file = existing_path(root / member.at("path").get<std::string>());
            if (!indexes || !file || member.contains("compileGroupIndex") ||
                !selected.emplace(*file, *indexes).second || !fs::is_regular_file(*file) ||
                (language == "C" ? file->extension() != ".h" : !header_extension(*file))) return {};
            const auto index = public_member(*indexes, header_sets, *file, build_root);
            if (!index) return {};
            const auto base = member_base(header_sets[*index], *file);
            if (!base) return {};
            const bool generated = build_bases.count(*base) != 0;
            if (generated ? !within(*target_build, *file) : !within(*target_source, *file)) return {};
            const auto relative = file->lexically_relative(generated ? build_root : root);
            const auto name = file->lexically_relative(*base);
            public_members.insert(*index);
            member_bases.insert(*base);
            if (!portable_relative(relative) || !portable_relative(name) ||
                !exported_names.insert(folded_name(name)).second) return {};
            fs::path prefix;
            for (const auto &component : name) {
                prefix /= component;
                const auto [prior, inserted] = exported_components.emplace(folded_name(prefix), prefix);
                if (!inserted && prior->second != prefix) return {};
            }
            if (generated) {
                const auto mirror = root / relative;
                if (exists_any(mirror) || mirror != fs::weakly_canonical(mirror)) return {};
                plan.generated.push_back(relative.generic_string());
                generated_bases.insert(*base);
            }
            plan.exported.push_back(relative.generic_string() + "=" + name.generic_string());
        }
        if (selected.empty() || generated_bases != build_bases || member_bases != public_bases) return {};
        for (const auto &build_base : build_bases) {
            // The mirrored build include root must not hide other headers or
            // include fragments that would disappear from the source build.
            for (const auto &item : fs::recursive_directory_iterator(build_base)) {
                const auto path = item.path();
                const auto extension = path.extension();
                if (header_extension(path) || extension == ".inc" || extension == ".inl" ||
                    extension == ".ipp" || extension == ".tcc") {
                    if (!selected.count(path) || !fs::is_regular_file(item.symlink_status())) return {};
                } else if (fs::is_symlink(item.symlink_status()) && fs::is_directory(path)) return {};
            }
        }

        std::set<fs::path> listed, confirmed;
        bool compiled = false;
        for (const auto &member : target.at("sources")) {
            const auto file = existing_path(root / member.at("path").get<std::string>());
            if (!file || !listed.insert(*file).second || !fs::is_regular_file(*file)) return {};
            if (const auto found = selected.find(*file); found != selected.end()) {
                const auto indexes = member_sets(member, header_sets.size());
                if (member.contains("compileGroupIndex") || !indexes || *indexes != found->second ||
                    !direct_target_sources(target, member, indexes->size())) return {};
                for (const auto index : *indexes)
                    if (!header_sets[index].is_public) private_members.insert(index);
                confirmed.insert(*file);
                continue;
            }
            if (!within(*target_source, *file) || member.value("isGenerated", false)) return {};
            if (member.contains("fileSetIndex") || member.contains("fileSetIndexes")) {
                const auto indexes = member_sets(member, header_sets.size());
                if (!indexes || indexes->size() != 1) return {};
                const auto index = *indexes->begin();
                if (header_sets[index].is_public || member.contains("compileGroupIndex") ||
                    !member_base(header_sets[index], *file) || !direct_target_sources(target, member) ||
                    (language == "C" ? file->extension() != ".h" : !header_extension(*file))) return {};
                private_members.insert(index);
                continue;
            }
            if (member.contains("compileGroupIndex")) {
                const auto ext = file->extension();
                if (member.at("compileGroupIndex") != 0 ||
                    (language == "C" ? ext != ".c" : ext != ".cpp" && ext != ".cc" && ext != ".cxx")) return {};
                compiled = true;
            } else if (!header_extension(*file)) return {};
        }
        if (!compiled || confirmed.size() != selected.size()) return {};
        for (std::size_t index = 0; index < header_sets.size(); ++index)
            if (header_sets[index].is_public ? !public_members.count(index) : !private_members.count(index)) return {};
        std::sort(plan.generated.begin(), plan.generated.end());
        std::sort(plan.exported.begin(), plan.exported.end());
        return plan;
    } catch (const std::exception &) {
        return {};
    }
}

bool private_fileset_overlaps_public_root(const Json &target, const fs::path &cmake_root,
                                          const fs::path &public_root) {
    if (public_root.empty()) return false;
    try {
        const auto sets = target.value("fileSets", Json::array());
        if (!sets.is_array()) return true;
        const bool declares_public = std::any_of(sets.begin(), sets.end(), [](const auto &set) {
            return set.value("type", "") == "HEADERS" && set.value("visibility", "") == "PUBLIC";
        });
        if (!declares_public) return false;
        for (const auto &set : sets) {
            if (set.value("type", "") != "HEADERS" || set.value("visibility", "") != "PRIVATE") continue;
            for (const auto &base : set.at("baseDirectories")) {
                const auto path = fs::weakly_canonical(cmake_root / base.get<std::string>());
                if (related_root(path, public_root)) return true;
            }
        }
        return false;
    } catch (const std::exception &) {
        return true;
    }
}

} // namespace cmake2spm
