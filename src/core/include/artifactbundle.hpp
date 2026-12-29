#pragma once

#include <filesystem>
#include <string>

namespace cmake2spm {

void require_native_linux_destination(const std::filesystem::path &build, const std::string &triple);

void pack_static_artifactbundle(const std::filesystem::path &output, const std::string &triple,
                                const std::filesystem::path &archive, const std::filesystem::path &headers,
                                const std::string &version, const std::filesystem::path &license = {});
int run_artifactbundle_command(int argc, char **argv);

} // namespace cmake2spm
