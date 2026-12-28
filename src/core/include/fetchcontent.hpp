#pragma once

#include "conversion.hpp"

#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace cmake2spm {

struct FetchContentSource {
    fs::path source;
    fs::path build;
    bool binary_only = false;
    fs::path cmake_source;
    bool infer_source_subdir = false;
};

using FetchSubdirs = std::map<std::string, fs::path>;
using FetchGitPins = std::map<std::string, std::pair<std::string, std::string>>; // commit, origin URL

// Recover the CMake entry directory from a target whose source/build
// subdirectory suffixes correspond. Do not infer custom binary directories.
std::optional<fs::path> resolved_fetch_cmake_source(const fs::path &source_root,
    const fs::path &build_root, const fs::path &target_source, const fs::path &target_build);

std::map<std::string, fs::path> observe_normal_fetchcontent(const fs::path &root,
                                                           const fs::path &build, const Strings &defines, FetchSubdirs &subdirs, FetchGitPins &git_pins);

Strings acquire_fetchcontent(const fs::path &root, const fs::path &cmake_root, const Strings &defines,
                              const std::vector<fs::path> &explicit_archives, FetchSubdirs &subdirs);

std::vector<FetchContentSource> prepare_fetchcontent(const Strings &specs, const fs::path &root,
                                                      const fs::path &build, Strings &defines,
                                                     const std::vector<fs::path> &explicit_archives,
                                                     const FetchSubdirs &subdirs = {});

} // namespace cmake2spm
