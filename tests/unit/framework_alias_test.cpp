#include "files.hpp"
#include <iostream>
#include <stdexcept>

using namespace cmake2spm;

namespace {

void expect(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}

void fixture(const fs::path &framework) {
    const auto version = framework / "Versions/A";
    for (const auto *folder : {"Headers", "Modules", "Resources"})
        fs::create_directories(version / folder);
    create_file(version / "Probe", "fixture executable");
    create_file(version / "Headers/Probe.h", "int probe_value(void);\n");
    create_file(version / "Modules/module.modulemap", "fixture module map");
    create_file(version / "Resources/Info.plist", "fixture metadata");
    fs::create_directory_symlink("A", framework / "Versions/Current");
    for (const auto *label : {"Headers", "Modules", "Resources"})
        fs::create_directory_symlink(fs::path("Versions/Current") / label, framework / label);
    fs::create_symlink("Versions/Current/Probe", framework / "Probe");
}

void rejected(const fs::path &framework, const std::string &reason) {
    try {
        (void)checked_macos_framework_aliases(framework);
    } catch (const std::runtime_error &error) {
        if (std::string(error.what()).find(reason) != std::string::npos) return;
        throw;
    }
    fail("Invalid versioned framework was accepted.");
}

} // namespace

int main(int argc, char **argv) {
    try {
        expect(argc == 2, "Expected one test case name.");
        TempDirectory scratch;
        const auto root = fs::canonical(scratch.path);
        const auto framework = root / "Probe.framework";
        fixture(framework);
        const std::string test(argv[1]);
        if (test == "public_aliases") {
            const auto aliases = checked_macos_framework_aliases(framework);
            expect(aliases.size() == 5, "Expected exactly five framework aliases.");
            expect(aliases.at("Versions/Current") == "A", "Wrong version target.");
            expect(aliases.at("Probe") == "Versions/Current/Probe", "Wrong executable target.");
            expect(aliases.at("Headers") == "Versions/Current/Headers", "Wrong headers target.");
            expect(aliases.at("Modules") == "Versions/Current/Modules", "Wrong modules target.");
            expect(aliases.at("Resources") == "Versions/Current/Resources", "Wrong resources target.");
            const auto bundle = fs::path("Probe.xcframework");
            const auto relative_framework = bundle / "macos-arm64/Probe.framework";
            const auto source = root / "source";
            const auto stage = root / "stage";
            fixture(source / relative_framework);
            fs::create_directory(stage);
            fs::path approved;
            copy_checkout(source, stage, {}, &approved);
            expect(approved == bundle, "Staging must report the exact bundle.");
            expect(checked_macos_framework_aliases(stage / relative_framework) == aliases,
                   "Staged bundle aliases must match the original exactly.");
            const auto strict_stage = root / "strict-stage";
            fs::create_directory(strict_stage);
            bool strict_rejected = false;
            try {
                copy_checkout(source, strict_stage, {});
            } catch (const std::runtime_error &error) {
                if (std::string(error.what()).find("only copies regular files and directories") == std::string::npos)
                    throw;
                strict_rejected = true;
            }
            expect(strict_rejected, "Ordinary staging must still reject framework aliases.");
        } else if (test == "invalid_version_or_alias") {
            const auto current = framework / "Versions/Current";
            fs::remove(current);
            fs::create_directory_symlink("Missing", current);
            rejected(framework, "Invalid Versions/Current");
            fs::remove(current);
            fs::create_directory_symlink("A", current);
            fs::create_directories(root / "ExternalHeaders");
            fs::remove(framework / "Headers");
            fs::create_directory_symlink(root / "ExternalHeaders", framework / "Headers");
            rejected(framework, "Unexpected public alias");
        } else if (test == "unexpected_entries") {
            const auto version = framework / "Versions/A";
            fs::create_symlink("Probe.h", version / "Headers/Extra.h");
            rejected(framework, "Unsupported entry in versioned macOS framework");
            fs::remove(version / "Headers/Extra.h");
            fs::create_directory(framework / "Versions/B");
            rejected(framework, "Multiple or unexpected versions");
        } else {
            fail("Unknown test case: " + test);
        }
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
