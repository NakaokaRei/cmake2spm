#pragma once
#include "cmake.hpp"

namespace cmake2spm {

// Install an optional root-scope, native-toolchain-only probe. Its evaluated
// output must be corroborated by the codemodel before any linker setting is emitted.
bool add_native_zlib_probe(const fs::path &build, Strings &defines);
fs::path verify_native_zlib(const Json &target, const fs::path &build,
                            const std::string &configuration);
bool direct_private_native_zlib_edge(const Json &consumer, const Json &edge);

} // namespace cmake2spm
