#include "fetch_resolution.hpp"
#include "files.hpp"
#include "target_selection.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>

#include <regex>
#include <string_view>

namespace cmake2spm {
namespace {
using Targets = std::map<std::string, Json>;

Targets read_targets(const Json &configuration, const fs::path &reply) {
    Targets result;
    std::set<std::string> names;
    for (const auto &entry : configuration.at("targets")) {
        const auto id = entry.at("id").get<std::string>();
        auto target = read_reply(reply_file(reply, entry));
        if (target.at("id") != id || target.at("name") != entry.at("name") ||
            !names.insert(target.at("name").get<std::string>()).second ||
            !result.emplace(id, std::move(target)).second)
            fail("Ambiguous CMake target identity in FetchContent resolution.");
    }
    return result;
}

std::set<std::string> target_ids(const Targets &targets, const std::set<std::string> &names) {
    if (names.empty()) fail("No project-owned products selected for FetchContent resolution.");
    std::set<std::string> ids;
    for (const auto &[id, target] : targets)
        if (names.count(target.at("name").get<std::string>())) ids.insert(id);
    if (ids.size() != names.size()) fail("Unknown selected CMake target in FetchContent resolution.");
    return ids;
}

fs::path canonical_directory(const fs::path &path) {
    auto normalized = path.lexically_normal();
    if (normalized.filename().empty() && normalized.has_relative_path()) normalized = normalized.parent_path();
    if (normalized != fs::canonical(normalized) ||
        fs::symlink_status(normalized).type() != fs::file_type::directory)
        fail("Noncanonical source or build root in FetchContent resolution.");
    return normalized;
}

void require_static_source(const Json &target) {
    if (target.at("type") != "STATIC_LIBRARY" || target.value("imported", false))
        fail("FetchContent automatic resolution requires static source libraries.");
    for (const auto *field : {"objectDependencies", "orderDependencies", "fileSets"})
        if (populated(target, field))
            fail("Unsupported generated or order-dependent input in FetchContent resolution.");
    for (const auto &source : target.at("sources"))
        if (source.value("isGenerated", false))
            fail("Generated input is not covered by automatic FetchContent resolution.");
}

// The production converter still validates link provenance and usage
// requirements. This traversal only identifies the narrow comparable graph.
std::set<std::string> reachable_targets(const Targets &targets, const std::set<std::string> &roots) {
    auto pending = roots;
    std::set<std::string> visited;
    while (!pending.empty()) {
        const auto id = *pending.begin();
        pending.erase(pending.begin());
        if (!visited.insert(id).second) continue;
        const auto found = targets.find(id);
        if (found == targets.end())
            fail("Unsupported imported or abstract target in automatic FetchContent resolution.");
        const auto &target = found->second;
        require_static_source(target);
        for (const auto *field : {"dependencies", "compileDependencies",
                                 "interfaceCompileDependencies", "linkLibraries", "interfaceLinkLibraries"}) {
            for (const auto &edge : target.value(field, Json::array())) {
                if (edge.contains("id") && !edge.contains("fragment")) {
                    pending.insert(edge.at("id").get<std::string>());
                    continue;
                }
                const bool link = std::string_view(field) == "linkLibraries" ||
                                  std::string_view(field) == "interfaceLinkLibraries";
                const auto fragment = edge.value("fragment", "");
                if (!link || edge.contains("id") || (fragment != "m" && fragment != "-lm"))
                    fail("Unsupported link fragment in automatic FetchContent resolution.");
            }
        }
    }
    return visited;
}

class Normalizer {
public:
    explicit Normalizer(const FetchResolution &input)
        : resolution(input), targets(read_targets(input.configuration, input.reply)),
          roots(target_ids(targets, input.products)), reachable(reachable_targets(targets, roots)) {}

