#pragma once

#include "cmake.hpp"
#include "fetchcontent.hpp"

#include <map>
#include <set>

namespace cmake2spm {

// Narrow source-only graph proof for automatic normal dependency resolution.
using FetchRoots = std::map<std::string, fs::path>;

struct FetchResolution {
    Json configuration;
    fs::path reply;
    fs::path source;
    fs::path build;
    FetchRoots fetched;
    std::set<std::string> products; // target names, not File API IDs
    FetchGitPins git_pins;
};

FetchRoots discover_resolved_fetch_sources(const Json &configuration, const fs::path &reply,
                                           const fs::path &source, const fs::path &build,
                                           const std::set<std::string> &products, FetchSubdirs *subdirs = nullptr);
void require_matching_fetch_resolutions(const FetchResolution &normal, const FetchResolution &other);
bool can_infer_normal_fetchcontent(const Options &options, const fs::path &original_source);
std::vector<FetchContentSource> infer_normal_fetchcontent(const Options &options,
    const fs::path &original_source, const fs::path &source,
    const fs::path &normal_build, const fs::path &replay_build);


} // namespace cmake2spm
