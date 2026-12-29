#include "cmake.hpp"
#include "files.hpp"
#include "package_map.hpp"

#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace cmake2spm;

namespace {

void check(bool condition, const char *reason) {
    if (!condition) throw std::runtime_error(reason);
}

PackageMappings parse(const std::string &json) {
    const TempDirectory temp;
    const auto file = temp.path / "map.json";
    create_file(file, json);
    return read_package_map(file);
}

void rejects(const std::string &json, std::string_view diagnostic) {
    try {
        parse(json);
    } catch (const std::runtime_error &error) {
        check(std::string_view(error.what()).find(diagnostic) != std::string_view::npos, error.what());
        return;
    }
    throw std::runtime_error("an invalid package map was accepted");
}

void git_package() {
    const auto empty = read_package_map({});
    check(!empty.package && empty.binaries.empty(), "an omitted map must be empty");
    const auto mappings = parse(R"({
        "ZLIB::ZLIB": {"url":"https://example.test/Libs/SourceZlib.git","version":"1.2.13","product":"Zip"}
    })");
    check(mappings.package.has_value() && mappings.binaries.empty(), "expected one Git package");
    const auto &git = *mappings.package;
    check(git.cmake_target == "ZLIB::ZLIB" && git.version == "1.2.13" &&
          git.product == "Zip" && git.identity == "sourcezlib" &&
          git.url == "https://example.test/Libs/SourceZlib.git", "incorrect Git package metadata");
}

void local_binaries() {
    const auto mappings = parse(R"({
        "Foo::Foo": {"binaryTarget": {"path":"Vendor/Foo.xcframework"}},
        "file:prebuilt/libbar.a": {"binaryTarget": {"path":"Vendor/Bar.xcframework"}},
        "file:prebuilt/Release/libbaz.a": {"binaryTarget": {"path":"Vendor/Baz.xcframework","archiveHeaders":"prebuilt/include"}}
    })");
    check(!mappings.package && mappings.binaries.size() == 3, "expected only binary mappings");
    const auto &foo = mappings.binaries.at("Foo::Foo");
    const auto &bar = mappings.binaries.at("file:prebuilt/libbar.a");
    check(foo.name == "Foo" && foo.path == "Vendor/Foo.xcframework" && foo.url.empty(),
          "incorrect named XCFramework mapping");
    check(bar.name == "Bar" && bar.path == "Vendor/Bar.xcframework" &&
          bar.verification_zip.empty() && bar.archive_headers.empty(), "incorrect archive XCFramework mapping");
    const auto &baz = mappings.binaries.at("file:prebuilt/Release/libbaz.a");
    check(baz.name == "Baz" && baz.path == "Vendor/Baz.xcframework" &&
          baz.archive_headers == "prebuilt/include" && baz.url.empty(), "incorrect local packaging mapping");
}

void remote_metadata() {
    const TempDirectory temp;
    // macOS temporary directories may be reached through a system symlink.
    const auto root = fs::canonical(temp.path);
    const auto file = root / "map.json";
    const auto zip = root / "fixture.zip";
    create_file(zip, "The parser only checks the path; content is verified during conversion.");
    const std::string checksum(64, 'a');
    create_file(file, R"({"Foo::Foo":{"binaryTarget":{"path":"Vendor/Foo.xcframework",
        "url":"https://example.test/Foo.zip","checksum":")" + checksum +
        R"(","verificationZip":"fixture.zip"}}})");
    const auto mappings = read_package_map(file);
    const auto &foo = mappings.binaries.at("Foo::Foo");
    check(foo.url == "https://example.test/Foo.zip" && foo.checksum == checksum &&
          foo.verification_zip == fs::canonical(zip), "incorrect remote metadata resolution");
}

