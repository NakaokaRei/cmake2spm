#pragma once

#include "conversion.hpp"

#include <optional>
#include <set>

namespace cmake2spm {

// Resolve local literal includes for a flat, canonical C header directory.
// Only headers reachable from the declared public files are selected.
std::optional<std::set<fs::path>> flat_c_header_closure(
    const fs::path &directory, const std::set<fs::path> &public_headers);

} // namespace cmake2spm
