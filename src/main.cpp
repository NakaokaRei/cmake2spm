#include "conversion.hpp"
#include "files.hpp"

#include <exception>
#include <iostream>
#include <regex>

namespace {
using cmake2spm::fail;
using cmake2spm::Options;
using cmake2spm::Strings;

const char *usage =
    "Usage: cmake2spm PROJECT TARGET (--headers DIR | --header FILE... | --export-header FILE...) "
    "[--cmake-source DIR] [--module-name NAME] [--link-library NAME[@linux|@macos] ...] "
    "[--stage-dir NEW_DIR --generated-header BUILD_HEADER[=STAGED_ALIAS] ...] "
    "[-DNAME=VALUE ...] [--omit-flag=FLAG ...]";

Options parse(int argc, char **argv) {
    Options o;
    Strings positional;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&] {
            const auto equal = arg.find('=');
            if (equal != std::string::npos) return arg.substr(equal + 1);
            if (++i >= argc) fail("Missing value for " + arg);
            return std::string(argv[i]);
        };
        const auto option = arg.substr(0, arg.find('='));
        if (option == "--headers") o.headers = value();
        else if (option == "--header") o.header.push_back(value());
        else if (option == "--export-header") o.exported_headers.push_back(value());
        else if (option == "--cmake-source") o.cmake_source = value();
        else if (option == "--module-name") o.module_name = value();
        else if (option == "--link-library") o.extra_libraries.push_back(value());
        else if (option == "--stage-dir") o.stage_dir = value();
        else if (option == "--generated-header") o.generated_headers.push_back(value());
        else if (option == "--omit-flag") o.omit.push_back(value());
        else if (arg == "-D") o.defines.push_back(value());
        else if (arg.rfind("-D", 0) == 0) o.defines.push_back(arg.substr(2));
        else if (!arg.empty() && arg[0] == '-') fail("Unknown option: " + arg);
        else positional.push_back(arg);
    }
    const int header_modes = !o.headers.empty() + !o.header.empty() + !o.exported_headers.empty();
    if (positional.size() != 2 || header_modes != 1) fail(usage);
    o.project = positional[0];
    o.target = positional[1];
    if (o.module_name.empty()) o.module_name = o.target;
    if (!std::regex_match(o.module_name, std::regex("[A-Za-z][A-Za-z0-9_]*")))
        fail("Set --module-name to a valid Swift module identifier.");
    for (const auto &d : o.defines)
        if (d.empty() || d.find('=') == std::string::npos) fail("Expected -DNAME=VALUE");
    if (!o.generated_headers.empty() && o.stage_dir.empty())
        fail("--generated-header requires --stage-dir to protect the original checkout.");
    if (!o.exported_headers.empty() && o.stage_dir.empty())
        fail("--export-header requires --stage-dir to protect the original checkout.");
    if (!o.stage_dir.empty() && std::filesystem::path(o.cmake_source).lexically_normal() != ".")
        fail("Staged mode currently requires CMakeLists.txt at the project root.");
    return o;
}
} // namespace

int main(int argc, char **argv) {
    if (argc == 2 && (std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h")) {
        std::cout << usage << '\n';
        return 0;
    }
    try {
        cmake2spm::generate(parse(argc, argv));
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "cmake2spm: " << error.what() << '\n';
        return 1;
    }
}
