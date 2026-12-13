#include "conversion.hpp"
#include "cmake.hpp"
#include "files.hpp"

#include <ostream>
#include <set>
#include <utility>

namespace cmake2spm {

void list_targets(const Options &options, std::ostream &output) {
    const auto source = fs::canonical(options.project);
    const auto cmake_source = relative_cmake_source(source, options.cmake_source);

    const TempDirectory scratch;
    if (within(source, fs::canonical(scratch.path)))
        fail("The temporary directory must be outside the project.");
    const auto copy = scratch.path / "source";
    const auto build = scratch.path / "build";
    fs::create_directory(copy);
    copy_checkout(source, copy, options.stage_excludes);
    configure(copy / cmake_source, build, options.defines, true);

    const auto reply = build / ".cmake/api/v1/reply";
    const auto configuration = read_configuration(reply, options.configuration);
    std::set<std::pair<std::string, std::string>> targets;
    for (const auto &entry : configuration.at("targets")) {
        const auto target = read_reply(reply_file(reply, entry));
        targets.emplace(entry.at("name").get<std::string>(), target.at("type").get<std::string>());
    }
    for (const auto &[name, type] : targets) output << name << '\t' << type << '\n';
}

} // namespace cmake2spm
