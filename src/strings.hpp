#pragma once

#include <string>
#include <vector>

namespace cmake2spm {

using Strings = std::vector<std::string>;

inline std::string join(const Strings &values) {
    std::string output;
    for (const auto &value : values) {
        if (!output.empty()) output += ", ";
        output += value;
    }
    return output;
}

} // namespace cmake2spm
