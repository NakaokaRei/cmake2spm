#pragma once

#include "conversion.hpp"

namespace cmake2spm::detail {

// Convert one evaluated destination into a manifest and staged inputs.
void convert(const Options &options, bool allow_existing_ios_bundle = true,
             const fs::path &staged_macos_bundle = {}, const fs::path &original_source = {});

} // namespace cmake2spm::detail
