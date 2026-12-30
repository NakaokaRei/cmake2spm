#pragma once

#include "strings.hpp"

#include <map>
#include <optional>
#include <set>
#include <string>

namespace cmake2spm {

using CompileDefinitionEdits = std::map<std::string, std::optional<std::string>>;

// Map one evaluated CMake compile group. Project-wide dialect consistency and
// target selection are the conversion driver's responsibility.
void validate_compile_standard(bool cxx, const std::string &standard, const std::string &target);
std::string consume_compile_standard(Strings &flags, bool cxx, const std::string &standard,
                                     const std::string &target);
void consume_definition_flags(Strings &flags, Strings &definitions);
// Opt-in, portable spelling only; the resulting SwiftPM unsafeFlags cannot
// be used by versioned package dependencies.
Strings consume_preserved_compiler_flags(Strings &flags, const Strings &requested, const Strings &omitted);
Strings unmapped_compile_flags(const Strings &flags, const Strings &omitted, bool omit_standard);
Strings render_compile_definitions(const Strings &definitions, const CompileDefinitionEdits &edits,
                                   const std::string &target, std::set<std::string> &used_edits);

} // namespace cmake2spm
