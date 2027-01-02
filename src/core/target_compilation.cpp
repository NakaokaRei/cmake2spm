#include "compiler_metadata.hpp"
#include "target_compilation.hpp"
#include "compile_settings.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <iostream>
#include <regex>

namespace cmake2spm {

namespace {
std::set<fs::path> validate_public_interface_exports(const std::vector<Json> &nodes,
                                       const fs::path &root, const fs::path &build_root,
                                       const std::map<fs::path, fs::path> &exports, bool cxx) {
    const auto include_root = [&](const Json &node) {
        const auto includes = node.value("interfaceIncludes", Json::array());
        if (includes.size() != 1)
            fail("Public header-only interfaces require one public include root per target.");
        const auto &include = includes.front();
        const fs::path path = include.at("path").get<std::string>();
        if (!path.is_absolute() || path != fs::weakly_canonical(path) || path == root ||
            !within(root, path) || within(build_root, path) || !fs::is_directory(path) ||
            include.value("isSystem", false) || include.contains("languages"))
            fail("Public interface headers must come from ordinary include roots inside the staged project.");
        return path;
    };
    std::set<fs::path> roots;
    for (const auto &node : nodes) {
        const auto include = include_root(node);
        for (const auto &seen : roots)
            if (within(seen, include) || within(include, seen))
                fail("Public interface include roots must not overlap.");
        roots.insert(include);
    }
    const std::regex portable_path("[A-Za-z0-9_./+-]+");
    std::map<fs::path, fs::path> expected;
    std::map<std::string, fs::path> portable_names;
    for (const auto &include : roots) {
        bool saw_header = false;
        for (const auto &entry : fs::recursive_directory_iterator(include)) {
            const auto path = entry.path();
            const auto relative = path.lexically_relative(include);
            if (!std::regex_match(relative.generic_string(), portable_path) ||
                path != fs::weakly_canonical(path) || entry.is_symlink())
                fail("Unsupported path in public interface headers: " + relative.generic_string());
            auto folded = relative.generic_string();
            std::transform(folded.begin(), folded.end(), folded.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            const auto [prior, inserted] = portable_names.emplace(folded, relative);
            if (!inserted && prior->second != relative)
                fail("Case-insensitive public interface header collision: " + relative.generic_string());
            if (entry.is_directory()) continue;
            if (!entry.is_regular_file() || (path.extension() != ".h" && (!cxx || path.extension() != ".hpp")) ||
                !expected.emplace(relative, path).second)
                fail("Unsupported or conflicting public interface header: " + relative.generic_string());
            saw_header = true;
        }
        if (!saw_header) fail("Expected at least one supported header in each public include root.");
    }
    if (expected != exports)
        fail("--public-interface-headers requires every header in the public include roots to be explicitly exported at its original relative path.");
    return roots;
}

bool proven_fetched_system_include(const CompilationContext &context,
    const TargetCompilationInputs &inputs, const Json &include, const fs::path &path) {
    // System include semantics are different from SwiftPM headerSearchPath.
    // Only accept roots proven inside a staged fetched source and associated
    // with a direct link, never external or toolchain include directories.
    if (!context.options.multiple_products || !context.has_fetch ||
        inputs.type != "STATIC_LIBRARY" || !include.value("isSystem", false) ||
        !include.contains("backtrace") || include.contains("languages") ||
        fs::path(include.at("path").get<std::string>()) != path ||
        !within(context.root, path) || !fs::is_directory(path))
        return false;
    const auto published_count = [&](const Json &target) {
        const auto published = target.value("interfaceIncludes", Json::array());
        return std::count_if(published.begin(), published.end(), [&](const Json &entry) {
            return entry.value("isSystem", false) && !entry.contains("languages") &&
                fs::path(entry.at("path").get<std::string>()) == path;
        });
    };
    // Some fetched projects declare directories shared by two compiled
    // targets in the same source tree. A fetched consumer may name such a
    // header directory itself at an include_directories call in that
    // exact snapshot, provided it also exports the identical SYSTEM root
    // and a verified direct peer publishes the same root.
    const auto same_snapshot_include_site = [&](const FetchContentSource &source) {
        if (!inputs.is_fetched || !inputs.origin || inputs.origin->source != source.source ||
            published_count(inputs.target) != 1 || !inputs.target.contains("backtraceGraph")) return false;
        const auto &graph = inputs.target.at("backtraceGraph");
        const auto &node = graph.at("nodes").at(include.at("backtrace").get<std::size_t>());
        if (!node.contains("command") || !node.contains("file")) return false;
        const auto command = graph.at("commands").at(node.at("command").get<std::size_t>()).get<std::string>();
        if (command != "include_directories" && command != "target_include_directories") return false;
        const auto file = fs::weakly_canonical(context.cmake_root /
            graph.at("files").at(node.at("file").get<std::size_t>()).get<std::string>());
        return within(source.source, file) && fs::is_regular_file(file);
    };
    std::optional<fs::path> matching_source;
    for (const auto &source : context.fetched) {
        if (source.binary_only || !within(source.source,path)) continue;
        if (inputs.is_fetched && (!inputs.origin || inputs.origin->source != source.source)) continue;
        const auto owner = context.fetched_ids.find(source.source);
        if (owner == context.fetched_ids.end()) return false;
        for (const auto &id : owner->second) {
            if (id == inputs.id) continue;
            const auto site = inputs.fetch_direct_link_sites.find(id);
            if (site == inputs.fetch_direct_link_sites.end() ||
                (site->second != include.at("backtrace").get<std::size_t>() &&
                 !same_snapshot_include_site(source))) continue;
            const auto producer = read_reply(reply_file(context.reply, context.entries.at(id)));
            const auto count = published_count(producer);
            if (count > 1) return false;
            if (count == 1) {
                if (matching_source && *matching_source != source.source) return false;
                // Two directly linked compiled targets in the very same
                // snapshot can publish the identical canonical directory.
                // The header path and SYSTEM semantics are then identical;
                // the target ID is not an ambiguous source of bytes.
                matching_source = source.source;
            }
        }
    }
    return matching_source.has_value();
}
} // namespace

void validate_swiftpm_source_filename(const fs::path &path, bool executable,
                                      const std::string &target_name) {
    if (executable) return;
    auto stem = path.stem().string();
    std::transform(stem.begin(), stem.end(), stem.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    // SwiftPM infers executable targets from a compiled main file name,
    // even when that file does not contain an entry point.
    if (stem == "main")
        fail("SwiftPM treats " + path.generic_string() + " as an executable source in CMake library target " +
             target_name + ". Rename the compiled source in the CMake project; cmake2spm does not rewrite source names.");
}

void analyze_target_compilation(const CompilationContext &context, CompilationState &state,
                                const TargetCompilationInputs &inputs, Target &result) {
    const auto &o = context.options;
    const auto &root = context.root;
    const auto &cmake_root = context.cmake_root;
    const auto &build_root = context.build_root;
    const auto &reply = context.reply;
    const auto &selected_id = context.selected_id;
    const auto &ios = context.ios;
    const auto &toolchain = context.toolchain;
    const auto &fetched = context.fetched;
    const auto &entries = context.entries;
    const auto &binaries = context.binaries;
    const auto &staged_sources = context.staged_sources;
    const auto &exports = context.exports;
    const auto &approved_headers = context.approved_headers;
    const auto &public_interface_nodes = context.public_interface_nodes;
    const auto &fetched_ids = context.fetched_ids;
    const auto &fetch_generated_include = context.fetch_generated_include;
    const auto &executable_header_root = context.executable_header_root;
    const auto &executable_header_owner = context.executable_header_owner;
    const auto &executable_header_link_site = context.executable_header_link_site;
    const auto &inferred_archives = context.inferred_archives;
    const bool export_headers = context.export_headers;
    const bool has_fetch = context.has_fetch;
    const bool fetch_header_executable = context.fetch_header_executable;
    const bool reused_ios_bundle = context.reused_ios_bundle;
    const auto &reject_exclusion = context.reject_exclusion;
    auto &cxx_standard = state.cxx_standard;
    auto &c_dialects = state.c_dialects;
    auto &converted_sources = state.converted_sources;
    auto &edited_definitions = state.edited_definitions;
    auto &used_generated_sources = state.used_generated_sources;
    auto &fetch_generated_used_by_owner = state.fetch_generated_used_by_owner;
    auto &executable_header_used = state.executable_header_used;
    auto &public_binary_headers = state.public_binary_headers;
    auto &public_implicit_xcframework_headers = state.public_implicit_xcframework_headers;
    auto &verified_implicit_xcframework_headers = state.verified_implicit_xcframework_headers;
    const auto &target = inputs.target;
    const auto &id = inputs.id;
    const auto &type = inputs.type;
    const bool object_edge = inputs.object_edge;
    const bool is_fetched = inputs.is_fetched;
    const auto origin = inputs.origin;
    const auto &object_ids = inputs.object_ids;
    const auto &required_prebuilt_headers = inputs.required_prebuilt_headers;
    const auto &raw_bundle_headers = inputs.raw_bundle_headers;
    const auto &required_archive_headers = inputs.binary.required_archive_headers;
    const auto &binary_includes = inputs.binary.binary_includes;
    const auto &outward_binary_includes = inputs.binary.outward_binary_includes;
    const auto &implicit_xcframework_headers = inputs.binary.implicit_xcframework_headers;
    const auto &implicit_dynamic_framework = inputs.binary.implicit_dynamic_framework;
    const auto &inherited_binary_includes = inputs.inherited_binary_includes;
    const auto &inherited_implicit_xcframework_headers = inputs.inherited_implicit_xcframework_headers;
    const auto &forwarded_raw_headers = inputs.forwarded_raw_headers;
    const auto &system_sqlite_include = inputs.system_sqlite_include;
    const auto &mapped_includes = inputs.mapped_includes;
    const auto &mapped_link_sites = inputs.mapped_link_sites;
    const auto &fetch_link_sites = inputs.fetch_link_sites;
    const auto &fetch_direct_link_sites = inputs.fetch_direct_link_sites;
    std::set<fs::path> used_forwarded_raw_headers, public_header_roots;
    const auto groups = target.value("compileGroups", Json::array());
    if (!o.preserve_compiler_flags.empty() &&
        (type != "STATIC_LIBRARY" || id != selected_id || groups.size() != 1 ||
         object_edge || !object_ids.empty() || !result.dependencies.empty() || has_fetch ||
         !context.binaries.empty() || !o.package_map.empty() || o.narrow_target_path))
        fail("--preserve-compiler-flag requires a standalone homogeneous static source library.");
    const bool mixed = groups.size() == 2 &&
        ((groups.at(0).value("language", "") == "C" && groups.at(1).value("language", "") == "CXX") ||
         (groups.at(0).value("language", "") == "CXX" && groups.at(1).value("language", "") == "C"));
    if (groups.size() != 1 && !mixed)
        fail("Expected one C or C++ compile group, or one of each.");
    if (mixed &&
        (type != "STATIC_LIBRARY" || id != selected_id || object_edge || !object_ids.empty() ||
         !result.dependencies.empty() || !result.libraries.empty() ||
         populated(target, "compileDependencies") || populated(target, "interfaceCompileDependencies") ||
         populated(target, "orderDependencies") ||
         (o.headers.empty() && !export_headers) || o.private_interfaces || o.public_interface_headers ||
         o.system_zlib || !o.package_map.empty() || has_fetch ||
         !o.resources.empty() || !o.configured_resources.empty() ||
         !o.generated_headers.empty() || !o.generated_sources.empty() || !o.prebuilt_headers.empty()))
        fail("Mixed C/C++ currently requires a standalone static library with --headers or --export-header.");

    std::optional<Strings> first_group_settings;
    for (const auto &group : groups) {
        if (mixed) result.settings.clear();
        std::set<fs::path> used_archive_headers;
        for (const auto &file : required_prebuilt_headers) {
            const auto includes = group.value("includes", Json::array());
            const bool exposed = std::any_of(includes.begin(), includes.end(), [&](const Json &include) {
                const fs::path raw = include.at("path").get<std::string>();
                const auto dir = fs::weakly_canonical(raw);
                if (include.value("isSystem", false)) return false;
                if (within(root, dir) && within(dir, file)) return true;
                // An explicitly staged configure header is mirrored at its
                // build-relative path. Prove the original include reaches that
                // exact build input; a different staged alias is insufficient.
                const auto generated = build_root / file.lexically_relative(root);
                return raw == dir && within(build_root, dir) && within(dir, generated) &&
                       approved_headers.count(generated) != 0;
            });
            if (!exposed || file != fs::weakly_canonical(file) || !fs::is_regular_file(file))
                fail("Prebuilt header must remain in an evaluated include directory of its direct consumer.");
        }
        const auto language = group.at("language").get<std::string>();
        if (o.public_interface_headers)
            public_header_roots = validate_public_interface_exports(public_interface_nodes, root, build_root, exports,
                                                                     language == "CXX");
        if (language != "C" && language != "CXX") fail("Expected a C or C++ compile group.");
        if (result.executable && target.at("link").value("language", "") != language)
            fail("Executable CMake linker language must match its compile language.");
        const bool is_cxx = language == "CXX";
        result.cxx = result.cxx || is_cxx;
        for (const auto *key : {"precompileHeaders", "sysroot"})
            if (populated(group, key)) fail(std::string("Unsupported compiler setting: ") + key);
        const auto standard = group.value("languageStandard", Json::object()).value("standard", "");
        Strings flags;
        std::map<std::string, std::size_t> implicit_header_tokens;
        bool used_dynamic_search_path = false;
        for (const auto &fragment : group.value("compileCommandFragments", Json::array())) {
            auto tokens = split_flags(fragment.at("fragment").get<std::string>());
            if (!implicit_dynamic_framework.empty()) {
                for (std::size_t index = 0; index < tokens.size();) {
                    if (tokens[index] != "-iframework") {
                        ++index;
                        continue;
                    }
                    if (used_dynamic_search_path || fragment.contains("backtrace") ||
                        index + 1 == tokens.size() || tokens[index + 1] != implicit_dynamic_framework.string())
                        fail("Unexpected compiler framework path for the selected dynamic XCFramework.");
                    used_dynamic_search_path = true;
                    tokens.erase(tokens.begin() + index, tokens.begin() + index + 2);
                }
                for (const auto &token : tokens)
                    if (token.rfind("-F", 0) == 0 || token.rfind("-iframework", 0) == 0)
                        fail("Unexpected alternate compiler framework path next to the selected dynamic XCFramework.");
            }
            if (!fragment.contains("backtrace") && !inherited_implicit_xcframework_headers.empty()) {
                for (const auto &token : tokens)
                    if (token.rfind("-I/", 0) == 0) ++implicit_header_tokens[token];
            }
            flags.insert(flags.end(), tokens.begin(), tokens.end());
        }
        if (!implicit_dynamic_framework.empty() && !used_dynamic_search_path)
            fail("The selected dynamic XCFramework has no evaluated compiler framework search path.");
        if (ios) strip_verified_ios_flags(flags, ios->sdk_root, ios->minimum, ios->simulator);
        else if (!toolchain.sdk_root.empty())
            strip_verified_macos_toolchain_flags(flags, toolchain.sdk_root, toolchain.minimum);
        else strip_native_arch(flags);
        std::string dialect;
        const bool implicit_cxx = is_cxx &&
            std::none_of(flags.begin(), flags.end(), [](const auto &flag) { return flag.rfind("-std=", 0) == 0; });
        if (implicit_cxx) {
            if (!standard.empty()) validate_compile_standard(true, standard, result.name);
            const auto proven = read_implicit_cxx_dialect(build_root);
            if (!proven)
                fail("Cannot prove the default C++ standard and dialect from the configured CMake compiler: " + result.name);
            if (!standard.empty() && std::stoi(proven->substr(proven->size() - 2)) < std::stoi(standard))
                fail("Reported C++ standard requires a mode newer than the configured compiler default: " + result.name);
            dialect = *proven;
        } else {
            validate_compile_standard(is_cxx, standard, result.name);
            dialect = consume_compile_standard(flags, is_cxx, standard, result.name);
        }
        if (is_cxx) {
            if (o.public_interface_headers && dialect != "cxx17")
                fail("--public-interface-headers currently requires ISO C++17 for C++ sources.");
            if (!cxx_standard.empty() && cxx_standard != dialect)
                fail("SwiftPM requires a single C++ standard and dialect across this package.");
            cxx_standard = dialect;
        } else {
            c_dialects.insert(dialect);
        }
        Strings definitions;
        for (const auto &entry : group.value("defines", Json::array()))
            definitions.push_back(entry.at("define").get<std::string>());
        consume_definition_flags(flags, definitions);
        if (o.public_interface_headers && !definitions.empty())
            fail("--public-interface-headers cannot translate compile definitions.");
        if (!implicit_xcframework_headers.empty()) {
            std::set<fs::path> used_headers;
            flags.erase(std::remove_if(flags.begin(), flags.end(), [&](const std::string &flag) {
                if (flag.rfind("-I/", 0) != 0) return false;
                const fs::path headers = flag.substr(2);
                const auto proven = implicit_xcframework_headers.find(headers);
                if (proven == implicit_xcframework_headers.end() || flag != "-I" + proven->first.string())
                    return false;
                reject_exclusion(headers, "XCFramework header search directory");
                if (!used_headers.insert(headers).second || binary_includes.count(headers) ||
                    inherited_binary_includes.count(headers))
                    fail("Ambiguous implicit XCFramework headers: " + headers.string());
                if (inherited_implicit_xcframework_headers.count(headers) &&
                    implicit_header_tokens[flag] != 1)
                    fail("Cannot prove inherited XCFramework compiler flag for " + result.name + ": " + flag);
                if (reused_ios_bundle) verified_implicit_xcframework_headers[id].insert(headers);
                if (proven->second) public_implicit_xcframework_headers[id].insert(headers);
                // SwiftPM supplies these same headers through the verified binaryTarget.
                return true;
            }), flags.end());
        }
        const auto preserved_flags = consume_preserved_compiler_flags(flags, o.preserve_compiler_flags, o.omit);
        const auto unsupported = unmapped_compile_flags(flags, o.omit, o.omit_standard_flags);
        if (!unsupported.empty())
            fail("Unmapped compiler flags: " + join(unsupported) + " (target " + result.name + ")");
        if (!flags.empty()) std::cerr << "Explicitly omitted compiler flags: " << join(flags) << '\n';

        auto &sources = result.sources;
        auto &settings = result.settings;
        for (const auto &position : group.at("sourceIndexes")) {
            const auto &entry = target.at("sources").at(position.get<std::size_t>());
            auto path = fs::weakly_canonical(cmake_root / entry.at("path").get<std::string>());
            if (const auto staged = staged_sources.find(path); staged != staged_sources.end()) {
                if (entry.value("isGenerated", false))
                    fail("A generated source must already exist after CMake configure, not be a build-rule output.");
                used_generated_sources.insert(path);
                path = staged->second;
            }
            const auto extension = path.extension();
            const bool valid_extension = is_cxx ?
                (extension == ".cc" || extension == ".cpp" || extension == ".cxx") : extension == ".c";
            if (!within(root, path) || !valid_extension || !fs::is_regular_file(path))
                fail("Expected a supported source file inside the project: " + path.string());
            for (const auto &snapshot : fetched) {
                if ((origin == &snapshot) != within(snapshot.source, path))
                    fail("Parent and FetchContent libraries must compile only their own source files: " + path.string());
            }
            reject_exclusion(path, "compiled source");
            const auto source = path.lexically_relative(root).generic_string();
            validate_swiftpm_source_filename(source, result.executable, result.name);
            if (!converted_sources.insert(source).second)
                fail("Overlapping source files across linked targets: " + source);
            sources.push_back(swift(source));
            if (o.narrow_target_path) result.source_inputs.emplace_back(source);
        }
        if (o.public_interface_headers) {
            std::set<fs::path> includes;
            for (const auto &include : group.value("includes", Json::array())) {
                const fs::path path = include.at("path").get<std::string>();
                if (include.value("isSystem", false) || !includes.insert(path).second)
                    fail("--public-interface-headers requires ordinary compile include roots.");
            }
            if (includes != public_header_roots)
                fail("--public-interface-headers requires exactly its public roots on the compile command.");
        }
        bool treated_system_include = false;
        for (const auto &include : group.value("includes", Json::array())) {
            if (treated_system_include && !include.value("isSystem",false))
                fail("Cannot preserve ordinary-before-system include ordering for fetched headers.");
            auto path = fs::weakly_canonical(include.at("path").get<std::string>());
            reject_exclusion(path, "header search directory");
            if (!system_sqlite_include.empty() && path == system_sqlite_include &&
                include.value("isSystem", false) && !include.contains("languages")) continue;
            if (inputs.native_zlib_include && path == inputs.native_zlib_include->first &&
                include.value("isSystem", false) && !include.contains("languages") &&
                include.contains("backtrace") &&
                include.at("backtrace") == inputs.native_zlib_include->second)
                continue;
            const auto match_binary_include = [&](const auto &includes) {
                const auto match = includes.find(path);
                return match != includes.end() && include.contains("backtrace") &&
                       match->second.first == include.at("backtrace").get<std::size_t>() &&
                       include.value("isSystem", false) == match->second.second;
            };
            if (const bool inherited = match_binary_include(inherited_binary_includes);
                match_binary_include(binary_includes) || inherited) {
                const bool exact = fs::path(include.at("path").get<std::string>()) == path &&
                                   !include.contains("languages");
                if ((inherited && !exact) ||
                    (inherited_binary_includes.count(path) && binary_includes.count(path)))
                    fail("Ambiguous or noncanonical inherited XCFramework include: " + path.string());
                if (exact && outward_binary_includes.count(path))
                    public_binary_headers[id].emplace(path, include.value("isSystem", false));
                continue;
            }
            if (const auto forwarded = forwarded_raw_headers.find(path); forwarded != forwarded_raw_headers.end()) {
                if (fs::path(include.at("path").get<std::string>()) != path || include.value("isSystem", false) ||
                    include.contains("languages") || !include.contains("backtrace") ||
                    include.at("backtrace").get<std::size_t>() != forwarded->second ||
                    raw_bundle_headers.count(path) || binary_includes.count(path) || inherited_binary_includes.count(path))
                    fail("Forwarded XCFramework headers must come from the proven PRIVATE INTERFACE link.");
                used_forwarded_raw_headers.insert(path);
                if (std::any_of(inferred_archives.begin(), inferred_archives.end(), [&](const auto &entry) {
                        return path == entry.second.headers_root;
                    })) used_archive_headers.insert(path);
                continue;
            }
            if (raw_bundle_headers.count(path) && !include.value("isSystem", false) &&
                fs::path(include.at("path").get<std::string>()) == path &&
                include.contains("backtrace")) {
                const auto &trace = target.at("backtraceGraph");
                const auto &node = trace.at("nodes").at(include.at("backtrace").get<std::size_t>());
                if (node.contains("command") &&
                    trace.at("commands").at(node.at("command").get<std::size_t>()) == "target_include_directories") {
                    if (required_archive_headers.count(path)) used_archive_headers.insert(path);
                    continue;
                }
            }
            if (std::any_of(binaries.begin(), binaries.end(), [&](const auto &entry) {
                return within(root / entry.second.path, path);
            })) fail("XCFramework headers must come from a proven direct CMake link.");
            if (const auto mapped = mapped_includes.find(path); mapped != mapped_includes.end() &&
                include.contains("backtrace") && mapped_link_sites.count(include.at("backtrace").get<std::size_t>()) &&
                include.value("isSystem", false) == mapped->second) continue;
            if (!fetch_generated_include.empty() && path == fetched.front().build) {
                if (fs::path(include.at("path").get<std::string>()) != path ||
                    include.value("isSystem", false) ||
                    (!is_fetched && (!include.contains("backtrace") ||
                        !fetch_link_sites.count(include.at("backtrace").get<std::size_t>()))))
                    fail("FetchContent generated include must belong to its owner or a proven direct link.");
                if (is_fetched) fetch_generated_used_by_owner = true;
                path = fetch_generated_include;
            }
            if (within(build_root, path)) {
                const auto was_staged = std::any_of(approved_headers.begin(), approved_headers.end(),
                                                    [&](const fs::path &file) { return within(path, file); });
                const auto has_generated_c = std::any_of(staged_sources.begin(), staged_sources.end(),
                    [&](const auto &entry) { return within(path, entry.first); });
                if (!was_staged && !has_generated_c)
                    fail("Build includes require an explicitly staged header or C/C++ source.");
                path = (root / path.lexically_relative(build_root)).lexically_normal();
            }
            if (fetch_header_executable && (within(fetched.front().source, path) || within(path, fetched.front().source))) {
                if (id != executable_header_owner || executable_header_used || path != executable_header_root ||
                    !executable_header_link_site ||
                    fs::path(include.at("path").get<std::string>()) != path ||
                    !include.contains("backtrace") || include.at("backtrace") != *executable_header_link_site ||
                    include.value("isSystem", false) || include.contains("languages"))
                    fail("Fetched executable includes must come from the proven direct header-only dependency.");
                executable_header_used = true;
            }
            if (origin && fetched.size() > 1 && !within(origin->source, path)) {
                const auto proven_public_include = [&] {
                    const fs::path raw = include.at("path").get<std::string>();
                    if (raw != path || include.value("isSystem", false) || !include.contains("backtrace"))
                        return false;
                    for (const auto &snapshot : fetched) {
                        if (!within(snapshot.source, path)) continue;
                        const auto owner = fetched_ids.find(snapshot.source);
                        if (owner == fetched_ids.end()) return false;
                        std::size_t matches = 0;
                        for (const auto &id : owner->second) {
                            const auto site = fetch_direct_link_sites.find(id);
                            if (site == fetch_direct_link_sites.end() ||
                                site->second != include.at("backtrace").get<std::size_t>()) continue;
                            const auto producer = read_reply(reply_file(reply, entries.at(id)));
                            for (const auto &published : producer.value("interfaceIncludes", Json::array()))
                                if (!published.value("isSystem", false) && !published.contains("languages") &&
                                    fs::path(published.at("path").get<std::string>()) == path) ++matches;
                        }
                        return matches == 1;
                    }
                    return false;
                };
                if (!proven_public_include())
                    fail("Cross-FetchContent include requires a public source directory from a proven direct link: " +
                         path.string());
            }
            const bool local_system = include.value("isSystem", false) &&
                proven_fetched_system_include(context, inputs, include, path);
            if (local_system && !o.treat_fetched_system_includes_as_normal)
                fail("External or system include directories are not supported. This proven fetched SYSTEM include "
                     "can be treated as an ordinary include with --treat-fetched-system-includes-as-normal.");
            if ((include.value("isSystem", false) && !local_system) || !within(root, path))
                fail("External or system include directories are not supported.");
            if (local_system) {
                treated_system_include = true;
                std::cerr << "Treating fetched SYSTEM include as ordinary headerSearchPath: "
                          << path.lexically_relative(root).generic_string() << '\n';
            }
            const auto relative_include = path.lexically_relative(root).generic_string();
            if (!fs::exists(path))
                fail("Include directory does not exist for " + result.name + ": " + relative_include);
            if (!fs::is_directory(path))
                fail("Include path is not a directory for " + result.name + ": " + relative_include);
            if (result.executable || path != result.headers) {
                const auto setting = ".headerSearchPath(" + swift(relative_include) + ")";
                if (o.narrow_target_path) result.include_settings.emplace(setting, relative_include);
                if (std::find(settings.begin(), settings.end(), setting) == settings.end())
                    settings.push_back(setting);
            }
        }
        if (used_archive_headers != required_archive_headers)
            fail("archiveHeaders must match a direct private CMake include directory.");
        static const CompileDefinitionEdits no_definition_edits;
        const auto defines = render_compile_definitions(
            definitions, id == selected_id ? o.compile_definition_edits : no_definition_edits,
            result.name, edited_definitions);
        settings.insert(settings.end(), defines.begin(), defines.end());
        if (!preserved_flags.empty()) {
            Strings literals;
            for (const auto &flag : preserved_flags) literals.push_back(swift(flag));
            settings.push_back(".unsafeFlags([" + join(literals) + "])");
            std::cerr << "Preserving compiler flags as unsafeFlags for local use only; versioned SwiftPM dependencies reject them: "
                      << join(preserved_flags) << '\n';
        }
        if (mixed) {
            if (!first_group_settings) first_group_settings = result.settings;
            else if (*first_group_settings != result.settings)
                fail("SwiftPM cannot preserve different compile definitions or include paths for C and C++ in one target.");
        }
    }
    if (used_forwarded_raw_headers.size() != forwarded_raw_headers.size())
        fail("Forwarded XCFramework headers were not present in the evaluated compile groups.");
    auto &sources = result.sources;
    if (sources.empty()) fail("No C or C++ sources found.");
    if (object_edge && sources.size() != result.object_artifacts.size())
        fail("Object artifact count does not match its compiled source count: " + result.name);
    std::sort(sources.begin(), sources.end());

}

} // namespace cmake2spm
