#pragma once

#include "public_headers.hpp"

namespace cmake2spm {

// Verify the ordinary local PUBLIC C/C++ subgraph before accepting its source
// headers in a graph with PRIVATE compiled FetchContent dependencies.
bool proven_fetched_graph_public_source_links(const std::string &root,
    const std::set<std::string> &published,
    const std::function<Json(const std::string &)> &read_target,
    const std::function<fs::path(const Json &)> &read_headers,
    const std::function<std::optional<fs::path>(const std::string &)> &read_fetched_root = {});

} // namespace cmake2spm
