#include "conversion_internal.hpp"
#include "files.hpp"
#include "resources.hpp"
#include "xcframework.hpp"

#include <system_error>
#include <utility>
#if defined(__APPLE__)
#include <stdio.h>
#endif

namespace cmake2spm {

namespace {
void convert_staged(Options options, bool allow_existing_ios_bundle = true) {
    const auto source = fs::canonical(options.project);
    options.cmake_source = relative_cmake_source(source, options.cmake_source).generic_string();
    const auto requested = fs::absolute(options.stage_dir).lexically_normal();
    if (requested.filename().empty()) fail("Expected a named staging directory.");
    const auto staged = fs::canonical(requested.parent_path()) / requested.filename();
    if (within(source, staged) || exists_any(staged))
        fail("--stage-dir must be a new directory outside the input project.");
    if (!fs::create_directory(staged)) fail("Cannot reserve the staging directory.");
    try {
        fs::path versioned_macos_bundle;
        bool allow_versioned_macos = false;
#if defined(__APPLE__) && defined(__aarch64__)
        allow_versioned_macos = allow_existing_ios_bundle && options.auto_xcframework &&
                               !options.print_manifest && !options.target.empty() && !options.multiple_products;
#endif
        copy_checkout(source, staged, options.stage_excludes,
                      allow_versioned_macos ? &versioned_macos_bundle : nullptr);
        options.project = staged;
        detail::convert(options, allow_existing_ios_bundle, versioned_macos_bundle, source);
    } catch (...) {
        std::error_code ignored;
        fs::remove_all(staged, ignored);
        throw;
    }
}

void convert_dual_ios(Options options) {
#if defined(__APPLE__) && defined(__aarch64__)
    const auto requested = fs::absolute(options.stage_dir).lexically_normal();
    if (requested.filename().empty()) fail("Expected a named staging directory.");
    const auto parent = fs::canonical(requested.parent_path());
    const auto output = parent / requested.filename();
    const auto source = fs::canonical(options.project);
    if (within(source, output) || within(source, parent) || exists_any(output))
        fail("--stage-dir must be a new directory outside the input project.");
    const TempDirectory scratch(parent);
    options.ios_device_and_simulator = false;
    options.defines.insert(options.defines.end(), {"CMAKE_SYSTEM_NAME=iOS", "CMAKE_OSX_ARCHITECTURES=arm64"});
    const auto configure = [&](const char *sdk, const char *name) {
        auto next = options;
        next.stage_dir = scratch.path / name;
        next.defines.push_back(std::string("CMAKE_OSX_SYSROOT=") + sdk);
        convert_staged(next, false);
        return next.stage_dir;
    };
    const auto device = configure("iphoneos", "device");
    const auto simulator = configure("iphonesimulator", "simulator");
    require_matching_staged_packages(device, simulator);
    const auto only_bundle = [](const fs::path &package) {
        fs::path bundle;
        for (const auto &entry : fs::directory_iterator(package / "SwiftPMBinaryArtifacts")) {
            if (!bundle.empty() || entry.path().extension() != ".xcframework" ||
                entry.symlink_status().type() != fs::file_type::directory)
                fail("Expected exactly one XCFramework within each staged iOS package.");
            bundle = entry.path();
        }
        if (bundle.empty()) fail("No staged XCFramework for iOS packaging.");
        return bundle;
    };
    const auto native = only_bundle(device), simulated = only_bundle(simulator);
    const auto combined = scratch.path / native.filename();
    combine_single_slice_ios_xcframeworks(combined, native, simulated);
    // These paths belong to this invocation's scratch tree only.
    fs::remove_all(native);
    fs::rename(combined, native);
    if (renamex_np(device.c_str(), output.c_str(), RENAME_EXCL))
        os_error("publish staged iOS package without replacing an existing destination");
#else
    (void)options;
    fail("--ios-device-and-simulator requires Apple Silicon and Xcode.");
#endif
}

} // namespace

void generate(Options options) {
    if (!options.resource_dirs.empty()) {
        const auto files = expand_resource_directories(fs::canonical(options.project), options.resource_dirs);
        options.resources.insert(options.resources.end(), files.begin(), files.end());
    }
    if (options.ios_device_and_simulator) {
        convert_dual_ios(std::move(options));
    } else if (options.print_manifest) {
        const TempDirectory scratch;
        options.stage_dir = scratch.path / "source";
        convert_staged(std::move(options));
    } else if (!options.stage_dir.empty()) {
        convert_staged(std::move(options));
    } else {
        detail::convert(options);
    }
}

} // namespace cmake2spm
