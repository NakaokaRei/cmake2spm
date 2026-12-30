#include "target_exclusions.hpp"
#include "files.hpp"
#include "manifest.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

namespace cmake2spm {

fs::path portable_target_path(const fs::path &path) {
    auto key = path.lexically_normal().generic_string();
    std::transform(key.begin(), key.end(), key.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return fs::path(key);
}

TargetExclusions::TargetExclusions(const fs::path &root, const Strings &requested, bool staged_output,
                                   bool automatic_localization)
    : root(root), collect_protected_paths(staged_output || automatic_localization) {
    for (const auto &entry : requested) {
        const fs::path path(entry);
        const auto full = root / path;
        if (path.empty() || path.is_absolute() || path.has_root_path() || path != path.lexically_normal() ||
            path == "." || path.filename().empty() || !within(root, full) ||
            full != fs::weakly_canonical(full) || !fs::is_directory(full))
            fail("--target-exclude requires an existing project-relative directory: " + entry);
        (void)swift(path.generic_string());
        protect(full, "target exclusion");
        target_excludes.push_back(path.generic_string());
        folded_target_excludes.push_back(portable_target_path(path));
    }
}

void TargetExclusions::protect(const fs::path &path, const char *kind) {
    if ((!collect_protected_paths && folded_target_excludes.empty()) || path.empty() || !within(root, path)) return;
    const auto relative = portable_target_path(path.lexically_relative(root));
    if (collect_protected_paths && std::string_view(kind) != "target exclusion")
        exclusion_protected_paths.insert(relative);
    for (std::size_t i = 0; i < folded_target_excludes.size(); ++i) {
        const auto &excluded = folded_target_excludes[i];
        if (within(excluded, relative) || (std::string_view(kind) != "compiled source" && within(relative, excluded)))
            fail("--target-exclude overlaps a " + std::string(kind) + ": " + target_excludes[i]);
    }
}

bool TargetExclusions::overlaps(const fs::path &relative_path) const {
    const auto key = portable_target_path(relative_path);
    const auto overlaps_key = [&](const auto &input) { return within(input, key) || within(key, input); };
    return std::any_of(folded_target_excludes.begin(), folded_target_excludes.end(), overlaps_key) ||
           std::any_of(exclusion_protected_paths.begin(), exclusion_protected_paths.end(), overlaps_key);
}

bool TargetExclusions::infer_localized_strings(const fs::path &relative_path) {
    if (!collect_protected_paths || relative_path.empty() || relative_path.is_absolute() ||
        relative_path != relative_path.lexically_normal() || relative_path.extension() != ".lproj" ||
        overlaps(relative_path)) return false;
    const auto full = root / relative_path;
    if (!within(root, full) || full != fs::weakly_canonical(full) ||
        !fs::is_directory(fs::symlink_status(full))) return false;
    // Only an otherwise unused directory of ordinary strings is inferred.
    // A mixed directory could contain other meaningful CMake inputs.
    std::error_code error;
    fs::directory_iterator it(full, error), end;
    bool found = false;
    for (; !error && it != end; it.increment(error)) {
        const auto &path = it->path();
        if (path.extension() != ".strings" || path.filename().string().front() == '.' ||
            it->symlink_status(error).type() != fs::file_type::regular || error)
            return false;
        found = true;
    }
    if (error || !found) return false;
    try { (void)swift(relative_path.generic_string()); }
    catch (const std::exception &) { return false; }
    target_excludes.push_back(relative_path.generic_string());
    folded_target_excludes.push_back(portable_target_path(relative_path));
    return true;
}

} // namespace cmake2spm