void invalid_maps() {
    rejects("[]", "must be a nonempty JSON object");
    rejects(R"({"Foo":{"binaryTarget":{"path":"Vendor/Foo.xcframework","path":"Vendor/Other.xcframework"}}})",
            "Duplicate key");
    rejects(R"({"Lib::Lib":{"url":"https://example.test/Lib.git","version":"1.02.3","product":"Lib"}})",
            "exact MAJOR.MINOR.PATCH");
    rejects(R"({"Lib::Lib":{"url":"http://example.test/Lib.git","version":"1.2.3","product":"Lib"}})",
            "simple HTTPS Git URL");
    rejects(R"({"Foo":{"binaryTarget":{"path":"../Vendor/Foo.xcframework"}}})",
            "path must stay inside the package");
    rejects(R"({"file:prebuilt/libfoo.so":{"binaryTarget":{"path":"Vendor/Foo.xcframework"}}})",
            "require an archive path");
    rejects(R"({"Foo::Archive":{"binaryTarget":{"path":"Vendor/Foo.xcframework","archiveHeaders":"include"}}})",
            "requires a project-relative file:");
    rejects(R"({"file:/opt/libfoo.a":{"binaryTarget":{"path":"Vendor/Foo.xcframework","archiveHeaders":"include"}}})",
            "requires a project-relative file:");
    rejects(R"({"file:prebuilt/libfoo.a":{"binaryTarget":{"path":"Vendor/Foo.xcframework","archiveHeaders":true}}})",
            "requires a project-relative file:");
    rejects(R"({"file:prebuilt/libfoo.a":{"binaryTarget":{"path":"Vendor/Foo.xcframework","archiveHeaders":"../headers"}}})",
            "must name a canonical directory inside the project");
    rejects(R"({"file:prebuilt/libfoo.a":{"binaryTarget":{"path":"Vendor/Foo.xcframework","archiveHeaders":"include","url":"https://example.test/Foo.zip"}}})",
            "requires a project-relative file:");
    rejects(std::string(32 * 1024 + 1, ' '), "at most 32 KiB");
}

void macos_toolchain_flags() {
    const TempDirectory temp;
    const auto sdk = fs::canonical(temp.path);
    Strings flags{"-isysroot", sdk.string(), "-Wall"};
    strip_verified_macos_toolchain_flags(flags, sdk);
    check(flags == Strings{"-Wall"}, "ordinary compiler flags must remain");
    const auto invalid = [&](Strings input, std::string_view expected) {
        try {
            strip_verified_macos_toolchain_flags(input, sdk);
        } catch (const std::runtime_error &error) {
            check(std::string_view(error.what()).find(expected) != std::string_view::npos, error.what());
            return;
        }
        throw std::runtime_error("invalid macOS compiler settings accepted");
    };
    invalid({"-isysroot", sdk.parent_path().string()}, "does not match");
    invalid({"-isysroot", sdk.string(), "-isysroot", sdk.string()}, "at most one");
    invalid({"--target=arm64-apple-ios16-simulator"}, "target or deployment override");
    invalid({"-mmacosx-version-min=12.0"}, "target or deployment override");
    invalid({"--sysroot=/tmp"}, "target or deployment override");
    check(normalize_macos_deployment_target("13.00.0") == "13.0", "equivalent versions");
    check(normalize_macos_deployment_target("13.02.1") == "13.2.1", "preserve patch version");
    flags = {"-isysroot", sdk.string(), "-target", "arm64-apple-macosx13.0.0",
             "-mmacosx-version-min=13.0", "-Wall"};
    strip_verified_macos_toolchain_flags(flags, sdk, "13.0");
    check(flags == Strings{"-Wall"}, "only verified destination flags may disappear");
    // The ordinary CMake/AppleClang build in the independent-product
    // regression emits a deployment flag without an explicit target triple.
    flags = {"-mmacosx-version-min=11.0", "-Wall"};
    strip_verified_macos_toolchain_flags(flags, sdk, "11.0");
    check(flags == Strings{"-Wall"}, "ordinary verified native deployment flag must be normalized");
    flags = {"--target=arm64-apple-macos13.2.1"};
    strip_verified_macos_toolchain_flags(flags, sdk, "13.2.1");
    check(flags.empty(), "joined target must preserve the configured patch");
    flags = {"--target=arm64-apple-macosx13.0", "-target", "arm64-apple-macos13.0.0", "-Wall"};
    strip_verified_macos_toolchain_flags(flags, sdk, "13.0");
    check(flags == Strings{"-Wall"}, "two equivalent native target flags may be normalized");
    const auto reject = [&](Strings input, std::string_view expected) {
        try {
            strip_verified_macos_toolchain_flags(input, sdk, "13.0");
        } catch (const std::runtime_error &error) {
            check(std::string_view(error.what()).find(expected) != std::string_view::npos, error.what());
            return;
        }
        throw std::runtime_error("inconsistent macOS deployment accepted");
    };
    reject({"-Wall"}, "do not confirm");
    reject({"-mmacosx-version-min=12.0"}, "does not match");
    reject({"-mmacosx-version-min=13.0", "-mmacosx-version-min=13.0"}, "Repeated");
    reject({"-target", "x86_64-apple-macosx13.0"}, "native arm64 macOS");
    reject({"-target", "arm64-apple-ios13.0-simulator"}, "native arm64 macOS");
    reject({"--target=arm64-apple-macosx13.0", "-target", "arm64-apple-macosx12.0"}, "does not match");
    reject({"--target=arm64-apple-macosx13.0", "-target", "arm64-apple-ios13.0-simulator"},
           "native arm64 macOS");
    reject({"--target=arm64-apple-macosx13.0", "-target", "arm64-apple-macosx13.0",
            "--target=arm64-apple-macosx13.0"}, "Too many");
    reject({"-mmacosx-version-min="}, "does not match");
    reject({"-mmacosx-version-min=13.0beta"}, "MAJOR.MINOR");
}