    Json graph() const {
        Json result = Json::object();
        for (const auto &id : reachable) {
            const auto &target = targets.at(id);
            validate_inputs(target);
            const auto &backtraces = target.at("backtraceGraph");
            auto node = normalize(target, backtraces, resolution.source);
            // CMake's dependencies field describes the build graph (including
            // transitive dependencies), not link or header lookup order. Its
            // array order can vary with the evaluated opaque target IDs.
            // Compare the normalized entries, preserving every ID/backtrace
            // and duplicate. Never reorder compile/include/link arrays.
            if (node.contains("dependencies"))
                std::sort(node["dependencies"].begin(), node["dependencies"].end());
            result[target.at("name").get<std::string>()] = std::move(node);
        }
        return result;
    }

    Json path(const fs::path &path, const fs::path &base) const {
        const auto absolute = (base / path).lexically_normal();
        for (const auto &[name, root] : resolution.fetched)
            if (within(root, absolute))
                return Json::array({"fetched", name, absolute.lexically_relative(root).generic_string()});
        if (within(resolution.source, absolute))
            return Json::array({"source", absolute.lexically_relative(resolution.source).generic_string()});
        if (within(resolution.build, absolute))
            return Json::array({"build", absolute.lexically_relative(resolution.build).generic_string()});
        fail("Unproven path outside configured roots in FetchContent resolution.");
    }

private:
    const FetchResolution &resolution;
    const Targets targets;
    const std::set<std::string> roots, reachable;

    void validate_inputs(const Json &target) const {
        const auto input_path = [&](const Json &entry, bool directory) {
            auto file = (resolution.source / entry.at("path").get<std::string>()).lexically_normal();
            if (file.filename().empty() && file.has_relative_path()) file = file.parent_path();
            const auto identity = path(file, resolution.source);
            const auto expected = directory ? fs::file_type::directory : fs::file_type::regular;
            if (identity[0] == "build" || file != fs::canonical(file) ||
                fs::symlink_status(file).type() != expected)
                fail("Generated or noncanonical input in automatic FetchContent resolution.");
        };
        for (const auto &entry : target.at("sources")) input_path(entry, false);
        for (const auto &group : target.value("compileGroups", Json::array()))
            for (const auto &entry : group.value("includes", Json::array())) input_path(entry, true);
        for (const auto &entry : target.value("interfaceIncludes", Json::array())) input_path(entry, true);
    }

    Json trace(const Json &graph, std::size_t number, std::set<std::size_t> &seen) const {
        if (!seen.insert(number).second) fail("Cyclic CMake backtrace in FetchContent resolution.");
        const auto &node = graph.at("nodes").at(number);
        Json result{{"file", path(graph.at("files").at(node.at("file").get<std::size_t>()).get<std::string>(),
                                  resolution.source)}};
        if (node.contains("line")) result["line"] = node.at("line");
        if (node.contains("command")) result["command"] =
            graph.at("commands").at(node.at("command").get<std::size_t>());
        if (node.contains("parent")) result["parent"] = trace(graph, node.at("parent").get<std::size_t>(), seen);
        return result;
    }

