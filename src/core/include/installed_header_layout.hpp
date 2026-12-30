#pragma once

#include "installed_headers.hpp"

#include <set>

namespace cmake2spm {

inline bool ordinary_installed_include(const Json &include) {
    return !include.value("isSystem", false) && !include.contains("languages");
}

std::optional<InstalledHeaderPlan> infer_source_only_install_headers(
    const Json &target, const Json &headers, const Json &group,
    const fs::path &root, const fs::path &source_dir, const fs::path &build_root,
    const fs::path &header_destination);

std::optional<InstalledHeaderPlan> infer_nested_source_install_headers(
    const Json &target, const Json &headers, const Json &includes,
    const fs::path &root, const fs::path &cmake_root, const fs::path &build_root);

std::optional<InstalledHeaderPlan> infer_mirrored_install_headers(
    const Json &target, const Json &headers, const Json &includes,
    const fs::path &root, const fs::path &source_dir, const fs::path &build_root,
    const fs::path &build_dir);

std::optional<InstalledHeaderPlan> infer_direct_configured_install_headers(
    const Json &target, const Json &headers, const Json &includes,
    const fs::path &root, const fs::path &source_dir, const fs::path &build_root,
    const fs::path &build_dir, const std::set<fs::path> &install_metadata);

std::optional<InstalledHeaderPlan> infer_subdirectory_configured_install_headers(
    const Json &target, const Json &headers, const Json &includes,
    const fs::path &root, const fs::path &build_root,
    const std::set<fs::path> &install_metadata);

} // namespace cmake2spm