void ios_compile_flags() {
    const TempDirectory temp;
    const auto sdk = fs::canonical(temp.path);
    const auto inputs = Strings{"-arch", "arm64", "-isysroot", sdk.string(),
                                "-miphoneos-version-min=16.0", "-std=c++17", "-Wall"};
    auto normalized = inputs;
    strip_verified_ios_flags(normalized, sdk, "16.0", false);
    check(normalized == Strings{"-std=c++17", "-Wall"}, "unrelated iOS flags must stay unchanged");
    auto simulator = inputs;
    simulator[4] = "-mios-simulator-version-min=16.0";
    strip_verified_ios_flags(simulator, sdk, "16.0", true);
    check(simulator == normalized, "iOS Simulator compiler settings were not consumed");
    const auto reject_flags = [&](Strings flags, bool simulator, std::string_view expected) {
        const auto before = flags;
        try {
            strip_verified_ios_flags(flags, sdk, "16.0", simulator);
        } catch (const std::runtime_error &error) {
            check(std::string_view(error.what()).find(expected) != std::string_view::npos, error.what());
            check(flags == before, "rejected iOS compile flags must stay unchanged");
            return;
        }
        throw std::runtime_error("invalid iOS compile settings accepted");
    };
    auto mutated = inputs;
    mutated[1] = "x86_64";
    reject_flags(mutated, false, "arm64");
    mutated = inputs;
    mutated[3] = sdk.parent_path().string();
    reject_flags(mutated, false, "sysroot");
    reject_flags(inputs, true, "deployment override");
    mutated = inputs;
    mutated[4] = "-miphoneos-version-min=15.0";
    reject_flags(mutated, false, "deployment override");
    mutated = inputs;
    mutated.push_back("--target=arm64-apple-ios16-simulator");
    reject_flags(mutated, false, "target or deployment override");
    mutated = inputs;
    mutated.push_back(inputs[4]);
    reject_flags(mutated, false, "Multiple");
    mutated = inputs;
    mutated.erase(mutated.begin(), mutated.begin() + 2);
    reject_flags(mutated, false, "Expected architecture");
}

