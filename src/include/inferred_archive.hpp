#pragma once

#include <filesystem>
#include <set>
#include <string>
#include <nlohmann/json.hpp>

namespace cmake2spm {
struct InferredArchive {
    std::filesystem::path archive, headers_root;
    std::set<std::filesystem::path> exported_headers;
    std::string module;
};

InferredArchive infer_private_archive(const std::filesystem::path &source,
                                      const nlohmann::json &consumer,
                                      const nlohmann::json &imported);
}
