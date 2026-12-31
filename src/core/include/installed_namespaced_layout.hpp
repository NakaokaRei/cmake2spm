#pragma once

#include "installed_headers.hpp"

namespace cmake2spm {

// A root C library with a namespace below its source public include root
// and a matching configure-generated header below its build include root.
std::optional<InstalledHeaderPlan> infer_namespaced_installed_headers(
    const Json &configuration, const Json &entry, const Json &target, const Json &directory,
    const Json &headers, const fs::path &header_destination, const fs::path &root,
    const fs::path &build, bool native_zlib_probe, bool native_threads = false);

} // namespace cmake2spm
