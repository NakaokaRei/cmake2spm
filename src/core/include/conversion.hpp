#pragma once

#include "compile_settings.hpp"
#include "strings.hpp"

#include <filesystem>
#include <iosfwd>
#include <string>

namespace cmake2spm {

namespace fs = std::filesystem;

struct Options {
    bool list_targets = false;
    bool print_manifest = false;
    bool omit_standard_flags = false;
    bool executable = false;
    bool multiple_products = false;
    Strings product_targets;
    bool auto_headers = false;
    bool auto_configured_headers = false;
    bool narrow_target_path = false;
    bool auto_xcframework = false;
    bool ios_device_and_simulator = false;
    std::string artifact_triple, artifact_version;
    bool private_interfaces = false;
    bool forward_private_interfaces = false;
    bool public_interface_headers = false;
    bool export_dependency_headers = false;
    bool system_zlib = false;
    bool preserve_native_link_libraries = false;
    bool native_implicit_cxx_math = false; // Proven during the selected configure.
    bool probe_native_zlib = false; // Internal, set only for an eligible conversion.
    bool system_sqlite3 = false;
    bool auto_fetchcontent = false;
    bool treat_fetched_system_includes_as_normal = false;
    fs::path project, stage_dir, package_map;
    std::string target, module_name, headers, configuration, cmake_source = ".";
    std::string macos_minimum;
    CompileDefinitionEdits compile_definition_edits;
    Strings header, defines, omit, preserve_compiler_flags, extra_libraries, generated_headers, generated_sources, exported_headers, stage_excludes, target_excludes;
    Strings public_header_preludes;
    std::string module_header;
    bool auto_module_header = false;
    Strings fetchcontent_sources, fetch_generated_headers, prebuilt_headers, build_headers, build_header_utilities, resources, resource_dirs, configured_resources, resource_extensions;
};

void generate(Options options);
void list_targets(const Options &options, std::ostream &output);

} // namespace cmake2spm
