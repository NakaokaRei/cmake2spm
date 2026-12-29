#include "header_utility.hpp"
#include "files.hpp"
#include "target_selection.hpp"

#include <functional>
#include <map>
#include <regex>

namespace cmake2spm {
namespace {
using FileTypes = std::map<fs::path, fs::file_type>;

FileTypes ordinary_tree(const fs::path &root) {
    if (root != fs::canonical(root) || !fs::is_directory(root))
        fail("Header utility requires a canonical ordinary tree.");
    FileTypes result;
    for (const auto &entry : fs::recursive_directory_iterator(root)) {
        const auto path = entry.path();
        const auto type = entry.symlink_status().type();
        if (type != fs::file_type::regular && type != fs::file_type::directory)
            fail("Header utility tree contains a symlink or special file: " + path.lexically_relative(root).generic_string());
        result.emplace(path.lexically_relative(root), type);
    }
    return result;
}

// Preserve a byte-for-byte independent copy, including the full set of paths.
// The utility may produce files in its build directory, not change the source
// package or regenerate the CMake evidence on which conversion relies.
void verify_unchanged(const fs::path &actual, const fs::path &saved) {
    const auto first = ordinary_tree(actual);
    if (first != ordinary_tree(saved)) fail("Header utility changed source files or CMake File API metadata.");
    for (const auto &[file, type] : first)
        if ((type == fs::file_type::regular && !archives_match(actual / file, saved / file)) ||
            fs::status(actual / file).permissions() != fs::status(saved / file).permissions())
            fail("Header utility changed source files or CMake File API metadata: " + file.generic_string());
}

bool explicit_order_dependency(const Json &target, const Json &edge) {
    if (!edge.contains("backtrace")) return false;
    const auto &graph = target.at("backtraceGraph");
    const auto &node = graph.at("nodes").at(edge.at("backtrace").get<std::size_t>());
    return node.contains("command") && graph.at("commands").at(node.at("command").get<std::size_t>()) == "add_dependencies";
}
} // namespace

MaterializedHeaderUtilities materialize_header_utilities(const Options &options,
    const fs::path &root, const fs::path &cmake_root, const fs::path &build_root) {
    MaterializedHeaderUtilities result;
    if (options.build_headers.empty() && options.build_header_utilities.empty()) return result;
    const bool infer = !options.build_header_utilities.empty();
    if (infer && !options.build_headers.empty()) fail("Cannot mix explicit and inferred header utility outputs.");
    const auto reply = build_root / ".cmake/api/v1/reply";
    std::string generator;
    const auto configuration = read_configuration(reply, options.configuration, &generator, "--build-header");
    if (generator != "Ninja" && generator != "Unix Makefiles")
        fail("--build-header requires a single-configuration Ninja or Unix Makefiles build.");
    const auto selection = select_targets(options, configuration, reply, cmake_root, build_root);
    result.owner = selection.selected_id;
    const auto read = [&](const std::string &id) {
        const auto entry = selection.entries.find(id);
        if (entry == selection.entries.end()) fail("Header utility graph contains an unowned CMake target: " + id);
        return read_reply(reply_file(reply, entry->second));
    };
    const auto owner = read(result.owner);
    if (owner.at("type") != "STATIC_LIBRARY") fail("--build-header requires an ordinary static source library.");
    std::map<std::string, std::set<fs::path>> requested;
    std::set<fs::path> unique_outputs, inferred_inputs, required_rules;
    const auto add_output = [&](const fs::path &path) {
        if (path.empty() || path.has_root_path() || path != path.lexically_normal() || *path.begin() == ".." ||
            !header_extension(path) || path.generic_string().find('=') != std::string::npos ||
            !unique_outputs.insert(path).second ||
            exists_any(root / path) || exists_any(build_root / path) ||
            root / path != fs::weakly_canonical(root / path) || build_root / path != fs::weakly_canonical(build_root / path))
            fail("--build-header requires a unique, not-yet-generated canonical build header: " + path.generic_string());
        return build_root / path;
    };
    for (const auto &spec : options.build_headers) {
        const auto equals = spec.find('=');
        const auto name = spec.substr(0, equals);
        if (equals == std::string::npos || !std::regex_match(name, std::regex("[A-Za-z0-9_][A-Za-z0-9_.+-]*")))
            fail("Expected --build-header UTILITY=BUILD_HEADER.");
        requested[name].insert(add_output(spec.substr(equals + 1)));
    }
    if (infer) {
        for (const auto &name : options.build_header_utilities)
            if (!std::regex_match(name, std::regex("[A-Za-z0-9_][A-Za-z0-9_.+-]*")) ||
                !requested.emplace(name, std::set<fs::path>{}).second)
                fail("Expected a unique --build-header-utility name: " + name);
        for (const auto &source : owner.at("sources")) {
            const auto raw = cmake_root / source.at("path").get<std::string>();
            const auto path = fs::weakly_canonical(raw);
            if (!source.value("isGenerated", false) && !within(build_root, path)) continue;
            if (raw != path || !within(build_root, path) || source.contains("compileGroupIndex"))
                fail("Header utility inference requires only ordinary generated headers in the build directory: " + path.string());
            if (source.value("isGenerated", false) && path.extension() == ".rule") {
                required_rules.insert(path);
                continue;
            }
            inferred_inputs.insert(add_output(path.lexically_relative(build_root)));
        }
        if (inferred_inputs.empty()) fail("No evaluated build-generated header inputs for --build-header-utility.");
    }
    std::set<std::string> active, closure;
    std::set<fs::path> closure_rules;
    std::function<void(const std::string &)> visit = [&](const std::string &id) {
        if (active.count(id)) fail("Cycle in header utility graph: " + id);
        if (closure.count(id)) return;
        const auto node = read(id);
        if (node.at("type") != "UTILITY" || populated(node, "linkLibraries") ||
            populated(node, "interfaceLinkLibraries") || populated(node, "compileGroups") ||
            populated(node, "compileDependencies") || populated(node, "interfaceCompileDependencies") ||
            populated(node, "artifacts") || populated(node, "objectDependencies") || populated(node, "fileDependencies"))
            fail("Header utility graph may contain only project-owned non-compiling utility targets: " + id);
        const auto source_dir = fs::weakly_canonical(cmake_root / node.at("paths").at("source").get<std::string>());
        const auto build_dir = fs::weakly_canonical(build_root / node.at("paths").at("build").get<std::string>());
        if (!within(root, source_dir) || !within(build_root, build_dir))
            fail("Header utility must be owned by the local source project: " + id);
        active.insert(id);
        std::set<std::string> order;
        for (const auto &edge : node.value("orderDependencies", Json::array())) {
            const auto child = edge.at("id").get<std::string>();
            order.insert(child);
            visit(child);
        }
        for (const auto &edge : node.value("dependencies", Json::array()))
            if (!order.count(edge.at("id").get<std::string>()))
                fail("Header utility has a dependency not proven to be order-only: " + id);
        for (const auto &source : node.value("sources", Json::array())) {
            const auto raw = cmake_root / source.at("path").get<std::string>();
            const auto path = fs::weakly_canonical(raw);
            if (source.contains("compileGroupIndex")) fail("Header utility must not compile a source file.");
            if (source.value("isGenerated", false) && raw == path && path.extension() == ".rule" && within(build_root, path))
                closure_rules.insert(path);
        }
        active.erase(id);
        closure.insert(id);
    };
    std::set<fs::path> assigned_inputs;
    for (auto &[name, outputs] : requested) {
        std::string id;
        for (const auto &edge : owner.value("orderDependencies", Json::array())) {
            const auto candidate = edge.at("id").get<std::string>();
            if (read(candidate).at("name") != name || !explicit_order_dependency(owner, edge)) continue;
            if (!id.empty()) fail("Ambiguous directly linked header utility: " + name);
            id = candidate;
        }
        if (id.empty()) fail("--build-header utility must be a direct add_dependencies target: " + name);
        closure.clear();
        closure_rules.clear();
        visit(id);
        if (infer) {
            for (const auto &input : inferred_inputs) {
                if (!closure_rules.count(fs::path(input.string() + ".rule"))) continue;
                if (!assigned_inputs.insert(input).second)
                    fail("Ambiguous header utility ownership for: " + input.lexically_relative(build_root).generic_string());
                outputs.insert(input);
                const auto relative = input.lexically_relative(build_root).generic_string();
                result.inferred_headers.push_back(relative);
                result.inferred_prebuilt.push_back(name + "=" + relative);
            }
            if (outputs.empty()) fail("No evaluated generated header for utility: " + name);
        }
        for (const auto &output : outputs)
            if (!closure_rules.count(fs::path(output.string() + ".rule")))
                fail("Header utility has no evaluated generated rule for: " + output.lexically_relative(build_root).generic_string());
        result.ids.insert(closure.begin(), closure.end());
        result.rules.insert(closure_rules.begin(), closure_rules.end());
    }
    if (infer) {
        if (assigned_inputs != inferred_inputs)
            fail("An evaluated generated header has no selected utility rule.");
        for (const auto &rule : required_rules)
            if (!result.rules.count(rule)) fail("An evaluated generated rule has no selected utility owner.");
    }
    for (const auto &edge : owner.value("orderDependencies", Json::array()))
        if (!result.ids.count(edge.at("id").get<std::string>()))
            fail("Unsupported additional order dependency before header generation: " + edge.at("id").get<std::string>());
    const TempDirectory snapshot;
    const auto saved = fs::canonical(snapshot.path);
    (void)ordinary_tree(root);
    (void)ordinary_tree(reply);
    fs::copy(root, saved / "source", fs::copy_options::recursive);
    fs::copy(reply, saved / "reply", fs::copy_options::recursive);
    for (const auto &[name, outputs] : requested)
        build_cmake_utility(build_root, name, configuration.at("name").get<std::string>(), options.print_manifest);
    verify_unchanged(root, saved / "source");
    verify_unchanged(reply, saved / "reply");
    for (const auto &[name, outputs] : requested)
        for (const auto &output : outputs)
            if (output != fs::weakly_canonical(output) || !fs::is_regular_file(output))
                fail("Header utility did not produce the requested ordinary header: " + output.lexically_relative(build_root).generic_string());
    return result;
}

} // namespace cmake2spm
