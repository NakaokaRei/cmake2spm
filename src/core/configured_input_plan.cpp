#include "configured_input_plan.hpp"
#include "configured_headers.hpp"
#include "configured_sources.hpp"
#include "installed_headers.hpp"
#include "public_header_fileset.hpp"
#include "target_selection.hpp"
#include "files.hpp"

#include <algorithm>
#include <regex>
#include <stdexcept>
#include <utility>

namespace cmake2spm {

ConfiguredInputPlan plan_configured_inputs(Options &o, const fs::path &root,
    const fs::path &cmake_root, const fs::path &build_root, const fs::path &auxiliary,
    bool eligible_default, bool trace_default_headers, bool eligible_apple_graph) {
    ConfiguredInputPlan result;
    if (o.auto_configured_headers) {
        const auto reply = build_root / ".cmake/api/v1/reply";
        const auto configured = read_configuration(reply, o.configuration, nullptr, "--auto-configured-headers");
        const auto selected = select_targets(o, configured, reply, cmake_root, build_root);
        const auto target = read_reply(reply_file(reply, selected.entries.at(selected.selected_id)));
        o.generated_headers = infer_configured_headers(target, root, cmake_root, build_root, false, true);
        for (const auto &path : o.generated_headers)
            result.by_target[selected.selected_id].insert(build_root / path);
    } else if (eligible_apple_graph) {
        const auto reply = build_root / ".cmake/api/v1/reply";
        const auto configured = read_configuration(reply, o.configuration, nullptr, "--auto-xcframework");
        if (auto plan = infer_apple_graph_configured_headers(o, configured, reply, root, cmake_root, build_root)) {
            o.generated_headers = std::move(plan->generated);
            result.by_target = std::move(plan->by_target);
        }
    } else if (eligible_default) {
        // Ordinary discovery is allowed to infer already-configured headers of
        // independent or proven PRIVATE static roots, but never executes a header utility.
        const auto reply = build_root / ".cmake/api/v1/reply";
        const auto apply_selection = [&](std::string package_name, std::string target_name, std::string module_name) {
            result.package_name = std::move(package_name);
            o.multiple_products = false;
            o.product_targets.clear();
            o.target = std::move(target_name);
            o.module_name = std::move(module_name);
            o.auto_headers = false;
            result.export_directory = auxiliary / o.module_name;
        };
        // Prefer exact declared public membership for a single selected
        // library, even if ordinary include-directory discovery would work.
        // Do not let that broader path export private/unlisted headers.
        if (cmake_root == root && !exists_any(auxiliary) && auxiliary == fs::weakly_canonical(auxiliary)) {
            try {
                const auto configured = read_configuration(reply, o.configuration, nullptr, "--auto-headers");
                const auto selected = select_targets(o, configured, reply, cmake_root, build_root);
                if (!o.multiple_products || selected.selected_products.size() == 1) {
                    const auto target = read_reply(reply_file(reply, selected.entries.at(selected.selected_id)));
                    const auto target_name = target.at("name").get<std::string>();
                    auto module_name = o.multiple_products ? target_name : o.module_name;
                    if (o.multiple_products) std::replace(module_name.begin(), module_name.end(), '-', '_');
                    if (std::regex_match(module_name, std::regex("[A-Za-z][A-Za-z0-9_]*"))) {
                        if (auto headers = infer_public_header_fileset(target, root, build_root)) {
                            apply_selection(selected.package_name, target_name, std::move(module_name));
                            o.generated_headers = std::move(headers->generated);
                            o.exported_headers = std::move(headers->exported);
                            return result;
                        }
                        // A SwiftPM publicHeadersPath cannot be the package
                        // root or configured binary root. The general header
                        // plan may stage a header there, but cannot export it.
                        // Prefer the exact installed header set in this case.
                        const auto includes = target.value("interfaceIncludes", Json::array());
                        const bool root_include = std::any_of(includes.begin(), includes.end(), [&](const Json &include) {
                            const fs::path path(include.at("path").get<std::string>());
                            return path == root || path == build_root;
                        });
                        if (root_include)
                            if (auto headers = infer_installed_source_headers(configured,
                                    selected.entries.at(selected.selected_id), target, reply, root, cmake_root, build_root, o.probe_native_zlib)) {
                                apply_selection(selected.package_name, target_name, std::move(module_name));
                                o.generated_headers = std::move(headers->generated);
                                o.exported_headers = std::move(headers->exported);
                                return result;
                            }
                    }
                }
            } catch (const std::exception &) {
                // Inference is optional; preserve the normal strict path
                // when the selected declaration cannot be proven.
            }
        }
        std::optional<ConfiguredHeaderPlan> plan;
        try {
            const auto configured = read_configuration(reply, o.configuration, nullptr, "--auto-configured-headers");
            plan = infer_default_configured_headers(o, configured, reply, root, cmake_root, build_root, trace_default_headers);
        } catch (const std::exception &) {
            // Older/non-matching File API metadata remains on the existing path.
        }
        if (plan) {
            result.public_graph = plan->public_graph;
            o.generated_headers = std::move(plan->generated);
            result.by_target = std::move(plan->by_target);
        } else {
            // A single selected target may have configure-generated C/C++
            // sources or an installed public header list. Preserve exact headers in their own
            // directory, never the compiled files.
            std::optional<ConfiguredSourcePlan> sources;
            std::optional<InstalledHeaderPlan> installed;
            std::string target_name, module_name, package_name;
            try {
                const auto configured = read_configuration(reply, o.configuration, nullptr, "--auto-headers");
                const auto selected = select_targets(o, configured, reply, cmake_root, build_root);
                if (!o.multiple_products || selected.selected_products.size() == 1) {
                    const auto target = read_reply(reply_file(reply, selected.entries.at(selected.selected_id)));
                    target_name = target.at("name").get<std::string>();
                    module_name = o.multiple_products ? target_name : o.module_name;
                    if (o.multiple_products) std::replace(module_name.begin(), module_name.end(), '-', '_');
                    package_name = selected.package_name;
                    if (std::regex_match(module_name, std::regex("[A-Za-z][A-Za-z0-9_]*")) &&
                        !exists_any(auxiliary) && auxiliary == fs::weakly_canonical(auxiliary)) {
                        if (cmake_root == root && (!o.multiple_products || selected.available_products.size() == 1))
                            sources = infer_configured_source_layout(target, root, build_root);
                        if (!sources && !installed)
                            installed = infer_installed_source_headers(configured, selected.entries.at(selected.selected_id),
                                                                  target, reply, root, cmake_root, build_root, o.probe_native_zlib);
                    }
                }
            } catch (const std::exception &) {
                // Preserve the ordinary strict converter when evidence fails.
            }
            if (sources || installed) {
                // Reuse single-target generated-source/header export validation.
                apply_selection(std::move(package_name), std::move(target_name), std::move(module_name));
                if (sources) {
                    o.generated_headers = std::move(sources->headers);
                    o.generated_sources = std::move(sources->sources);
                    o.exported_headers = o.generated_headers;
                } else {
                    o.generated_headers = std::move(installed->generated);
                    o.exported_headers = std::move(installed->exported);
                }
            }
        }
    }
    return result;
}

} // namespace cmake2spm
