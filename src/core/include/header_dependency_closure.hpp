#pragma once

#include "conversion.hpp"

#include <optional>
#include <set>

namespace cmake2spm {

// Resolve local literal includes for a flat, canonical C header directory.
// Only headers reachable from the declared public files are selected.
std::optional<std::set<fs::path>> flat_c_header_closure(
    const fs::path &directory, const std::set<fs::path> &public_headers);

// Opt-in inference proof: one root C header, at least one nested header,
// and every header in the directory is reachable through literal includes.
// Conditional branches remain unresolved; the consuming Clang evaluates them.
std::optional<fs::path> infer_single_c_entry_header(const fs::path &directory);

} // namespace cmake2spm
