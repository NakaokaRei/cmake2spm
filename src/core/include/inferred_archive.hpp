#pragma once

#include <filesystem>
#include <set>
#include <map>
#include <vector>
#include <string>
#include <nlohmann/json.hpp>

namespace cmake2spm {
struct InferredArchive {
    std::filesystem::path archive, headers_root;
    std::set<std::filesystem::path> exported_headers;
    std::string module, generated_modulemap;
    bool directory_headers = false;
};

using InferredArchives = std::map<std::string, InferredArchive>;

// UNKNOWN IMPORTED targets do not report artifacts through the File API.
// Prove a single canonical archive from expanded property writes in the
// ordinary CMake configure, without injecting a project hook.
nlohmann::json resolve_unknown_archive(const nlohmann::json &target,
                                       const std::filesystem::path &build,
                                       const std::string &configuration);


InferredArchive infer_private_archive(const std::filesystem::path &source,
                                      const nlohmann::json &consumer,
                                      const nlohmann::json &imported);
InferredArchives infer_private_archives(const std::filesystem::path &source,
                                        const nlohmann::json &consumer,
                                        const std::vector<nlohmann::json> &imports,
                                        const std::string &consumer_module);
}
