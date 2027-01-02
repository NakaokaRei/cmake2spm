#include "files.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <regex>
#include <stdexcept>
#include <system_error>

#include <fcntl.h>
#include <unistd.h>

namespace cmake2spm {

[[noreturn]] void fail(const std::string &message) { throw std::runtime_error(message); }
[[noreturn]] void os_error(const std::string &message) {
    throw std::system_error(errno, std::generic_category(), message);
}

TempDirectory::TempDirectory() : TempDirectory(fs::temp_directory_path()) {}

TempDirectory::TempDirectory(const fs::path &parent) {
    // Normalize the trusted parent first, including macOS /var aliases.
    // Readers can then refuse symlinks in the generated build path itself.
    auto pattern = (fs::canonical(parent) / "cmake2spm-XXXXXX").string();
    if (!mkdtemp(pattern.data())) os_error("mkdtemp");
    path = pattern;
}
TempDirectory::~TempDirectory() { std::error_code ignored; fs::remove_all(path, ignored); }

void create_file(const fs::path &file, const std::string &content) {
    const int fd = open(file.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) os_error("Cannot create " + file.string());
    for (std::size_t offset = 0; offset < content.size();) {
        const auto count = write(fd, content.data() + offset, content.size() - offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            const int error = count < 0 ? errno : EIO;
            close(fd);
            unlink(file.c_str());
            throw std::system_error(error, std::generic_category(), "Cannot write " + file.string());
        }
        offset += static_cast<std::size_t>(count);
    }
    if (close(fd) != 0) {
        const int error = errno;
        unlink(file.c_str());
        throw std::system_error(error, std::generic_category(), "Cannot close " + file.string());
    }
}

bool within(const fs::path &root, const fs::path &path) {
    auto rel = path.lexically_relative(root);
    return !rel.empty() && !rel.is_absolute() && *rel.begin() != "..";
}
bool exists_any(const fs::path &path) { return fs::exists(fs::symlink_status(path)); }

fs::path relative_cmake_source(const fs::path &source, const fs::path &requested) {
    const auto cmake_source = fs::weakly_canonical(source / requested);
    if (requested.is_absolute() || !within(source, cmake_source) ||
        !fs::is_regular_file(cmake_source / "CMakeLists.txt"))
        fail("--cmake-source must name a relative CMake directory inside the project.");
    return cmake_source.lexically_relative(source);
}

bool header_extension(const fs::path &path) {
    const auto extension = path.extension();
    return extension == ".h" || extension == ".hpp" || extension == ".hh" || extension == ".hxx";
}

void copy_checkout(const fs::path &source, const fs::path &staged, const Strings &excluded_paths,
                   fs::path *versioned_macos_bundle) {
    fs::path versioned_framework;
    std::map<fs::path, fs::path> permitted_aliases;
    if (versioned_macos_bundle && !versioned_macos_bundle->empty())
        fail("Expected an empty macOS framework staging result.");
    std::set<fs::path> excludes;
    for (const fs::path requested : excluded_paths) {
        auto path = (source / requested).lexically_normal();
        if (path.filename().empty()) path = path.parent_path();
        const auto status = fs::symlink_status(path);
        if (requested.empty() || requested.is_absolute() ||
            std::find(requested.begin(), requested.end(), "..") != requested.end() ||
            path == source || !within(source, path) || path != fs::weakly_canonical(path) ||
            (!fs::is_directory(status) && !fs::is_regular_file(status)))
            fail("--stage-exclude must name an existing file or directory inside the project without symlinks: " + requested.string());
        excludes.insert(path);
    }
    for (auto entry = fs::recursive_directory_iterator(source); entry != fs::recursive_directory_iterator(); ++entry) {
        const auto name = entry->path().filename();
        if (excludes.count(entry->path()) || name == ".git" || name == ".build" || name == ".swiftpm") {
            entry.disable_recursion_pending();
            continue;
        }
        const auto status = entry->symlink_status();
        const auto destination = staged / entry->path().lexically_relative(source);
        if (fs::is_directory(status)) fs::create_directory(destination);
        else if (fs::is_regular_file(status)) fs::copy_file(entry->path(), destination);
        else if (versioned_macos_bundle && fs::is_symlink(status)) {
            auto framework = entry->path().parent_path();
            while (framework != source && framework.extension() != ".framework")
                framework = framework.parent_path();
            const auto slice = framework.parent_path();
            const auto bundle = slice.parent_path();
            if (framework == source || slice.filename() != "macos-arm64" ||
                bundle.extension() != ".xcframework" || !within(source, bundle) ||
                bundle.stem() != framework.stem())
                fail("Expected an alias of a staged versioned macOS XCFramework.");
            if (versioned_framework.empty()) {
                // Never follow symlinks during traversal; allow only this verified
                // framework's ordinary aliases, and preserve their relative spelling.
                for (const auto &excluded : excludes)
                    if (within(framework, excluded))
                        fail("--stage-exclude cannot remove part of a versioned macOS framework.");
                permitted_aliases = checked_macos_framework_aliases(framework);
                versioned_framework = framework;
                *versioned_macos_bundle = bundle.lexically_relative(source);
            }
            const auto link = permitted_aliases.find(entry->path().lexically_relative(framework));
            if (framework != versioned_framework || link == permitted_aliases.end() ||
                fs::read_symlink(entry->path()) != link->second)
                fail("Unexpected additional alias in staged macOS XCFramework.");
            if (entry->path().filename() == framework.stem()) fs::create_symlink(link->second, destination);
            else fs::create_directory_symlink(link->second, destination);
        } else fail("Staged mode only copies regular files and directories: " + entry->path().string());
    }
}

// Only the public aliases of a conventional versioned macOS framework are
// accepted. All actual contents live in one real Versions directory.
std::map<fs::path, fs::path> checked_macos_framework_aliases(const fs::path &framework) {
    using Type = fs::file_type;
    const auto type = [](const fs::path &p) { return fs::symlink_status(p).type(); };
    const auto name = framework.stem().string();
    if (!framework.is_absolute() || framework.extension() != ".framework" || name.empty() ||
        type(framework) != Type::directory || framework != fs::canonical(framework))
        fail("Expected a canonical versioned macOS framework directory.");
    const auto versions = framework / "Versions";
    if (type(versions) != Type::directory || type(versions / "Current") != Type::symlink)
        fail("Expected a versioned macOS framework with a Versions/Current link.");
    const auto current = fs::read_symlink(versions / "Current");
    if (current.empty() || current.filename() != current || current == "." ||
        current == ".." || current == "Current" || type(versions / current) != Type::directory)
        fail("Invalid Versions/Current target in macOS framework.");
    const auto actual = versions / current;
    std::map<fs::path, fs::path> links{{"Versions/Current", current}};
    for (const auto &entry : fs::directory_iterator(versions)) {
        if (entry.path() != actual && entry.path() != versions / "Current")
            fail("Multiple or unexpected versions in macOS framework.");
    }
    const auto require = [&](const fs::path &relative, Type wanted) {
        if (type(actual / relative) != wanted)
            fail("Missing regular versioned macOS framework entry: " + relative.generic_string());
    };
    require(name, Type::regular);
    require("Headers", Type::directory);
    require("Modules", Type::directory);
    require("Resources", Type::directory);
    require(fs::path("Headers") / (name + ".h"), Type::regular);
    require("Modules/module.modulemap", Type::regular);
    require("Resources/Info.plist", Type::regular);
    for (const auto &label : {name, std::string("Headers"), std::string("Modules"), std::string("Resources")}) {
        const auto expected = fs::path("Versions/Current") / label;
        if (type(framework / label) != Type::symlink || fs::read_symlink(framework / label) != expected)
            fail("Unexpected public alias in versioned macOS framework: " + label);
        links.emplace(label, expected);
    }
    for (const auto &item : fs::directory_iterator(framework)) {
        const auto relative = item.path().filename();
        if (relative != "Versions" && !links.count(relative))
            fail("Unexpected top-level entry in versioned macOS framework: " + relative.generic_string());
    }
    for (const auto &item : fs::recursive_directory_iterator(actual)) {
        const auto kind = item.symlink_status().type();
        if (kind != Type::directory && kind != Type::regular)
            fail("Unsupported entry in versioned macOS framework contents: " + item.path().string());
    }
    return links;
}

std::set<fs::path> localized_strings_directories(const fs::path &root) {
    using Type = fs::file_type;
    const auto mode = fs::directory_options::skip_permission_denied;
    std::set<fs::path> result;
    std::error_code ec;
    fs::recursive_directory_iterator it(root, mode, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        if (it->symlink_status(ec).type() != Type::directory || ec) continue;
        const auto &path = it->path();
        const auto name = path.filename().string();
        const auto extension = path.extension();
        if (name.front() == '.' || extension == ".xcodeproj" || extension == ".playground" ||
            extension == ".xcframework" || extension == ".artifactbundle") {
            it.disable_recursion_pending();
            continue;
        }
        if (extension != ".lproj") continue;
        it.disable_recursion_pending();
        std::error_code child_error;
        fs::directory_iterator child(path, mode, child_error), child_end;
        for (; !child_error && child != child_end; child.increment(child_error)) {
            if (child->path().extension() == ".strings" && child->path().filename().string().front() != '.' &&
                child->symlink_status(child_error).type() == Type::regular) {
                result.insert(path.lexically_relative(root));
                break;
            }
        }
    }
    return result;
}

void require_matching_staged_packages(const fs::path &left, const fs::path &right) {
    const fs::path binary_dir = "SwiftPMBinaryArtifacts";
    const auto snapshot = [&](const fs::path &root) {
        if (root != fs::canonical(root) || fs::symlink_status(root).type() != fs::file_type::directory ||
            fs::symlink_status(root / "Package.swift").type() != fs::file_type::regular)
            fail("Expected a canonical staged package with Package.swift.");
        if (fs::symlink_status(root / binary_dir).type() != fs::file_type::directory)
            fail("Expected a regular SwiftPMBinaryArtifacts directory in each staged package.");
        std::map<fs::path, fs::file_type> files;
        fs::recursive_directory_iterator it(root), end;
        for (; it != end; ++it) {
            const auto path = it->path().lexically_relative(root);
            const auto type = it->symlink_status().type();
            if (type != fs::file_type::directory && type != fs::file_type::regular)
                fail("Staged iOS packages must not contain symlinks or special files: " + path.generic_string());
            if (path == binary_dir) {
                it.disable_recursion_pending();
                continue;
            }
            files.emplace(path, type);
        }
        return files;
    };
    const auto first = snapshot(left);
    const auto second = snapshot(right);
    for (const auto &[path, type] : first) {
        const auto other = second.find(path);
        if (other == second.end() || other->second != type)
            fail("Staged iOS packages have different files: " + path.generic_string());
        if (type == fs::file_type::regular && !archives_match(left / path, right / path))
            fail("Staged iOS packages differ outside the XCFramework: " + path.generic_string());
    }
    for (const auto &[path, type] : second)
        if (!first.count(path))
            fail("Staged iOS packages have different files: " + path.generic_string());
}

std::set<fs::path> matching_staged_xcframework_names(const fs::path &left, const fs::path &right) {
    const auto names = [](const fs::path &package) {
        const auto directory = package / "SwiftPMBinaryArtifacts";
        if (package != fs::canonical(package) ||
            fs::symlink_status(directory).type() != fs::file_type::directory ||
            fs::weakly_canonical(directory) != directory)
            fail("Expected a canonical SwiftPMBinaryArtifacts directory in each staged iOS package.");
        std::set<fs::path> entries;
        std::set<std::string> folded;
        for (const auto &entry : fs::directory_iterator(directory)) {
            const auto name = entry.path().filename();
            if (name.extension() != ".xcframework" ||
                entry.symlink_status().type() != fs::file_type::directory)
                fail("Expected only XCFramework directories within each staged iOS package.");
            auto key = name.generic_string();
            std::transform(key.begin(), key.end(), key.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (!folded.insert(key).second || !entries.insert(name).second)
                fail("Duplicate XCFramework names within the staged iOS package.");
        }
        if (entries.empty()) fail("No staged XCFramework for iOS packaging.");
        return entries;
    };
    const auto device = names(left);
    if (device != names(right)) fail("The staged device and Simulator XCFramework names differ.");
    return device;
}

namespace {
fs::path relative_header(const std::string &value) {
    const fs::path raw(value);
    const auto normalized = raw.lexically_normal();
    if (raw.empty() || raw.is_absolute() || normalized.empty() ||
        *normalized.begin() == ".." || !header_extension(normalized))
        fail("Expected a relative header path: " + value);
    return normalized;
}
} // namespace

PrebuiltHeaderPlan plan_prebuilt_headers(const fs::path &root, const Strings &prebuilt,
                                        const Strings &generated, bool infer_missing) {
    PrebuiltHeaderPlan plan;
    std::set<fs::path> generated_destinations;
    if (!prebuilt.empty()) {
        for (const auto &requested : generated) {
            const auto equals = requested.find('=');
            generated_destinations.insert(root / relative_header(requested.substr(0, equals)));
            if (equals != std::string::npos)
                generated_destinations.insert(root / relative_header(requested.substr(equals + 1)));
        }
    }
    for (const auto &entry : prebuilt) {
        const auto equals = entry.find('=');
        const auto utility = entry.substr(0, equals);
        if (equals == std::string::npos ||
            !std::regex_match(utility, std::regex("[A-Za-z0-9_.+-]+")))
            fail("Expected --prebuilt-header UTILITY=HEADER.");
        const fs::path relative = entry.substr(equals + 1);
        const auto file = root / relative;
        if (relative.is_absolute() || file != fs::weakly_canonical(file) || !within(root, file) ||
            !header_extension(file) || (exists_any(file) && !fs::is_regular_file(file)) ||
            (!fs::is_regular_file(file) && !generated_destinations.count(file) && !infer_missing))
            fail("Prebuilt header must already exist as a regular file in the staged source tree or be explicitly selected by --generated-header.");
        if (!fs::is_regular_file(file)) {
            plan.pending_configured_headers.insert(file);
            if (!generated_destinations.count(file)) plan.inferred_configured_headers.insert(file);
        }
        if (!plan.supplied[utility].insert(file).second)
            fail("Duplicate prebuilt header for " + utility);
    }
    return plan;
}

void verify_configured_prebuilt_headers(const fs::path &root, const PrebuiltHeaderPlan &plan,
                                        const GeneratedHeaderStage &staged) {
    for (const auto &pending : plan.pending_configured_headers)
        if (!staged.destinations.count(pending) || pending != fs::weakly_canonical(pending) ||
            !fs::is_regular_file(pending))
            fail("Prebuilt header must already exist or be explicitly staged by --generated-header: " +
                 pending.lexically_relative(root).generic_string());
}

GeneratedHeaderStage stage_generated_headers(const fs::path &root, const fs::path &build_root,
                                              const Strings &requested_paths) {
    GeneratedHeaderStage result;
    std::map<fs::path, fs::path> staged_headers;
    for (const auto &requested : requested_paths) {
        const auto equals = requested.find('=');
        const auto relative = relative_header(requested.substr(0, equals));
        const auto generated = build_root / relative;
        if (generated != fs::weakly_canonical(generated))
            fail("Generated header must not follow a symlink: " + relative.string());
        if (!within(build_root, generated) || !fs::is_regular_file(generated))
            fail("Missing generated header inside the configure directory: " + relative.string());
        result.build_inputs.insert(generated);
        const auto stage = [&](const fs::path &at, bool alias) {
            const auto destination = fs::weakly_canonical(root / at);
            if (!within(root, destination) || destination != root / at)
                fail("Generated header would follow a source symlink: " + at.string());
            if (alias && exists_any(destination))
                fail("Generated header alias would overwrite a staged input: " + at.string());
            const auto [entry, inserted] = staged_headers.emplace(destination, generated);
            if (!inserted && entry->second != generated)
                fail("Different generated headers map to the same staged path: " + at.string());
        };
        stage(relative, false);
        if (equals != std::string::npos) {
            const auto alias = relative_header(requested.substr(equals + 1));
            if (alias != relative) stage(alias, true);
        }
    }
    for (const auto &[destination, generated] : staged_headers) {
        fs::create_directories(destination.parent_path());
        fs::copy_file(generated, destination, fs::copy_options::overwrite_existing);
        result.destinations.insert(destination);
    }
    return result;
}

fs::path stage_fetch_generated_headers(const fs::path &build_dir, const fs::path &source_dir,
                                         const Strings &filenames) {
    const auto destination = source_dir / "SwiftPMGeneratedHeaders";
    if (destination != fs::weakly_canonical(destination) || exists_any(destination))
        fail("FetchContent generated header directory would overwrite a staged input.");
    std::set<fs::path> validated;
    for (const auto &filename : filenames) {
        const fs::path name(filename);
        if (name != name.filename() || !header_extension(name) ||
            filename.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-")
                != std::string::npos)
            fail("Expected a generated header basename: " + filename);
        const auto file = build_dir / name;
        if (file != fs::weakly_canonical(file) || !fs::is_regular_file(file))
            fail("Missing or symlinked FetchContent generated header: " + filename);
        if (!validated.insert(file).second || exists_any(source_dir / name))
            fail("Duplicate or source-shadowed FetchContent generated header: " + filename);
    }
    for (const auto &entry : fs::directory_iterator(build_dir))
        if (header_extension(entry.path()) && !validated.count(entry.path()))
            fail("Unlisted FetchContent generated header: " + entry.path().filename().string());
    fs::create_directory(destination);
    for (const auto &file : validated)
        fs::copy_file(file, destination / file.filename());
    return destination;
}

std::map<fs::path, fs::path> stage_generated_sources(const fs::path &root, const fs::path &build_root,
                                                   const Strings &requested_paths) {
    std::map<fs::path, fs::path> staged;
    for (const fs::path raw : requested_paths) {
        const auto relative = raw.lexically_normal();
        const auto extension = relative.extension();
        if (raw.empty() || raw.is_absolute() ||
            (extension != ".c" && extension != ".cc" && extension != ".cpp" && extension != ".cxx") ||
            std::find(raw.begin(), raw.end(), "..") != raw.end())
            fail("Expected a relative configure-generated C or C++ source file: " + raw.string());
        const auto source = build_root / relative;
        if (source != fs::weakly_canonical(source) || !fs::is_regular_file(source))
            fail("Missing configure-generated source or source is a symlink: " + raw.string());
        const auto destination = root / relative;
        if (destination != fs::weakly_canonical(destination) || exists_any(destination))
            fail("Generated source would overwrite or follow a staged input: " + raw.string());
        if (!staged.emplace(source, destination).second)
            fail("Duplicate generated source: " + raw.string());
    }
    for (const auto &[source, destination] : staged) {
        fs::create_directories(destination.parent_path());
        fs::copy_file(source, destination);
    }
    return staged;
}

std::map<fs::path, fs::path> select_exports(const fs::path &root, const Strings &requested_paths) {
    std::map<fs::path, fs::path> exports;
    for (const auto &requested : requested_paths) {
        const auto equals = requested.find('=');
        const auto relative = relative_header(requested.substr(0, equals));
        const auto destination = equals == std::string::npos
            ? relative.filename() : relative_header(requested.substr(equals + 1));
        const auto path = root / relative;
        if (path != fs::weakly_canonical(path) || !fs::is_regular_file(path))
            fail("Expected an existing staged header without symlinks: " + requested);
        if (!exports.emplace(destination, path).second)
            fail("Duplicate public header destination: " + destination.generic_string());
    }
    for (const auto &entry : exports) {
        for (auto parent = entry.first.parent_path(); !parent.empty(); parent = parent.parent_path()) {
            if (exports.count(parent))
                fail("Public header destination also used as a directory: " + parent.generic_string());
        }
    }
    return exports;
}

bool archives_match(const fs::path &left, const fs::path &right) {
    if (right != fs::weakly_canonical(right) || !fs::is_regular_file(right) ||
        fs::file_size(left) != fs::file_size(right)) return false;
    if (left == right) return true;
    std::ifstream a(left, std::ios::binary), b(right, std::ios::binary);
    std::array<char, 64 * 1024> left_bytes{}, right_bytes{};
    if (!a || !b) return false;
    do {
        a.read(left_bytes.data(), left_bytes.size());
        b.read(right_bytes.data(), right_bytes.size());
        if (a.gcount() != b.gcount() || !std::equal(left_bytes.begin(),
            left_bytes.begin() + a.gcount(), right_bytes.begin())) return false;
    } while (a && b);
    return a.eof() && b.eof() && !a.bad() && !b.bad();
}

} // namespace cmake2spm
