#include "compile_settings.hpp"

#include "files.hpp"
#include "manifest.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <regex>
#include <stdexcept>
#include <string_view>

namespace cmake2spm {
namespace {
bool standard_compile_flag(std::string_view flag) {
    // Keep this list explicit: flags such as -Ofast, -Wp,... and -Wl,...
    // change more than the optimization level or diagnostic policy.
    static const std::set<std::string_view> flags{
        "-O", "-O0", "-O1", "-O2", "-O3", "-Os", "-Oz",
        "-g", "-g0", "-g1", "-g2", "-g3",
        "-Wall", "-Wextra", "-Werror", "-Wno-error", "-Wpedantic", "-pedantic", "-pedantic-errors",
        "-Wconversion", "-Wsign-conversion", "-Wshadow", "-Wformat", "-Wformat=2",
        "-Wsign-compare", "-Wpointer-arith", "-Wmissing-declarations",
        "-Wstrict-prototypes", "-Wwrite-strings", "-Wcast-qual",
        "-Wimplicit-fallthrough", "-Wmissing-field-initializers", "-Wmissing-prototypes", "-Wundef", "-Wvla",
        "-Waggregate-return", "-Wcast-align", "-Wdouble-promotion", "-Wfloat-equal",
        "-Wformat-security", "-Winit-self", "-Wjump-misses-init", "-Wlogical-op",
        "-Wmissing-braces", "-Wmissing-format-attribute", "-Wmissing-include-dirs", "-Wnested-externs",
        "-Wno-coverage-mismatch", "-Wold-style-definition", "-Wpacked", "-Wredundant-decls",
        "-Wstrict-overflow", "-Wtrampolines", "-Wunreachable-code", "-Wunused", "-Wvariadic-macros",
        "-Wimplicit-fallthrough=3", "-Werror=implicit-int", "-Werror=implicit-function-declaration",
        "-fdiagnostics-color=always", "-Wno-format-extra-args", "-Wno-array-bounds",
        "-Wdeclaration-after-statement", "-Wno-long-long", "-Wno-overlength-strings", "-Wno-unused-parameter",
    };
    return flags.count(flag) != 0;
}

} // namespace

void validate_compile_standard(bool cxx, const std::string &standard, const std::string &target) {
    if (!cxx) {
        if (!standard.empty() && standard != "90" && standard != "99" && standard != "11" && standard != "17")
            fail("The only supported explicit C standards are C90, C99, C11 and C17: " + target);
    }
    if (cxx) {
        if (standard != "11" && standard != "14" && standard != "17" && standard != "20")
            fail("Expected a C++11, 14, 17 or 20 standard reported by CMake: " + target);
    }
}

std::string consume_compile_standard(Strings &flags, bool cxx, const std::string &standard,
                                     const std::string &target) {
    if (cxx) {
        // Preserve the explicit dialect instead of silently treating GNU C++ as ISO C++.
        const auto iso_flag = "-std=c++" + standard;
        const auto gnu_flag = "-std=gnu++" + standard;
        bool iso = false, gnu = false;
        for (const auto &flag : flags) {
            if (flag == iso_flag) iso = true;
            else if (flag == gnu_flag) gnu = true;
            else if (flag.rfind("-std=", 0) == 0)
                fail("C++ target explicitly selects a different standard: " + flag);
        }
        if (iso && gnu) fail("C++ target selects conflicting ISO and GNU dialects: " + target);
        const auto dialect = (gnu ? "gnucxx" : "cxx") + standard;
        const auto &mapped_flag = gnu ? gnu_flag : iso_flag;
        flags.erase(std::remove(flags.begin(), flags.end(), mapped_flag), flags.end());
        return dialect;
    } else if (!standard.empty()) {
        const auto iso_mode = "c" + standard;
        const auto gnu_mode = "gnu" + standard;
        bool iso = false, gnu = false;
        const auto is_standard = [](const std::string &flag) { return flag.rfind("-std=", 0) == 0; };
        for (const auto &flag : flags) {
            if (!is_standard(flag)) continue;
            const auto mode = flag.substr(5);
            if (mode == iso_mode || (standard == "90" && (mode == "c89" || mode == "iso9899:1990")) ||
                (standard == "11" && mode == "iso9899:2011") ||
                (standard == "17" && (mode == "c18" || mode == "iso9899:2018")))
                iso = true;
            else if (mode == gnu_mode || (standard == "90" && mode == "gnu89") ||
                     (standard == "17" && mode == "gnu18"))
                gnu = true;
            else
                fail("C" + standard + " target explicitly selects a different C standard: " + flag);
        }
        if (iso && gnu) fail("C target selects conflicting ISO and GNU dialects: " + target);

        flags.erase(std::remove_if(flags.begin(), flags.end(), is_standard), flags.end());
        return gnu ? gnu_mode : iso_mode;
    }
    return {};
}

void consume_definition_flags(Strings &flags, Strings &definitions) {
    flags.erase(std::remove_if(flags.begin(), flags.end(), [&](const std::string &flag) {
        if (flag.rfind("-D", 0) != 0 || flag.size() == 2) return false;
        definitions.push_back(flag.substr(2));
        return true;
    }), flags.end());
}

Strings consume_preserved_compiler_flags(Strings &flags, const Strings &requested, const Strings &omitted) {
    if (requested.empty()) return {};
    std::set<std::string> remaining;
    for (const auto &flag : requested) {
        if (flag != "-fno-strict-aliasing" && flag != "-fvisibility=hidden")
            fail("Unsupported --preserve-compiler-flag: " + flag);
        if (!remaining.insert(flag).second ||
            std::find(omitted.begin(), omitted.end(), flag) != omitted.end())
            fail("Duplicate or omitted --preserve-compiler-flag: " + flag);
        for (const auto &actual : flags) {
            const bool conflicting = flag == "-fno-strict-aliasing" ? actual == "-fstrict-aliasing"
                : actual.rfind("-fvisibility=", 0) == 0 && actual != flag;
            if (conflicting) fail("Conflicting evaluated compiler flag: " + actual);
        }
    }
    Strings preserved;
    flags.erase(std::remove_if(flags.begin(), flags.end(), [&](const std::string &flag) {
        if (std::find(requested.begin(), requested.end(), flag) == requested.end()) return false;
        if (!remaining.erase(flag)) fail("Duplicate evaluated compiler flag: " + flag);
        preserved.push_back(flag);
        return true;
    }), flags.end());
    if (!remaining.empty()) fail("Requested compiler flag was not evaluated by CMake: " + *remaining.begin());
    return preserved;
}

Strings unmapped_compile_flags(const Strings &flags, const Strings &omitted, bool omit_standard) {
    Strings unsupported;
    for (const auto &flag : flags)
        if (!(omit_standard && standard_compile_flag(flag)) &&
            std::find(omitted.begin(), omitted.end(), flag) == omitted.end())
            unsupported.push_back(flag);
    return unsupported;
}

Strings render_compile_definitions(const Strings &definitions, const CompileDefinitionEdits &edits,
                                   const std::string &target, std::set<std::string> &used_edits) {
    Strings settings;
    std::map<std::string, std::string> unique_macros;
    for (const auto &value : definitions) {
        const auto equals = value.find('=');
        const auto key = value.substr(0, equals);
        if (!std::regex_match(key, std::regex("[A-Za-z_][A-Za-z0-9_]*"))) fail("Invalid macro: " + key);
        const auto [existing, inserted] = unique_macros.emplace(key, value);
        if (!inserted) {
            if (existing->second != value) fail("Conflicting definitions for macro: " + key);
            continue;
        }
        const auto edit = edits.find(key);
        const bool edited = edit != edits.end();
        if (edited) {
            used_edits.insert(key);
            if (!edit->second) continue;
        }
        auto define = ".define(" + swift(key);
        if (edited || equals != std::string::npos) {
            try {
                const auto replacement = edited ? *edit->second : value.substr(equals + 1);
                if (edited && replacement.size() >= 2 && replacement.front() == '"' && replacement.back() == '"') {
                    const auto literal = replacement.substr(1, replacement.size() - 2);
                    static const std::regex portable(R"([A-Za-z0-9_.+-]+(/[A-Za-z0-9_.+-]+)*/?)");
                    if (!std::regex_match(literal, portable))
                        fail("Expected a portable quoted literal.");
                    define += ", to: " + nlohmann::json(replacement).dump();
                } else {
                    if (edited && replacement.find('/') != std::string::npos)
                        fail("Expected a quoted relative path.");
                    define += ", to: " + swift(replacement);
                }
            } catch (const std::runtime_error &) {
                fail("Unsupported value for compile definition " + key + " in target " + target + ".");
            }
        }
        settings.push_back(define + ")");
    }
    return settings;
}

} // namespace cmake2spm
