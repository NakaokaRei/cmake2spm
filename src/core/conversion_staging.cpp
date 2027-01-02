#include "conversion_internal.hpp"
#include "files.hpp"
#include "resources.hpp"
#include "xcframework.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <system_error>
#include <utility>
#if defined(__APPLE__)
#include <stdio.h>
#elif defined(__linux__)
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace cmake2spm {

namespace {
// Publish only a complete directory, without replacing a competing file,
// directory or symlink. There is deliberately no check-then-rename fallback.
void publish_directory(const fs::path &pending, const fs::path &output) {
#if defined(__APPLE__)
    if (renamex_np(pending.c_str(), output.c_str(), RENAME_EXCL))
        os_error("publish staged package without replacing an existing destination");
#elif defined(__linux__)
    if (syscall(SYS_renameat2, AT_FDCWD, pending.c_str(), AT_FDCWD, output.c_str(), RENAME_NOREPLACE))
        os_error("publish staged package without replacing an existing destination");
#else
    (void)pending;
    (void)output;
    fail("Atomic staged publication requires macOS or Linux.");
#endif
}

// A configure/build utility can write files containing the temporary
// source location. Moving them would silently leave a dangling path. A
// bounded streaming search covers text and binary generated files, as well
// as copied files modified by a configure script, without following symlinks.
void reject_temporary_path_references(const fs::path &package, const fs::path &scratch) {
    const auto prefix = scratch.string();
    std::array<char, 64 * 1024> bytes{};
    for (const auto &entry : fs::recursive_directory_iterator(package)) {
        const auto status = entry.symlink_status();
        if (fs::is_symlink(status)) {
            const auto target = fs::read_symlink(entry.path());
            if (target.is_absolute() || !fs::exists(entry.path()) ||
                !within(package, fs::canonical(entry.path())))
                fail("Staged package contains a nonportable symlink: " +
                     entry.path().lexically_relative(package).generic_string());
            continue;
        }
        if (fs::is_directory(status)) continue;
        if (!fs::is_regular_file(status))
            fail("Staged package contains a special file: " +
                 entry.path().lexically_relative(package).generic_string());
        std::ifstream file(entry.path(), std::ios::binary);
        if (!file) fail("Cannot verify staged package file: " +
                        entry.path().lexically_relative(package).generic_string());
        std::string overlap;
        while (file) {
            file.read(bytes.data(), bytes.size());
            overlap.append(bytes.data(), static_cast<std::size_t>(file.gcount()));
            if (overlap.find(prefix) != std::string::npos)
                fail("Staged package contains a temporary path: " +
                     entry.path().lexically_relative(package).generic_string());
            const auto keep = std::min(overlap.size(), prefix.size() - 1);
            overlap.erase(0, overlap.size() - keep);
        }
        if (file.bad() || !file.eof())
            fail("Cannot verify staged package file: " +
                 entry.path().lexically_relative(package).generic_string());
    }
}

void convert_staged(Options options, bool allow_existing_ios_bundle = true) {
    const auto source = fs::canonical(options.project);
    options.cmake_source = relative_cmake_source(source, options.cmake_source).generic_string();
    const auto requested = fs::absolute(options.stage_dir).lexically_normal();
    if (requested.filename().empty()) fail("Expected a named staging directory.");
    const auto output = fs::canonical(requested.parent_path()) / requested.filename();
    if (within(source, output) || exists_any(output))
        fail("--stage-dir must be a new directory outside the input project.");

    // Keep the final package basename while enclosing the entire conversion in
    // a private sibling scratch directory on the destination filesystem.
    const TempDirectory scratch(output.parent_path());
    const auto staged = scratch.path / output.filename();
    if (!fs::create_directory(staged)) fail("Cannot reserve the staging directory.");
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
    if (!options.print_manifest) {
        reject_temporary_path_references(staged, scratch.path);
        publish_directory(staged, output);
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
    const auto names = matching_staged_xcframework_names(device, simulator);
    const auto combined = scratch.path / "combined";
    fs::create_directory(combined);
    // Validate and create all paired bundles before replacing any slice in
    // the unpublished scratch package. A failure cannot expose a partial
    // result at the requested output path.
    for (const auto &name : names)
        combine_single_slice_ios_xcframeworks(combined / name,
            device / "SwiftPMBinaryArtifacts" / name, simulator / "SwiftPMBinaryArtifacts" / name);
    for (const auto &name : names) {
        const auto native = device / "SwiftPMBinaryArtifacts" / name;
        fs::remove_all(native);
        fs::rename(combined / name, native);
    }
    reject_temporary_path_references(device, scratch.path);
    publish_directory(device, output);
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