    Json normalize(const Json &value, const Json &graph, const fs::path &base) const {
        if (value.is_array()) {
            Json result = Json::array();
            for (const auto &entry : value) result.push_back(normalize(entry, graph, base));
            return result;
        }
        if (!value.is_object()) return value;
        Json result = Json::object();
        for (const auto &[key, field] : value.items()) {
            if (key == "backtraceGraph" || key == "install" || key == "sourceGroups" || key == "sourceGroupIndex")
                continue;
            if (key == "path") result[key] = path(field.get<std::string>(), base);
            else if (key == "backtrace") {
                std::set<std::size_t> seen;
                result[key] = trace(graph, field.get<std::size_t>(), seen);
            } else if (key == "backtraces") {
                result[key] = Json::array();
                for (const auto &index : field) {
                    std::set<std::size_t> seen;
                    result[key].push_back(trace(graph, index.get<std::size_t>(), seen));
                }
            } else if (key == "id") {
                const auto id = field.get<std::string>();
                if (!reachable.count(id))
                    fail("Unknown or non-reachable target identity in FetchContent resolution.");
                result[key] = targets.at(id).at("name");
            } else if (key == "paths") {
                if (field.size() != 2 || !field.contains("source") || !field.contains("build"))
                    fail("Unknown CMake target paths in FetchContent resolution.");
                result[key] = {{"source", path(field.at("source").get<std::string>(), resolution.source)},
                               {"build", path(field.at("build").get<std::string>(), resolution.build)}};
            } else if (key == "artifacts") result[key] = normalize(field, graph, resolution.build);
            else result[key] = normalize(field, graph, base);
        }
        return result;
    }
};

using Files = std::map<std::string, fs::path>;

Files source_files(const FetchResolution &resolution, const Normalizer &normalizer) {
    Files result;
    std::size_t entries = 0;
    const auto scan = [&](const fs::path &root, bool local, bool verified_git) {
        canonical_directory(root);
        for (auto entry = fs::recursive_directory_iterator(root);
             entry != fs::recursive_directory_iterator(); ++entry) {
            if (++entries > 100000) fail("Too many source files in automatic FetchContent resolution.");
            const auto file = entry->path();
            if (verified_git && file == root / ".git") {
                entry.disable_recursion_pending();
                continue;
            }
            bool nested = false;
            if (local)
                for (const auto &[name, fetched] : resolution.fetched)
                    if (file == fetched) nested = true;
            if (nested) {
                entry.disable_recursion_pending();
                continue;
            }
            const auto type = entry->symlink_status().type();
            if (type == fs::file_type::directory) continue;
            if (type != fs::file_type::regular || file != fs::canonical(file))
                fail("Noncanonical or non-regular source file in automatic FetchContent resolution.");
            const auto key = normalizer.path(file, root).dump();
            if (!result.emplace(key, file).second) fail("Ambiguous source path in FetchContent resolution.");
        }
    };
    scan(resolution.source, true, false);
    for (const auto &[name, root] : resolution.fetched)
        scan(root, false, resolution.git_pins.count(name) && root == resolution.build / "_deps" / (name + "-src"));
    return result;
}
std::map<std::string, std::string> native_toolchain_metadata(const fs::path &build) {
    std::map<std::string, std::string> result;
    std::ifstream cache(build / "CMakeCache.txt");
    if (!cache) fail("Missing CMake cache during automatic FetchContent discovery.");
    for (std::string line; std::getline(cache, line);) {
        const auto colon = line.find(':'), equals = line.find('=');
        if (colon >= equals || equals == std::string::npos) continue;
        const auto key = line.substr(0, colon), value = line.substr(equals + 1);
        if (value.empty()) continue;
        if (key == "CMAKE_TOOLCHAIN_FILE" || key == "CMAKE_C_COMPILER_TARGET" ||
            key == "CMAKE_CXX_COMPILER_TARGET" || key == "CMAKE_SYSROOT" ||
            key == "CMAKE_SYSROOT_COMPILE" || key == "CMAKE_SYSROOT_LINK" ||
            key == "CMAKE_C_COMPILER_LAUNCHER" || key == "CMAKE_CXX_COMPILER_LAUNCHER")
            fail("Automatic FetchContent discovery requires a native toolchain without overrides.");
        if (key == "CMAKE_BUILD_TYPE" || key == "CMAKE_OSX_SYSROOT" ||
            key == "CMAKE_OSX_DEPLOYMENT_TARGET" || key == "CMAKE_OSX_ARCHITECTURES")
            result.emplace(key, value);
    }
    unsigned systems = 0, compilers = 0;
    for (const auto &entry : fs::directory_iterator(build / "CMakeFiles")) {
        if (!fs::is_directory(entry.symlink_status())) continue;
        for (const auto *name : {"CMakeSystem.cmake", "CMakeCCompiler.cmake", "CMakeCXXCompiler.cmake"}) {
            const auto path = entry.path() / name;
            if (!exists_any(path)) continue;
            if (path != fs::canonical(path) || !fs::is_regular_file(fs::symlink_status(path)) ||
                fs::file_size(path) > 1024 * 1024)
                fail("Invalid evaluated CMake toolchain metadata.");
            std::ifstream input(path);
            std::string contents((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
            if (std::string_view(name) == "CMakeSystem.cmake") {
                ++systems;
                if (contents.find("set(CMAKE_CROSSCOMPILING \"FALSE\")") == std::string::npos)
                    fail("Automatic FetchContent discovery requires a native CMake destination.");
            } else ++compilers;
            if (!result.emplace(name, std::move(contents)).second)
                fail("Ambiguous evaluated CMake toolchain metadata.");
        }
    }
    if (systems != 1 || compilers == 0) fail("Missing evaluated CMake toolchain metadata.");
    return result;
}
} // namespace

FetchRoots discover_resolved_fetch_sources(const Json &configuration, const fs::path &reply,
                                           const fs::path &source, const fs::path &build,
                                           const std::set<std::string> &products, FetchSubdirs *subdirs) {
    canonical_directory(source);
    canonical_directory(build);
    const auto targets = read_targets(configuration, reply);
    const auto roots = target_ids(targets, products);
    const auto base = build / "_deps";
    FetchRoots result;
    for (const auto &id : reachable_targets(targets, roots)) {
        const auto &target = targets.at(id);
        const auto &paths = target.at("paths");
        const auto sp = canonical_directory(source / paths.at("source").get<std::string>());
        const auto bp = canonical_directory(build / paths.at("build").get<std::string>());
        if (within(base, sp) || within(base, bp)) {
            const auto relative = sp.lexically_relative(base);
            std::smatch match;
            const auto spelling = relative.empty() ? std::string{} : relative.begin()->string();
            if (roots.count(id) || !within(base,sp) || relative.empty() ||
                !std::regex_match(spelling, match, std::regex("([a-z][a-z0-9_]*)-src")))
                fail("Unsupported fetched target source or build location.");
            const auto name = match[1].str();
            const auto root = base / (name + "-src");
            const auto entry = resolved_fetch_cmake_source(root, base / (name + "-build"), sp, bp);
            if (!entry) fail("Unsupported fetched target source or build location.");
            const auto relative_subdir = *entry == root ? fs::path{} : entry->lexically_relative(root);
            if (!relative_subdir.empty() &&
                (!subdirs || !std::regex_match(relative_subdir.generic_string(),
                   std::regex("([A-Za-z0-9_][A-Za-z0-9_.-]*/)*[A-Za-z0-9_][A-Za-z0-9_.-]*"))))
                fail("Unsupported fetched target source subdirectory.");
            const auto [stored, added] = result.emplace(name, root);
            if (!added && stored->second != root)
                fail("Automatic FetchContent resolution found conflicting source roots.");
            if (subdirs) {
                const auto [entry, inserted] = subdirs->emplace(name, relative_subdir);
                if (!inserted && entry->second != relative_subdir)
                    fail("Automatic FetchContent targets disagree on the declared source subdirectory.");
            }
        } else if (!within(source, sp) || !within(build, bp)) {
            fail("Unowned CMake target in automatic FetchContent resolution.");
        }
    }
    return result;
}

void require_matching_fetch_resolutions(const FetchResolution &normal, const FetchResolution &other) {
    canonical_directory(normal.source);
    canonical_directory(other.source);
    canonical_directory(normal.build);
    canonical_directory(other.build);
    const auto overlap = [](const auto &a, const auto &b) { return within(a,b) || within(b,a); };
    const std::vector<fs::path> roots{normal.source, normal.build, other.source, other.build};
    for (std::size_t i = 0; i < roots.size(); ++i)
        for (std::size_t j = i + 1; j < roots.size(); ++j)
            if (overlap(roots[i], roots[j]))
                fail("FetchContent resolution requires independent configured source and build trees.");
    if (normal.products != other.products || normal.git_pins != other.git_pins || normal.fetched.empty() ||
        normal.fetched.size() != other.fetched.size())
        fail("FetchContent resolution requires independent configured source trees and matching products.");
    for (const auto &[name, root] : normal.fetched) {
        const auto found = other.fetched.find(name);
        if (found == other.fetched.end() ||
            !std::regex_match(name, std::regex("[a-z][a-z0-9_]*")) ||
            root != normal.build / "_deps" / (name + "-src") ||
            (found->second != other.build / "_deps" / (name + "-src") &&
             found->second != other.source / "SwiftPMFetchContent" / name) ||
            overlap(root, found->second))
            fail("FetchContent resolution requires independent, matching fetched sources.");
        canonical_directory(root);
        canonical_directory(found->second);
        const auto pin = normal.git_pins.find(name);
        if (pin != normal.git_pins.end()) {
            const auto &[commit, url] = pin->second;
            verify_git_snapshot(root, commit, url);
            if (found->second == other.build / "_deps" / (name + "-src"))
                verify_git_snapshot(found->second, commit, url);
            else if (exists_any(found->second / ".git"))
                fail("Staged FetchContent Git sources must not carry repository metadata.");
        }
    }
    for (const auto &[name, pin] : normal.git_pins)
        if (!normal.fetched.count(name)) fail("Git pin does not identify a reached FetchContent source.");
    const Normalizer a(normal), b(other);
    if (a.graph() != b.graph())
        fail("Normal CMake target graph differs from the FetchContent replay.");
    const auto left = source_files(normal, a), right = source_files(other, b);
    if (left.size() != right.size()) fail("Source files differ from the FetchContent replay.");
    for (const auto &[key, file] : left) {
        const auto found = right.find(key);
        if (found == right.end() || file == found->second || !archives_match(file, found->second))
            fail("Source files differ from the FetchContent replay.");
    }
}

bool can_infer_normal_fetchcontent(const Options &o, const fs::path &original_source) {
    if (original_source.empty() || !o.multiple_products || !o.auto_headers ||
        o.cmake_source != "." || !o.configuration.empty() ||
        o.auto_fetchcontent || !o.fetchcontent_sources.empty() || o.executable ||
        o.narrow_target_path || o.export_dependency_headers || o.auto_xcframework ||
        !o.artifact_triple.empty() || !o.package_map.empty() || !o.macos_minimum.empty() ||
        o.private_interfaces || o.public_interface_headers || o.forward_private_interfaces ||
        o.system_zlib || o.system_sqlite3 || !o.resources.empty() || !o.resource_dirs.empty() ||
        !o.configured_resources.empty() || !o.target_excludes.empty() ||
        !o.generated_headers.empty() || !o.generated_sources.empty() || !o.prebuilt_headers.empty() ||
        !o.fetch_generated_headers.empty() ||
        !o.compile_definition_edits.empty() || !o.extra_libraries.empty() || !o.headers.empty() ||
        !o.header.empty() || !o.exported_headers.empty())
        return false;
    const std::set<std::string> standard_settings{
        "CMAKE_BUILD_TYPE", "CMAKE_POLICY_VERSION_MINIMUM",
        "CMAKE_C_STANDARD", "CMAKE_C_STANDARD_REQUIRED", "CMAKE_C_EXTENSIONS",
        "CMAKE_CXX_STANDARD", "CMAKE_CXX_STANDARD_REQUIRED", "CMAKE_CXX_EXTENSIONS",
        "CMAKE_CXX_SCAN_FOR_MODULES"};
    std::set<std::string> defined;
    for (const auto &define : o.defines) {
        const auto separator = define.find_first_of(":=");
        const auto key = define.substr(0, separator);
        const auto equals = define.find('=');
        if (separator == std::string::npos || equals == std::string::npos ||
            !std::regex_match(key, std::regex("[A-Za-z_][A-Za-z0-9_]*")) ||
            !defined.insert(key).second) return false;
        auto upper = key;
        std::transform(upper.begin(), upper.end(), upper.begin(),
                       [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        // User project options are replayed verbatim, but CMake's own
        // acquisition, hook and destination controls cannot be inferred.
        if (upper.rfind("FETCHCONTENT_",0) == 0 || upper.rfind("_CMAKE2SPM_",0) == 0 ||
            (upper.rfind("CMAKE_",0) == 0 && !standard_settings.count(key)))
            return false;
    }
    for (const auto *name : {"CMAKE_TOOLCHAIN_FILE", "CMAKE_PROJECT_TOP_LEVEL_INCLUDES",
                            "CMAKE_TLS_VERIFY", "FETCHCONTENT_BASE_DIR",
                            "FETCHCONTENT_FULLY_DISCONNECTED", "FETCHCONTENT_UPDATES_DISCONNECTED",
                            "FETCHCONTENT_TRY_FIND_PACKAGE_MODE"})
        if (const auto *value = std::getenv(name); value && *value) return false;
    return true;
}

std::vector<FetchContentSource> infer_normal_fetchcontent(const Options &o,
    const fs::path &original_source, const fs::path &source,
    const fs::path &normal_build, const fs::path &replay_build) {
    if (!fs::is_directory(normal_build / "_deps") || exists_any(source / "SwiftPMFetchContent"))
        return {};
    FetchResolution normal;
    normal.source = source;
    normal.build = normal_build;
    normal.reply = normal_build / ".cmake/api/v1/reply";
    std::string generator;
    FetchSubdirs normal_subdirs;
    // An unsupported graph keeps the existing conversion path; do not use
    // a discovery failure to force acquisition or choose another dependency.
    try {
        normal.configuration = read_configuration(normal.reply, o.configuration, &generator,
                                                  "Automatic FetchContent discovery");
        const auto selection = select_targets(o, normal.configuration, normal.reply, source, normal_build);
        for (const auto &id : selection.selected_products)
            normal.products.insert(selection.entries.at(id).at("name").get<std::string>());
        normal.fetched = discover_resolved_fetch_sources(normal.configuration, normal.reply,
                                                         source, normal_build, normal.products, &normal_subdirs);
    } catch (const std::runtime_error &) {
        return {};
    }
    if (normal.fetched.empty()) return {};
    const auto toolchain = native_toolchain_metadata(normal_build);

    // Keep this unmodified project copy and its configure alive until the
    // replay is proven. The staged output is not published on any failure.
    const TempDirectory probe;
    const auto scratch = fs::canonical(probe.path);
    FetchResolution observed;
    observed.source = scratch / "source";
    observed.build = scratch / "build";
    fs::create_directory(observed.source);
    fs::create_directory(observed.build);
    copy_checkout(original_source, observed.source, o.stage_excludes);
    FetchSubdirs observed_subdirs;
    observed.fetched = observe_normal_fetchcontent(observed.source, observed.build, o.defines, observed_subdirs, observed.git_pins);
    normal.git_pins = observed.git_pins;
    if (normal_subdirs != observed_subdirs)
        fail("Observed FetchContent SOURCE_SUBDIR does not match the normal target source location.");
    observed.reply = observed.build / ".cmake/api/v1/reply";
    observed.products = normal.products;
    std::string observed_generator;
    observed.configuration = read_configuration(observed.reply, o.configuration, &observed_generator,
                                                "Automatic FetchContent discovery");
    if (generator != observed_generator || toolchain != native_toolchain_metadata(observed.build))
        fail("CMake toolchain differs during automatic FetchContent discovery.");
    require_matching_fetch_resolutions(normal, observed);

    const auto destination = source / "SwiftPMFetchContent";
    if (!fs::create_directory(destination)) fail("Cannot stage observed FetchContent sources.");
    Strings specs;
    FetchResolution replay;
    replay.source = source;
    replay.build = replay_build;
    replay.reply = replay_build / ".cmake/api/v1/reply";
    replay.products = normal.products;
    replay.git_pins = observed.git_pins;
    for (const auto &[name, root] : observed.fetched) {
        const auto staged = destination / name;
        if (!fs::create_directory(staged)) fail("Cannot stage observed FetchContent source.");
        copy_checkout(root, staged, {});
        specs.push_back(name + "=" + staged.lexically_relative(source).generic_string());
        replay.fetched.emplace(name, staged);
    }
    auto defines = o.defines;
    auto fetched = prepare_fetchcontent(specs, source, replay_build, defines, {}, observed_subdirs);
    configure(source, replay_build, defines, o.print_manifest);
    std::string replay_generator;
    replay.configuration = read_configuration(replay.reply, o.configuration, &replay_generator,
                                              "Automatic FetchContent discovery");
    if (generator != replay_generator || toolchain != native_toolchain_metadata(replay.build))
        fail("CMake toolchain differs during automatic FetchContent replay.");
    require_matching_fetch_resolutions(observed, replay);
    return fetched;
}

} // namespace cmake2spm
