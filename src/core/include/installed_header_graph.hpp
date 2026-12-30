#pragma once

#include "narrow_layout.hpp"
#include "target_selection.hpp"

namespace cmake2spm {

// Attribute directory-wide installed FILE groups to distinct listed header
// owners in an ordinary, local C static-library graph. No CMake install runs.
std::optional<TargetHeaderFiles> infer_installed_header_graph(
    const Json &configuration, const TargetSelection &selection,
    const std::set<std::string> &roots, const fs::path &reply, const fs::path &root);

} // namespace cmake2spm
