#include "configured_headers.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>

namespace cmake2spm {

bool may_trace_root_configured_headers(const fs::path &source) {
    // A bounded, case-insensitive source check is only an optimization for
    // collecting a trace. It is never evidence for a configured output.
    auto scripts = local_configure_scripts(source);
    scripts.push_back(source / "CMakeLists.txt");
    for (const auto &script : scripts) {
        if (!fs::is_regular_file(script) || script != fs::weakly_canonical(script) ||
            fs::file_size(script) > 2 * 1024 * 1024) continue;
        std::ifstream input(script);
        std::string text((std::istreambuf_iterator<char>(input)), {});
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (text.find("configure_file") != std::string::npos) return true;
    }
    return false;
}

namespace {
// A header need not be listed as a CMake target source. For an explicitly
// requested standalone root, recognize the actual top-level configure_file
// call as additional evidence, not a guessed extension or a source-text scan.
std::set<fs::path> root_configured_header_outputs(const Json &target, const fs::path &cmake_root,
                                                 const fs::path &build_root,
                                                 const fs::path &apple_graph_trace = {},
                                                 const std::set<std::string> &declared_utilities = {}) {
    if (!target.contains("paths") ||
        target.at("paths").value("source", "") != "." || target.at("paths").value("build", "") != ".")
        return {};
    const auto trace = apple_graph_trace.empty() ? build_root / "cmake2spm-configure-trace.jsonl" : apple_graph_trace;
    if (trace != fs::weakly_canonical(trace) || !fs::is_regular_file(trace) || fs::file_size(trace) > 16 * 1024 * 1024)
        fail("Expected a bounded canonical CMake configure trace.");
    std::ifstream input(trace);
    std::string line;
    if (!std::getline(input, line) || Json::parse(line).at("version").at("major") != 1)
        fail("Unsupported CMake configure trace format.");
    std::set<fs::path> outputs, duplicates, foreign_configures;
    const auto cmake_file = cmake_root / "CMakeLists.txt";
    if (cmake_file != fs::canonical(cmake_file)) return {};
    while (std::getline(input, line)) {
        const auto record = Json::parse(line);
        const auto command = record.value("cmd", "");
        // Full configure traces expose build-rule declarations even when
        // they originate in a helper or toolchain instead of the root.
        if (!apple_graph_trace.empty() && command == "add_custom_command") return {};
        if (!apple_graph_trace.empty() && command == "add_custom_target") {
            const auto &args = record.at("args");
            // Only explicitly named root utility declarations without
            // BYPRODUCTS can coexist with this additional configure proof.
            // Never run the custom target or infer it from a name alone.
            if (record.value("file", "") != cmake_file.string() || !args.is_array() || args.empty() ||
                !declared_utilities.count(args.at(0).get<std::string>()) ||
                std::find(args.begin(), args.end(), "BYPRODUCTS") != args.end()) return {};
        }
        if (record.value("file", "") != cmake_file.string()) {
            // The additional graph proof is deliberately root-only. Do not
            // attribute an output to a root command if local included code
            // could generate or replace it in another evaluation context.
            if (!apple_graph_trace.empty()) {
                if (within(cmake_root, fs::path(record.value("file", "")))) return {};
                // A toolchain or externally included configure script can
                // name the same absolute output. Treat its root-relative
                // spelling conservatively too; only the root call can prove
                // an unlisted output.
                if (command == "configure_file") {
                    const auto &args = record.at("args");
                    if (args.size() < 2) return {};
                    auto output = build_root / fs::path(args.at(1).get<std::string>());
                    if (fs::is_directory(output)) output /= fs::path(args.at(0).get<std::string>()).filename();
                    foreign_configures.insert(fs::weakly_canonical(output));
                }
            }
            continue;
        }
        const auto &args = record.at("args");
        // Keep the additional trace evidence narrow. Opaque root operations
        // and file mutations can overwrite a configure_file result without
        // a second configure_file call; use only listed-source proof then.
        if (command == "execute_process" || command == "add_subdirectory" || command == "cmake_language")
            return {};
        if (!apple_graph_trace.empty()) {
            // A configure-time placeholder must not be inferred if the
            // project also declares opaque or build-time producers. Keep
            // explicit staging available for such projects.
            if (command == "include" || command == "find_package" || command == "fetchcontent_makeavailable" ||
                command == "fetchcontent_populate")
                return {};
        }
        if (command == "file") {
            static const std::set<std::string> read_only{"READ", "STRINGS", "GLOB", "GLOB_RECURSE", "SIZE", "TIMESTAMP",
                "MD5", "SHA1", "SHA224", "SHA256", "SHA384", "SHA512", "SHA3_224", "SHA3_256", "SHA3_384", "SHA3_512"};
            if (!args.is_array() || args.empty() || !read_only.count(args.at(0).get<std::string>())) return {};
        }
        if (command != "configure_file") continue;
        if (!args.is_array() || args.size() < 2) continue;
        const fs::path raw_output(args.at(1).get<std::string>());
        const fs::path raw_source(args.at(0).get<std::string>());
        const auto source = cmake_root / raw_source;
        auto name = build_root / raw_output;
        if (fs::is_directory(name)) name /= raw_source.filename();
        const auto output = fs::weakly_canonical(name);
        if (!within(build_root, output) || output.parent_path() == build_root ||
            !header_extension(output) || !fs::is_regular_file(output)) continue;
        // Multiple writes to the same output are ambiguous, regardless of
        // whether both calls otherwise meet the supported restrictions.
        if (!outputs.insert(output).second) duplicates.insert(output);
        if (record.value("frame", 0) != 1 || record.value("global_frame", 0) != 1 ||
            raw_output != output || name != output ||
            (args.size() != 2 && !(args.size() == 3 && args.at(2) == "@ONLY")) ||
            source != fs::weakly_canonical(source) || !within(cmake_root, source) ||
            !fs::is_regular_file(source) || source.extension() != ".in" ||
            source.stem() != output.filename()) duplicates.insert(output);
    }
    if (!input.eof()) fail("Could not read the CMake configure trace.");
    for (const auto &invalid : duplicates) outputs.erase(invalid);
    for (const auto &invalid : foreign_configures) outputs.erase(invalid);
    return outputs;
}

std::set<fs::path> configured_include_files(const fs::path &directory, const fs::path &build_root,
                                             const std::set<fs::path> &approved) {
    if (directory == build_root || !within(build_root, directory) || directory != fs::canonical(directory) ||
        !fs::is_directory(directory))
        fail("Configured headers require an ordinary build include subdirectory.");
    std::set<fs::path> files;
    for (const auto &entry : fs::recursive_directory_iterator(directory)) {
        const auto type = entry.symlink_status().type();
        if (type == fs::file_type::directory) continue;
        if (type != fs::file_type::regular || !approved.count(entry.path()))
            fail("Configured build include contains an unproven file: " + entry.path().string());
        files.insert(entry.path());
    }
    if (files.empty()) fail("Configured build include has no evaluated header input.");
    return files;
}
} // namespace

std::set<fs::path> configured_utility_trace_outputs(const Json &target,
    const fs::path &cmake_root, const fs::path &build_root,
    const std::set<std::string> &declared_utilities) {
    if (declared_utilities.empty()) return {};
    return root_configured_header_outputs(target, cmake_root, build_root,
        build_root / "cmake2spm-unknown-archives.jsonl", declared_utilities);
}

Strings infer_configured_headers(const Json &target, const fs::path &root,
                                 const fs::path &cmake_root, const fs::path &build_root,
                                 bool proven_source_graph, bool use_root_configure_trace,
                                 const fs::path &apple_graph_trace) {
    if (target.at("type") != "STATIC_LIBRARY" || populated(target, "orderDependencies") ||
        populated(target, "objectDependencies") ||
        (!proven_source_graph && (populated(target, "dependencies") || populated(target, "linkLibraries") ||
         populated(target, "interfaceLinkLibraries") || populated(target, "compileDependencies") ||
         populated(target, "interfaceCompileDependencies"))))
        fail("--auto-configured-headers requires a standalone static library with no build dependencies.");
    std::set<fs::path> approved, included;
    for (const auto &source : target.at("sources")) {
        const auto raw = cmake_root / source.at("path").get<std::string>();
        const auto file = fs::weakly_canonical(raw);
        if (!source.value("isGenerated", false) && !within(build_root, file)) continue;
        if (raw != file || !within(build_root, file) || !header_extension(file) ||
            source.contains("compileGroupIndex") || !fs::is_regular_file(file))
            fail("Configured header inference requires an existing non-compiling build header: " + file.string());
        const auto destination = root / file.lexically_relative(build_root);
        if (exists_any(destination) || destination != fs::weakly_canonical(destination) || !approved.insert(file).second)
            fail("Configured header inference would overwrite or alias a staged input: " + destination.string());
    }
    if ((use_root_configure_trace && !proven_source_graph) || !apple_graph_trace.empty()) {
        std::set<fs::path> outputs;
        if (apple_graph_trace.empty()) {
            outputs = root_configured_header_outputs(target, cmake_root, build_root);
        } else {
            // A missing or unsupported optional trace must not turn proven
            // listed-source inference into a regression.
            try {
                outputs = root_configured_header_outputs(target, cmake_root, build_root, apple_graph_trace);
            } catch (const std::exception &) {}
        }
        for (const auto &group : target.at("compileGroups")) {
            for (const auto &include : group.value("includes", Json::array())) {
                const fs::path dir(include.at("path").get<std::string>());
                if (!within(build_root, dir)) continue;
                for (const auto &file : outputs) {
                    if (!within(dir, file) || approved.count(file)) continue;
                    const auto destination = root / file.lexically_relative(build_root);
                    if (exists_any(destination) || destination != fs::weakly_canonical(destination))
                        fail("Configured header inference would overwrite or alias a staged input: " + destination.string());
                    approved.insert(file);
                }
            }
        }
    }
    if (approved.empty()) fail("No evaluated configure-generated headers to stage.");
    for (const auto &group : target.at("compileGroups")) {
        for (const auto &include : group.value("includes", Json::array())) {
            const fs::path raw = include.at("path").get<std::string>();
            const auto dir = fs::weakly_canonical(raw);
            if (!within(build_root, dir)) continue;
            if (raw.lexically_normal() != dir || include.value("isSystem", false) || include.contains("languages"))
                fail("Configured header inference requires ordinary canonical build includes.");
            const auto files = configured_include_files(dir, build_root, approved);
            included.insert(files.begin(), files.end());
        }
    }
    if (included != approved) fail("Configured header inference could not prove all evaluated build headers in compile includes.");
    Strings result;
    for (const auto &file : approved) result.push_back(file.lexically_relative(build_root).generic_string());
    return result;
}

std::map<fs::path, fs::path> read_private_configured_includes(const Json &target,
    const fs::path &root, const fs::path &build_root, const std::set<fs::path> &approved) {
    if (approved.empty()) return {};
    std::map<fs::path, fs::path> paths;
    std::set<fs::path> used;
    const auto &backtrace = target.at("backtraceGraph");
    for (const auto &group : target.at("compileGroups"))
        for (const auto &include : group.value("includes", Json::array())) {
            const fs::path raw(include.at("path").get<std::string>());
            const auto directory = fs::weakly_canonical(raw);
            if (!within(build_root, directory)) continue;
            if (raw != directory || include.value("isSystem", false) || include.contains("languages") ||
                !include.contains("backtrace")) fail("Expected a canonical private configured include.");
            const auto site = backtrace.at("nodes").at(include.at("backtrace").get<std::size_t>());
            if (!site.contains("command") ||
                backtrace.at("commands").at(site.at("command").get<std::size_t>()) != "target_include_directories")
                fail("Expected a direct target_include_directories for private configured headers.");
            const auto mapped = root / directory.lexically_relative(build_root);
            for (const auto &entry : target.value("interfaceIncludes", Json::array())) {
                const auto path = fs::weakly_canonical(entry.at("path").get<std::string>());
                if (within(path, directory) || within(directory, path) || within(path, mapped) || within(mapped, path))
                    fail("A configured PRIVATE include must not overlap a published include directory.");
            }
            if (mapped != fs::canonical(mapped) || !fs::is_directory(mapped))
                fail("Private configured include must mirror its build directory.");
            const auto files = configured_include_files(directory, build_root, approved);
            for (const auto &file : files) {
                if (!archives_match(file, root / file.lexically_relative(build_root)))
                    fail("Private configured header differs from its staged mirror.");
                used.insert(file);
            }
            if (!paths.emplace(directory, mapped).second) fail("Duplicate private configured include.");
        }
    if (used != approved) fail("Private configured includes do not account for the exact staged headers.");
    return paths;
}

fs::path read_public_include(const Json &target, const fs::path &root, const fs::path &build_root,
                             const std::set<fs::path> *approved_build_headers) {
    const auto type = target.at("type").get<std::string>();
    if (type != "STATIC_LIBRARY" && type != "SHARED_LIBRARY")
        fail("--auto-headers requires a static or shared CMake library.");
    const auto includes = target.find("interfaceIncludes");
    if (includes == target.end() || includes->empty())
        fail("--auto-headers found no public include directory. Use an explicit header option.");
    if (!includes->is_array()) fail("Invalid interfaceIncludes in the CMake reply.");

    std::set<fs::path> paths;
    for (const auto &include : *includes) {
        if (include.value("isSystem", false) || include.contains("languages"))
            fail("--auto-headers cannot use system or language-specific public includes.");
        const fs::path candidate = include.at("path").get<std::string>();
        auto normalized = candidate.lexically_normal();
        if (!normalized.has_filename()) normalized = normalized.parent_path();
        if (approved_build_headers && within(build_root, normalized)) {
            if (!candidate.is_absolute() || fs::weakly_canonical(candidate) != normalized)
                fail("Configured public build include must be canonical.");
            const auto files = configured_include_files(normalized, build_root, *approved_build_headers);
            const auto mapped = root / normalized.lexically_relative(build_root);
            if (mapped == root || !fs::is_directory(mapped) || mapped != fs::canonical(mapped))
                fail("Configured public build include must mirror an ordinary source subdirectory.");
            for (const auto &file : files)
                if (!archives_match(file, root / file.lexically_relative(build_root)))
                    fail("Configured public header differs from its staged mirror.");
            paths.insert(mapped);
            continue;
        }
        if (!candidate.is_absolute() || normalized == root || !within(root, normalized) ||
            within(build_root, normalized))
            fail("--auto-headers requires public includes below the source directory, not the build tree: " +
                 candidate.string());
        fs::path prefix;
        for (const auto &component : candidate) {
            prefix /= component;
            if (fs::is_symlink(prefix))
                fail("--auto-headers cannot follow a symlink in a public include path: " + candidate.string());
        }
        if (!fs::is_directory(candidate) || fs::canonical(candidate) != normalized)
            fail("--auto-headers requires an existing public include directory: " + candidate.string());
        paths.insert(normalized);
    }
    if (paths.size() != 1)
        fail("--auto-headers found multiple public include directories. Use an explicit header option.");
    return *paths.begin();
}

} // namespace cmake2spm
