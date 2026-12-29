#pragma once

#include "conversion.hpp"
#include <optional>

namespace cmake2spm {

std::optional<std::string> read_implicit_cxx_dialect(const fs::path &build);
bool read_native_implicit_cxx_math(const fs::path &build);

} // namespace cmake2spm
