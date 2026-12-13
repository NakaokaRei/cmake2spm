#pragma once

#include "strings.hpp"

#include <filesystem>
#include <string>

namespace cmake2spm {

namespace fs = std::filesystem;

struct Options {
    fs::path project, stage_dir;
    std::string target, module_name, headers, cmake_source = ".";
    Strings header, defines, omit, extra_libraries, generated_headers, exported_headers;
};

void generate(Options options);

} // namespace cmake2spm
