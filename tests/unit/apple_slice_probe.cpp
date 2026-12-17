#include "package_map.hpp"
#include <iostream>
#include <string_view>
int main(int argc, char** argv) try {
    if (argc != 3 && argc != 4) return 2;
    const std::string_view mode(argv[1]);
    if (mode != "macos" && mode != "ios" && mode != "ios-simulator") return 2;
    using cmake2spm::AppleBinaryPlatform;
    const auto platform = mode == "macos" ? AppleBinaryPlatform::macos :
                          mode == "ios" ? AppleBinaryPlatform::ios_device : AppleBinaryPlatform::ios_simulator;
    if (argc == 4) {
        cmake2spm::verify_thin_apple_archive(argv[2], platform, argv[3]);
        return 0;
    }
    const auto slice = cmake2spm::read_apple_binary_slice(argv[2], platform, "arm64");
    std::cout << slice.archive.string() << '\n' << slice.headers.string() << '\n';
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
