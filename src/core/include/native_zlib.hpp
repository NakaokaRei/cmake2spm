#pragma once
#include "cmake.hpp"

namespace cmake2spm {

// Install an optional root-scope, native-toolchain-only probe. Its evaluated
// output must be corroborated by the codemodel before any linker setting is emitted.
bool has_linked_native_zlib(const Json &targets);
bool configured_native_zlib_candidate(const fs::path &build, const std::string &requested);
void require_matching_native_zlib_graphs(const fs::path &normal, const fs::path &probed,
                                         const std::string &requested);
void require_matching_native_zlib_imports(const fs::path &normal_trace, const fs::path &probe_trace,
                                          const fs::path &build, const std::string &requested);
bool add_native_zlib_probe(const fs::path &build, Strings &defines);
// The caller must have actually installed the probe for this configure.
std::optional<fs::path> inert_native_zlib_probe_metadata(const fs::path &build);
fs::path verify_native_zlib(const Json &target, const fs::path &build,
                            const std::string &configuration);
bool direct_private_native_zlib_edge(const Json &consumer, const Json &edge);

} // namespace cmake2spm
