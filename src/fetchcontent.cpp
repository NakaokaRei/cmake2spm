#include "fetchcontent.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <regex>

namespace cmake2spm {

std::optional<FetchContentSource> prepare_fetchcontent(const std::string &spec, const fs::path &root,
                                                      const fs::path &build, Strings &defines) {
    if (spec.empty()) return std::nullopt;
    const auto split = spec.find('=');
    const auto name = spec.substr(0, split);
    if (split == std::string::npos || !std::regex_match(name, std::regex("[A-Za-z][A-Za-z0-9_]*")))
        fail("Expected --fetchcontent-source NAME=DIR.");
    const fs::path relative = spec.substr(split + 1);
    if (relative.empty() || relative.is_absolute() ||
        std::any_of(relative.begin(), relative.end(), [](const fs::path &part) { return part == ".."; }))
        fail("--fetchcontent-source requires a relative, in-project source directory.");
    auto candidate = (root / relative).lexically_normal();
    if (!candidate.has_filename()) candidate = candidate.parent_path();
    const auto source = fs::weakly_canonical(candidate);
    if (source == root || source != candidate || !within(root, source)
        || !fs::is_directory(source) || !fs::is_regular_file(source / "CMakeLists.txt"))
        fail("--fetchcontent-source requires an existing source subdirectory in the staged project.");
    if (source.string().find(';') != std::string::npos || build.string().find(';') != std::string::npos)
        fail("--fetchcontent-source cannot use semicolons in CMake paths.");
    for (const auto &d : defines) {
        const auto start = d.find_first_not_of(" \t\r\n");
        if (start != std::string::npos && d.compare(start, 13, "FETCHCONTENT_") == 0)
            fail("--fetchcontent-source cannot be combined with -DFETCHCONTENT_ overrides.");
    }
    std::string upper = name, lower = name;
    for (auto &c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (auto &c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const auto base = build / "_deps";
    defines.push_back("FETCHCONTENT_SOURCE_DIR_" + upper + ":PATH=" + source.string());
    defines.push_back("FETCHCONTENT_BASE_DIR:PATH=" + base.string());
    defines.push_back("FETCHCONTENT_FULLY_DISCONNECTED:BOOL=ON");
    return FetchContentSource{source, base / (lower + "-build")};
}

} // namespace cmake2spm
