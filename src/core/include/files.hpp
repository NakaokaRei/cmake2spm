#pragma once

#include "conversion.hpp"

#include <map>
#include <set>

namespace cmake2spm {

[[noreturn]] void fail(const std::string &message);
[[noreturn]] void os_error(const std::string &message);

struct TempDirectory {
    fs::path path;
    TempDirectory();
    explicit TempDirectory(const fs::path &parent);
    ~TempDirectory();
    TempDirectory(const TempDirectory &) = delete;
    TempDirectory &operator=(const TempDirectory &) = delete;
};

void create_file(const fs::path &file, const std::string &content);
bool within(const fs::path &root, const fs::path &path);
bool exists_any(const fs::path &path);
fs::path relative_cmake_source(const fs::path &source, const fs::path &requested);
bool header_extension(const fs::path &path);
void copy_checkout(const fs::path &source, const fs::path &staged, const Strings &excluded_paths,
                   fs::path *versioned_macos_bundle = nullptr);

std::map<fs::path, fs::path> checked_macos_framework_aliases(const fs::path &framework);

std::set<fs::path> localized_strings_directories(const fs::path &root);

struct GeneratedHeaderStage {
    std::set<fs::path> build_inputs, destinations;
};
struct PrebuiltHeaderPlan {
    std::map<std::string, std::set<fs::path>> supplied;
    std::set<fs::path> pending_configured_headers, inferred_configured_headers;
};
PrebuiltHeaderPlan plan_prebuilt_headers(const fs::path &root, const Strings &prebuilt,
                                        const Strings &generated, bool infer_missing = false);
void verify_configured_prebuilt_headers(const fs::path &root, const PrebuiltHeaderPlan &plan,
                                        const GeneratedHeaderStage &staged);
GeneratedHeaderStage stage_generated_headers(const fs::path &root, const fs::path &build_root,
                                              const Strings &requested_paths);
fs::path stage_fetch_generated_headers(const fs::path &build_dir, const fs::path &source_dir,
                                         const Strings &filenames);
std::map<fs::path, fs::path> stage_generated_sources(const fs::path &root, const fs::path &build_root,
                                                   const Strings &requested_paths);
std::map<fs::path, fs::path> select_exports(const fs::path &root, const Strings &requested_paths);

bool archives_match(const fs::path &left, const fs::path &right);
void require_matching_staged_packages(const fs::path &left, const fs::path &right);
std::set<fs::path> matching_staged_xcframework_names(const fs::path &left, const fs::path &right);

} // namespace cmake2spm