void ios_package_snapshots() {
    const TempDirectory device_tmp, simulator_tmp;
    const auto device = fs::canonical(device_tmp.path), simulator = fs::canonical(simulator_tmp.path);
    for (const auto &stage : {device, simulator}) {
        fs::create_directories(stage / "SwiftPMBinaryArtifacts" / "SDK.xcframework");
        fs::create_directories(stage / "include");
        create_file(stage / "Package.swift", "// manifest\n");
        create_file(stage / "include" / "SDK.h", "// public\n");
    }
    // Only the reserved top-level binary subtree is allowed to differ here.
    create_file(device / "SwiftPMBinaryArtifacts" / "SDK.xcframework" / "device.a", "device");
    create_file(simulator / "SwiftPMBinaryArtifacts" / "SDK.xcframework" / "simulator.a", "simulator");
    require_matching_staged_packages(device, simulator);
    const auto reject = [&](std::string_view expected) {
        try {
            require_matching_staged_packages(device, simulator);
        } catch (const std::runtime_error &error) {
            check(std::string_view(error.what()).find(expected) != std::string_view::npos, error.what());
            return;
        }
        throw std::runtime_error("mismatching staged iOS packages were accepted");
    };
    fs::remove(simulator / "Package.swift");
    create_file(simulator / "Package.swift", "// modified\n");
    reject("outside the XCFramework: Package.swift");
    fs::remove(simulator / "Package.swift");
    create_file(simulator / "Package.swift", "// manifest\n");
    fs::remove(simulator / "include" / "SDK.h");
    create_file(simulator / "include" / "SDK.h", "// hidden\n");
    reject("outside the XCFramework: include/SDK.h");
    fs::remove(simulator / "include" / "SDK.h");
    create_file(simulator / "include" / "SDK.h", "// public\n");
    create_file(simulator / "extra.c", "// extra\n");
    reject("different files: extra.c");
    fs::remove(simulator / "extra.c");
    fs::create_symlink(simulator / "include" / "SDK.h", simulator / "link.h");
    reject("must not contain symlinks");
    fs::remove(simulator / "link.h");
    require_matching_staged_packages(device, simulator);
}

void ios_bundle_sets() {
    const TempDirectory device_tmp, simulator_tmp;
    const auto device = fs::canonical(device_tmp.path), simulator = fs::canonical(simulator_tmp.path);
    const auto dir = fs::path("SwiftPMBinaryArtifacts");
    for (const auto &stage : {device, simulator}) {
        for (const auto *name : {"First.xcframework", "Second.xcframework", "Third.xcframework"})
            fs::create_directories(stage / dir / name);
    }
    check(matching_staged_xcframework_names(device, simulator) ==
          std::set<fs::path>{"First.xcframework","Second.xcframework","Third.xcframework"},
          "Expected all three paired bundles");
    const auto reject = [&](std::string_view expected) {
        try { (void)matching_staged_xcframework_names(device, simulator); }
        catch (const std::runtime_error &error) {
            check(std::string_view(error.what()).find(expected) != std::string_view::npos, error.what());
            return;
        }
        throw std::runtime_error("Mismatching staged bundle names accepted");
    };
    fs::remove(simulator / dir / "Third.xcframework");
    reject("names differ");
    fs::create_directory(simulator / dir / "Third.xcframework");
    create_file(simulator / dir / "extra.txt", "extra");
    reject("only XCFramework directories");
    fs::remove(simulator / dir / "extra.txt");
    fs::create_symlink(device / dir / "First.xcframework", simulator / dir / "Alias.xcframework");
    reject("only XCFramework directories");
    fs::remove(simulator / dir / "Alias.xcframework");
    fs::remove_all(simulator / dir);
    fs::create_directory(simulator / dir);
    reject("No staged XCFramework");
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name = argv[1];
        if (name == "git_package") git_package();
        else if (name == "local_binaries") local_binaries();
        else if (name == "remote_metadata") remote_metadata();
        else if (name == "invalid_maps") invalid_maps();
        else if (name == "macos_toolchain_flags") macos_toolchain_flags();
        else if (name == "ios_compile_flags") ios_compile_flags();
        else if (name == "ios_package_snapshots") ios_package_snapshots();
        else if (name == "ios_bundle_sets") ios_bundle_sets();
        else return 2;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
