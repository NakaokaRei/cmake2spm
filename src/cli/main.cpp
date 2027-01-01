#include "artifactbundle.hpp"
#include "conversion.hpp"
#include "files.hpp"
#include "xcframework.hpp"

#include <exception>
#include <iostream>
#include <regex>
#include <string_view>

namespace {
using cmake2spm::fail;
using cmake2spm::Options;
using cmake2spm::Strings;

const char *usage =
    "Usage: cmake2spm PROJECT TARGET (--auto-headers | --headers DIR | --header FILE... | --export-header FILE[=DEST]... | --executable) "
    "[--system-zlib | --system-sqlite3 | --package-map FILE | --auto-xcframework [--ios-device-and-simulator] | --auto-artifactbundle TRIPLE --artifact-version VERSION] [--auto-fetchcontent | --fetchcontent-source NAME=DIR ...] [--treat-fetched-system-includes-as-normal] [--cmake-source DIR] [--configuration NAME] [--module-name NAME] [--macos-minimum VERSION] [--link-library NAME[@linux|@macos] ...] [--preserve-native-link-libraries] "
    "[--stage-dir NEW_DIR --stage-exclude PATH ... --target-exclude DIR ... --narrow-target-path --generated-header BUILD_HEADER[=STAGED_ALIAS] ... | --auto-configured-headers --generated-source BUILD_SOURCE_FILE ...] "
    "[--private-interfaces | --public-interface-headers] [--forward-private-interfaces] [--export-dependency-headers] [--fetch-generated-header NAME ...] [--prebuilt-header UTILITY=HEADER ...] [--build-header UTILITY=BUILD_HEADER ... | --build-header-utility UTILITY ...] [--resource FILE ...] [--resource-dir DIR ...] [--resource-extension EXT ...] [--configured-resource BUILD_FILE ...] [-DNAME=VALUE ...] [--public-header-prelude HEADER ...] [--module-header FILE | --auto-module-header] [--omit-flag=FLAG ...] [--preserve-compiler-flag=FLAG ...] [--omit-standard-flags] [--omit-define NAME ...] [--define NAME=VALUE ...] [--print-manifest]\n"
    "       cmake2spm PROJECT [TARGET ...] [--stage-dir NEW_DIR | --print-manifest] [CMake options]\n"
    "       cmake2spm PROJECT --list-targets [--cmake-source DIR] [--configuration NAME] [--stage-exclude PATH ...] [-DNAME=VALUE ...]\n"
    "       cmake2spm xcframework --check|--create OUTPUT.xcframework SDK ARCHIVE.a HEADERS [...]\n"
    "       cmake2spm artifactbundle --create OUTPUT.artifactbundle TRIPLE ARCHIVE.a HEADERS VERSION [LICENSE]\n"
    "With --auto-xcframework and per-target resources or prebuilt headers, a single named target can infer public headers.\n"
    "FetchContent modes can be combined with binaryTarget mappings only; --system-zlib is incompatible.";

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
        if (arg == "--list-targets") o.list_targets = true;
        else if (arg == "--print-manifest") o.print_manifest = true;
        else if (arg == "--executable") o.executable = true;
        else if (arg == "--private-interfaces") o.private_interfaces = true;
        else if (arg == "--forward-private-interfaces") o.forward_private_interfaces = true;
        else if (arg == "--public-interface-headers") o.public_interface_headers = true;
        else if (arg == "--export-dependency-headers") o.export_dependency_headers = true;
        else if (arg == "--auto-headers") o.auto_headers = true;
        else if (arg == "--auto-configured-headers") o.auto_configured_headers = true;
        else if (arg == "--narrow-target-path") o.narrow_target_path = true;
        else if (arg == "--system-zlib") o.system_zlib = true;
        else if (arg == "--preserve-native-link-libraries") o.preserve_native_link_libraries = true;
        else if (arg == "--system-sqlite3") o.system_sqlite3 = true;
        else if (arg == "--auto-fetchcontent") o.auto_fetchcontent = true;
        else if (option == "--fetchcontent-source") {
            const auto spec = value();
            if (spec.empty()) fail("Expected --fetchcontent-source NAME=DIR.");
            o.fetchcontent_sources.push_back(spec);
        }
        else if (option == "--package-map") {
            if (!o.package_map.empty()) fail("Specify --package-map only once.");
            o.package_map = value();
            if (o.package_map.empty()) fail("Expected a nonempty --package-map path.");
        }
        else if (option == "--headers") o.headers = value();
        else if (option == "--header") o.header.push_back(value());
        else if (option == "--export-header") o.exported_headers.push_back(value());
        else if (arg == "--auto-module-header") o.auto_module_header = true;
        else if (option == "--module-header") {
            if (!o.module_header.empty()) fail("Specify --module-header only once.");
            o.module_header = value();
            if (o.module_header.empty()) fail("Expected --module-header FILE.");
        }
        else if (option == "--public-header-prelude") o.public_header_preludes.push_back(value());
        else if (option == "--resource") o.resources.push_back(value());
        else if (option == "--resource-dir") o.resource_dirs.push_back(value());
        else if (option == "--resource-extension") o.resource_extensions.push_back(value());
        else if (option == "--configured-resource") o.configured_resources.push_back(value());
        else if (option == "--cmake-source") o.cmake_source = value();
        else if (option == "--configuration") {
            if (!o.configuration.empty()) fail("Specify --configuration only once.");
            o.configuration = value();
            if (o.configuration.empty()) fail("Expected a nonempty --configuration name.");
        }
        else if (option == "--module-name") o.module_name = value();
        else if (option == "--macos-minimum") {
            if (!o.macos_minimum.empty()) fail("Specify --macos-minimum only once.");
            o.macos_minimum = value();
            if (!std::regex_match(o.macos_minimum, std::regex(R"([1-9][0-9]?\.[0-9]{1,2}(\.[0-9]{1,2})?)")))
                fail("Expected --macos-minimum MAJOR.MINOR[.PATCH].");
        }
        else if (option == "--link-library") o.extra_libraries.push_back(value());
        else if (arg == "--auto-xcframework") o.auto_xcframework = true;
        else if (arg == "--ios-device-and-simulator") o.ios_device_and_simulator = true;
        else if (option == "--auto-artifactbundle") {
            if (!o.artifact_triple.empty()) fail("Specify --auto-artifactbundle only once.");
            o.artifact_triple = value();
            if (o.artifact_triple != "x86_64-unknown-linux-gnu" && o.artifact_triple != "aarch64-unknown-linux-gnu")
                fail("Expected a supported GNU/Linux triple for --auto-artifactbundle.");
        }
        else if (option == "--artifact-version") {
            if (!o.artifact_version.empty()) fail("Specify --artifact-version only once.");
            o.artifact_version = value();
            if (!std::regex_match(o.artifact_version, std::regex(R"((0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*))")))
                fail("Expected --artifact-version MAJOR.MINOR.PATCH.");
        }
        else if (option == "--stage-dir") o.stage_dir = value();
        else if (option == "--stage-exclude") o.stage_excludes.push_back(value());
        else if (option == "--target-exclude") o.target_excludes.push_back(value());
        else if (option == "--generated-header") o.generated_headers.push_back(value());
        else if (option == "--generated-source") o.generated_sources.push_back(value());
        else if (option == "--prebuilt-header") o.prebuilt_headers.push_back(value());
        else if (option == "--build-header") o.build_headers.push_back(value());
        else if (option == "--build-header-utility") o.build_header_utilities.push_back(value());
        else if (option == "--fetch-generated-header") o.fetch_generated_headers.push_back(value());
        else if (option == "--omit-flag") o.omit.push_back(value());
        else if (option == "--preserve-compiler-flag") o.preserve_compiler_flags.push_back(value());
        else if (arg == "--omit-standard-flags") o.omit_standard_flags = true;
        else if (arg == "--treat-fetched-system-includes-as-normal") o.treat_fetched_system_includes_as_normal = true;
        else if (option == "--omit-define" || option == "--define") {
            const auto spec = value();
            const auto equal = spec.find('=');
            const bool replace = option == "--define";
            const auto name = spec.substr(0, equal);
            static const std::regex identifier("[A-Za-z_][A-Za-z0-9_]*");
            if (!std::regex_match(name, identifier) || replace != (equal != std::string::npos) ||
                (replace && equal + 1 == spec.size()))
                fail(replace ? "Expected --define NAME=VALUE." : "Expected --omit-define NAME.");
            const auto replacement = replace ? std::optional(spec.substr(equal + 1)) : std::nullopt;
            if (!o.compile_definition_edits.emplace(name, replacement).second)
                fail("Multiple compile definition edits for macro: " + name);
        }
        else if (arg == "-D") o.defines.push_back(value());
        else if (arg.rfind("-D", 0) == 0) o.defines.push_back(arg.substr(2));
        else if (!arg.empty() && arg[0] == '-') fail("Unknown option: " + arg);
        else positional.push_back(arg);
    }
    if (o.auto_module_header && !o.module_header.empty())
        fail("--auto-module-header and --module-header are mutually exclusive.");
    if (o.auto_module_header && o.headers.empty() && o.header.empty() && o.exported_headers.empty())
        o.auto_headers = true;
    const bool infer_module_product = o.auto_module_header && positional.size() == 1;
    if ((o.auto_module_header || !o.module_header.empty()) &&
        (o.list_targets || o.executable || (!infer_module_product && positional.size() != 2) ||
         (infer_module_product && !o.headers.empty()) ||
         (o.stage_dir.empty() && !o.print_manifest) ||
         (o.headers.empty() && !o.auto_headers) || !o.header.empty() ||
         !o.exported_headers.empty() || !o.public_header_preludes.empty() ||
         o.narrow_target_path || o.export_dependency_headers || o.private_interfaces ||
         o.public_interface_headers || o.forward_private_interfaces || !o.package_map.empty() ||
         o.auto_fetchcontent || !o.fetchcontent_sources.empty() || o.auto_xcframework ||
         !o.artifact_triple.empty() || o.auto_configured_headers || !o.generated_headers.empty() ||
         !o.generated_sources.empty() || !o.prebuilt_headers.empty() || !o.build_headers.empty() ||
         !o.build_header_utilities.empty() || !o.resources.empty() || !o.resource_dirs.empty() ||
         !o.configured_resources.empty()))
        fail("Module entry header options require one staged or preview standalone static C library with a public header directory.");
    if (!o.public_header_preludes.empty() &&
        (o.list_targets || o.executable || (o.stage_dir.empty() && !o.print_manifest) ||
         !o.headers.empty() || !o.header.empty() || o.narrow_target_path || o.export_dependency_headers ||
         o.private_interfaces || o.public_interface_headers || o.forward_private_interfaces ||
         !o.package_map.empty() || o.auto_fetchcontent || !o.fetchcontent_sources.empty() ||
         o.auto_xcframework || !o.artifact_triple.empty()))
        fail("--public-header-prelude requires a staged or preview local static C library with exact exported headers.");
    if (o.auto_configured_headers) {
        if (o.list_targets || o.executable || positional.size() != 2 || (o.stage_dir.empty() && !o.print_manifest) ||
            o.auto_fetchcontent || !o.fetchcontent_sources.empty() || o.auto_xcframework || !o.artifact_triple.empty() ||
            !o.package_map.empty() || o.system_zlib || o.system_sqlite3 || o.private_interfaces || o.public_interface_headers ||
            o.forward_private_interfaces || o.export_dependency_headers || o.narrow_target_path ||
            !o.generated_headers.empty() || !o.generated_sources.empty() || !o.prebuilt_headers.empty() ||
            !o.build_headers.empty() || !o.build_header_utilities.empty() || !o.fetch_generated_headers.empty() ||
            !o.resources.empty() || !o.resource_dirs.empty() || !o.configured_resources.empty())
            fail("--auto-configured-headers requires one staged standalone static source library.");
        if (o.headers.empty() && o.header.empty() && o.exported_headers.empty()) o.auto_headers = true;
    }
    if (!o.build_headers.empty() || !o.build_header_utilities.empty()) {
        if (o.list_targets || o.executable || positional.size() != 2 ||
            (o.stage_dir.empty() && !o.print_manifest) || o.auto_headers ||
            (o.headers.empty() && o.header.empty() && o.exported_headers.empty()) ||
            o.auto_fetchcontent || !o.fetchcontent_sources.empty() || o.auto_xcframework ||
            !o.artifact_triple.empty() || !o.package_map.empty() ||
            o.private_interfaces || o.public_interface_headers || o.forward_private_interfaces ||
            o.export_dependency_headers || o.narrow_target_path || o.system_sqlite3 || !o.generated_headers.empty() ||
            !o.generated_sources.empty() || !o.prebuilt_headers.empty() || !o.fetch_generated_headers.empty() ||
            !o.resources.empty() || !o.resource_dirs.empty() || !o.configured_resources.empty())
            fail("--build-header requires one explicitly selected staged static source library and cannot be combined with other generated-input, dependency-mapping or resource modes.");
        if (!o.build_headers.empty() && !o.build_header_utilities.empty())
            fail("--build-header and --build-header-utility are mutually exclusive.");
        for (const auto &utility : o.build_header_utilities)
            if (!std::regex_match(utility, std::regex("[A-Za-z0-9_][A-Za-z0-9_.+-]*")))
                fail("Expected --build-header-utility UTILITY.");
        for (const auto &spec : o.build_headers) {
            const auto equal = spec.find('=');
            const auto utility = spec.substr(0, equal);
            const cmake2spm::fs::path path = equal == std::string::npos ? "" : spec.substr(equal + 1);
            if (equal == std::string::npos || !std::regex_match(utility, std::regex("[A-Za-z0-9_][A-Za-z0-9_.+-]*")) ||
                path.empty() || path.has_root_path() || path != path.lexically_normal() ||
                *path.begin() == ".." || path.generic_string().find('=') != std::string::npos || !cmake2spm::header_extension(path))
                fail("Expected --build-header UTILITY=BUILD_HEADER.");
            o.generated_headers.push_back(path.generic_string());
            o.prebuilt_headers.push_back(spec);
        }
    }
    const bool has_local_resources = !o.resources.empty() || !o.resource_dirs.empty();
    // Per-target staging options need a single-library conversion even
    // when the public include directory is inferred rather than supplied.
    if (o.auto_xcframework && !o.ios_device_and_simulator && !o.executable &&
        positional.size() == 2 &&
        (has_local_resources || !o.configured_resources.empty() || !o.prebuilt_headers.empty()) &&
        o.headers.empty() && o.header.empty() && o.exported_headers.empty())
        o.auto_headers = true;
    if (!o.preserve_compiler_flags.empty()) {
        auto flags = o.preserve_compiler_flags;
        cmake2spm::consume_preserved_compiler_flags(flags, o.preserve_compiler_flags, o.omit);
    }
    if (!o.preserve_compiler_flags.empty() &&
        (o.list_targets || o.executable || (!infer_module_product && positional.size() != 2) ||
         (o.headers.empty() && o.exported_headers.empty() && !o.auto_headers) ||
         (o.stage_dir.empty() && !o.print_manifest) ||
         !o.package_map.empty() || o.auto_fetchcontent || !o.fetchcontent_sources.empty() ||
         o.auto_xcframework || !o.artifact_triple.empty() || o.private_interfaces ||
         o.public_interface_headers || o.export_dependency_headers || o.forward_private_interfaces ||
         o.narrow_target_path || !o.build_headers.empty() || !o.build_header_utilities.empty()))
        fail("--preserve-compiler-flag requires one staged or preview static source library, selected explicitly or inferred with --auto-module-header.");
    const int header_modes = o.auto_headers + !o.headers.empty() + !o.header.empty() + !o.exported_headers.empty();
    for (const auto &d : o.defines)
        if (d.empty() || d.find('=') == std::string::npos) fail("Expected -DNAME=VALUE");
    if (!o.resource_extensions.empty() && !has_local_resources && o.configured_resources.empty())
        fail("--resource-extension requires --resource, --resource-dir or --configured-resource.");
    if (o.treat_fetched_system_includes_as_normal &&
        (o.list_targets || o.executable || o.auto_xcframework || !o.artifact_triple.empty() ||
         o.narrow_target_path || o.export_dependency_headers || !o.package_map.empty() ||
         (o.stage_dir.empty() && !o.print_manifest)))
        fail("--treat-fetched-system-includes-as-normal requires staged or preview source-library conversion.");
    if (!o.target_excludes.empty() && (o.list_targets || (o.stage_dir.empty() && !o.print_manifest)))
        fail("--target-exclude requires staged conversion or --print-manifest.");
    if (o.narrow_target_path && (o.list_targets || o.executable ||
        (o.stage_dir.empty() && !o.print_manifest) || !o.header.empty() || !o.exported_headers.empty()))
        fail("--narrow-target-path requires staged conversion or preview of local static libraries with public include directories.");
    const bool auto_artifact = !o.artifact_triple.empty();
    if (o.preserve_native_link_libraries &&
        (o.list_targets || o.executable || o.auto_xcframework || auto_artifact ||
         !o.package_map.empty() || (o.stage_dir.empty() && !o.print_manifest)))
        fail("--preserve-native-link-libraries requires staged or preview static source library conversion.");

    if (o.ios_device_and_simulator) {
        if (!o.auto_xcframework || o.stage_dir.empty() || o.print_manifest || !o.macos_minimum.empty())
            fail("--ios-device-and-simulator requires --auto-xcframework and --stage-dir without preview or macOS options.");
        for (const auto &define : o.defines) {
            const auto key = define.substr(0, define.find_first_of("=:"));
            if (key == "CMAKE_SYSTEM_NAME" || key == "CMAKE_OSX_SYSROOT" || key == "CMAKE_OSX_ARCHITECTURES")
                fail("--ios-device-and-simulator sets " + key + " automatically.");
        }
    }
    if (auto_artifact != !o.artifact_version.empty())
        fail("--auto-artifactbundle and --artifact-version must be specified together.");
    if (auto_artifact && (o.auto_xcframework || !o.macos_minimum.empty()))
        fail("--auto-artifactbundle cannot be combined with Apple packaging options.");
#if !defined(__linux__)
    if (auto_artifact) fail("--auto-artifactbundle requires Linux.");
#endif
    // With inferred headers, product discovery may reuse a single existing
    // iOS XCFramework or package independent imported archives. Native Linux
    // binary products may also infer headers.
    const bool auto_artifact_products = auto_artifact && !positional.empty() && header_modes == 0;
    const bool auto_existing_products = o.auto_xcframework && !positional.empty() && header_modes == 0;
    if ((o.auto_xcframework || auto_artifact) &&
        ((!auto_existing_products && !auto_artifact_products && (positional.size() != 2 || header_modes != 1)) ||
         ((auto_artifact_products || (auto_existing_products && o.ios_device_and_simulator)) &&
          (o.narrow_target_path || o.export_dependency_headers)) ||
         o.list_targets || o.executable ||
         (o.stage_dir.empty() && !o.print_manifest) || !o.package_map.empty() ||
         o.auto_fetchcontent || !o.fetchcontent_sources.empty() || o.private_interfaces ||
         o.public_interface_headers ||
         ((o.export_dependency_headers || o.forward_private_interfaces) &&
          (auto_artifact || o.ios_device_and_simulator)) ||
         o.system_zlib || o.system_sqlite3 || !o.extra_libraries.empty() ||
         !o.generated_sources.empty() ||
         (!o.generated_headers.empty() && (auto_artifact || o.ios_device_and_simulator)) ||
         ((!o.prebuilt_headers.empty() || has_local_resources || !o.configured_resources.empty()) &&
          (auto_artifact || o.ios_device_and_simulator))))
        fail(std::string(auto_artifact ? "--auto-artifactbundle" : "--auto-xcframework") +
             " requires one staged local static library without other mapping modes.");
    if (o.list_targets) {
        if (positional.size() != 1 || header_modes != 0 || o.executable || o.private_interfaces || o.public_interface_headers || o.export_dependency_headers || o.forward_private_interfaces || o.print_manifest || !o.module_name.empty() || !o.macos_minimum.empty() ||
            !o.extra_libraries.empty() || o.system_zlib || o.system_sqlite3 || !o.package_map.empty() || !o.stage_dir.empty() ||
            o.auto_fetchcontent || !o.fetchcontent_sources.empty() ||
            !o.generated_headers.empty() || !o.generated_sources.empty() || !o.fetch_generated_headers.empty() || !o.prebuilt_headers.empty() || has_local_resources || !o.configured_resources.empty() || !o.omit.empty() || o.omit_standard_flags || !o.compile_definition_edits.empty())
            fail("--list-targets accepts only PROJECT, --cmake-source, --configuration, --stage-exclude and -D options.");
        o.project = positional[0];
        return o;
    }
    if (!positional.empty() && (positional.size() != 2 || (!o.executable && header_modes == 0))) {
        // PUBLIC dependency export can discover all products as well as accept
        // explicitly selected products. Graph validation still rejects unsupported
        // product types or a PRIVATE dependency that would become public.
        const bool source_public_products = o.export_dependency_headers && o.narrow_target_path &&
            !o.auto_xcframework && !auto_artifact;
        if ((header_modes && !o.auto_headers) || o.executable || !o.module_name.empty() ||
            o.private_interfaces || o.public_interface_headers || (o.export_dependency_headers && !source_public_products) ||
            o.forward_private_interfaces || o.system_zlib || o.system_sqlite3 ||
            !o.package_map.empty() || !o.extra_libraries.empty() ||
            !o.fetch_generated_headers.empty() ||
            !o.generated_headers.empty() || !o.generated_sources.empty() || !o.prebuilt_headers.empty() ||
            has_local_resources || !o.configured_resources.empty() || !o.compile_definition_edits.empty())
            fail("Multiple-product conversion infers each library's headers. Use single-target mode for target-specific options.");
        if (o.auto_fetchcontent && !o.fetchcontent_sources.empty())
            fail("--auto-fetchcontent and --fetchcontent-source are mutually exclusive.");
        if ((o.auto_fetchcontent || !o.fetchcontent_sources.empty()) &&
            (o.narrow_target_path || o.export_dependency_headers || o.auto_xcframework || auto_artifact ||
             (o.stage_dir.empty() && !o.print_manifest)))
            fail("Multiple-product FetchContent conversion requires staged or preview conversion without alternative layout or binary mapping options.");
        if (o.print_manifest && !o.stage_dir.empty())
            fail("--print-manifest uses a disposable copy; do not combine it with --stage-dir.");
        if (!o.stage_excludes.empty() && o.stage_dir.empty() && !o.print_manifest)
            fail("--stage-exclude requires --stage-dir, --print-manifest or --list-targets.");
        o.project = positional.front();
        o.product_targets.assign(positional.begin() + 1, positional.end());
        o.multiple_products = true;
        o.auto_headers = true;
        return o;
    }
    if (o.treat_fetched_system_includes_as_normal)
        fail("--treat-fetched-system-includes-as-normal requires inferred product headers.");
    if (o.export_dependency_headers &&
        (o.executable || o.public_interface_headers || o.system_zlib || o.system_sqlite3 ||
         o.auto_fetchcontent || !o.fetchcontent_sources.empty() ||
         !o.extra_libraries.empty() || !o.generated_sources.empty() ||
         (!o.generated_headers.empty() && !o.auto_xcframework) ||
         (!o.prebuilt_headers.empty() && !o.auto_xcframework) ||
         ((has_local_resources || !o.configured_resources.empty()) && !o.auto_xcframework) ||
         (o.headers.empty() && !o.auto_headers) || (o.stage_dir.empty() && !o.print_manifest)))
        fail("--export-dependency-headers requires a staged local static library with --headers or --auto-headers.");
    if (o.forward_private_interfaces &&
        (o.executable || o.public_interface_headers || o.system_zlib || o.system_sqlite3 ||
         o.auto_fetchcontent || !o.fetchcontent_sources.empty() ||
         !o.generated_sources.empty() || (!o.generated_headers.empty() && !o.auto_xcframework) ||
         (!o.prebuilt_headers.empty() && !o.auto_xcframework) ||
         ((has_local_resources || !o.configured_resources.empty()) && !o.auto_xcframework) ||
         !o.extra_libraries.empty()))
        fail("--forward-private-interfaces requires local static libraries and supports only local source links or binaryTarget mappings.");
    const bool fetch_header_executable =
        o.executable && o.private_interfaces && (o.auto_fetchcontent || !o.fetchcontent_sources.empty());
    if (o.private_interfaces && ((o.executable && !fetch_header_executable) || o.system_zlib || !o.extra_libraries.empty()))
        fail("--private-interfaces requires a supported local library or FetchContent executable.");
    if (o.public_interface_headers &&
        (o.private_interfaces || o.executable || o.system_zlib || !o.package_map.empty() ||
         o.auto_fetchcontent || !o.fetchcontent_sources.empty() || !o.extra_libraries.empty() ||
         o.exported_headers.empty() || (!o.print_manifest && o.stage_dir.empty()) ||
         !o.generated_headers.empty() || !o.generated_sources.empty() || !o.prebuilt_headers.empty() ||
         !o.omit.empty()))
        fail("--public-interface-headers requires explicit --export-header entries for a staged local C or C++ library.");
    if (!o.prebuilt_headers.empty() && (o.executable || (o.stage_dir.empty() && !o.print_manifest)))
        fail("--prebuilt-header requires a library and --stage-dir or --print-manifest.");
    if ((has_local_resources || !o.configured_resources.empty()) &&
        (o.executable || (o.stage_dir.empty() && !o.print_manifest) ||
         o.system_zlib || !o.generated_sources.empty()))
        fail(std::string(!has_local_resources ? "--configured-resource" : "--resource") +
             " requires a staged local source library without external dependencies or generated C/C++ sources.");
    if ((o.auto_fetchcontent || !o.fetchcontent_sources.empty()) &&
        (!o.configured_resources.empty() || (has_local_resources && !o.package_map.empty())))
        fail("FetchContent resources must be existing project files and cannot be combined with --package-map.");
    if (o.executable && header_modes != 0)
        fail("--executable does not accept public header options.");
    if (o.executable && o.system_zlib) fail("--system-zlib requires a static library.");
    if (o.system_sqlite3 && (o.list_targets || o.executable || o.system_zlib ||
        !o.package_map.empty() || o.auto_fetchcontent || !o.fetchcontent_sources.empty() ||
        o.private_interfaces || o.public_interface_headers || o.auto_headers ||
        !o.extra_libraries.empty() || !o.generated_headers.empty() || !o.generated_sources.empty() ||
        !o.prebuilt_headers.empty() || !o.fetch_generated_headers.empty() ||
        !o.configured_resources.empty()))
        fail("--system-sqlite3 requires a standalone static C library with explicit headers.");
    if (!o.package_map.empty() && (o.executable || o.system_zlib))
        fail("--package-map requires a static library and cannot be combined with --system-zlib.");
    if (o.auto_fetchcontent && !o.fetchcontent_sources.empty())
        fail("--auto-fetchcontent and --fetchcontent-source are mutually exclusive.");
    if (!o.fetch_generated_headers.empty() && !o.auto_fetchcontent && o.fetchcontent_sources.empty())
        fail("--fetch-generated-header requires a FetchContent source mode.");
    if (o.auto_fetchcontent || !o.fetchcontent_sources.empty()) {
        const std::string mode = o.auto_fetchcontent ? "--auto-fetchcontent" : "--fetchcontent-source";
        if ((o.executable && !fetch_header_executable) || o.system_zlib || !o.generated_sources.empty() ||
            !o.generated_headers.empty() || (fetch_header_executable && !o.fetch_generated_headers.empty()))
            fail(mode + " requires a static source library without --system-zlib or other generated-input modes.");
        if (o.stage_dir.empty() && !o.print_manifest)
            fail(mode + " requires --stage-dir or --print-manifest.");
    }
    if (o.executable && !o.extra_libraries.empty())
        fail("--executable does not accept extra linker libraries.");
    if (positional.size() != 2 || (!o.executable && header_modes != 1)) fail(usage);
    o.project = positional[0];
    o.target = positional[1];
    if (o.module_name.empty()) o.module_name = o.target;
    if (!std::regex_match(o.module_name, std::regex("[A-Za-z][A-Za-z0-9_]*")))
        fail("Set --module-name to a valid Swift module identifier.");
    if (o.print_manifest && !o.stage_dir.empty())
        fail("--print-manifest uses a disposable copy; do not combine it with --stage-dir.");
    if (o.stage_dir.empty() && !o.print_manifest) {
        if (!o.stage_excludes.empty())
            fail("--stage-exclude requires --stage-dir, --print-manifest or --list-targets.");
        if (!o.generated_sources.empty())
            fail("--generated-source requires --stage-dir or --print-manifest.");
        if (!o.generated_headers.empty())
            fail("--generated-header requires --stage-dir or --print-manifest.");
        if (!o.exported_headers.empty())
            fail("--export-header requires --stage-dir or --print-manifest.");
    }
    return o;
}
} // namespace

int main(int argc, char **argv) {
    if (argc == 2 && (std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h")) {
        std::cout << usage << '\n';
        return 0;
    }
    try {
        if (argc > 2 && std::string_view(argv[1]) == "artifactbundle")
            return cmake2spm::run_artifactbundle_command(argc - 1, argv + 1);
        if (argc > 2 && std::string(argv[1]) == "xcframework") {
            const std::string option = argv[2];
            if (option == "--create" || option == "--check" || option == "--help")
                return cmake2spm::run_xcframework_command(argc - 1, argv + 1);
        }
        const auto options = parse(argc, argv);
        if (options.list_targets) cmake2spm::list_targets(options, std::cout);
        else cmake2spm::generate(options);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "cmake2spm: " << error.what() << '\n';
        return 1;
    }
}
