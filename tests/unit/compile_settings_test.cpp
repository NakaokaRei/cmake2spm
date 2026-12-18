#include "compile_settings.hpp"

#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace cmake2spm;

namespace {
void check(bool condition, const char *reason) {
    if (!condition) throw std::runtime_error(reason);
}

template <class Action>
void rejects(Action action, std::string_view expected) {
    try {
        action();
    } catch (const std::runtime_error &error) {
        check(std::string_view(error.what()).find(expected) != std::string_view::npos, error.what());
        return;
    }
    throw std::runtime_error("Expected rejection: " + std::string(expected));
}

void dialects() {
    Strings flags{"-Wall", "-std=gnu++17", "-Werror"};
    validate_compile_standard(true, "17", "SDK");
    check(consume_compile_standard(flags, true, "17", "SDK") == "gnucxx17", "GNU C++17 not preserved");
    check(flags == Strings{"-Wall", "-Werror"}, "non-standard flags changed");
    flags = {"-std=c18"};
    check(consume_compile_standard(flags, false, "17", "SDK") == "c17" && flags.empty(), "ISO C17 alias not mapped");
    flags = {"-std=gnu89"};
    check(consume_compile_standard(flags, false, "90", "SDK") == "gnu90" && flags.empty(), "GNU C90 alias not mapped");
    flags = {"-Wall"};
    check(consume_compile_standard(flags, false, "", "SDK").empty() && flags == Strings{"-Wall"},
          "implicit C standard was changed");
}

void rejected_dialects() {
    rejects([] { validate_compile_standard(true, "23", "SDK"); }, "Expected a C++11");
    rejects([] { validate_compile_standard(false, "23", "SDK"); }, "only supported explicit C standards");
    rejects([] {
        Strings flags{"-std=c++17", "-std=gnu++17"};
        consume_compile_standard(flags, true, "17", "SDK");
    }, "conflicting ISO and GNU dialects");
    rejects([] {
        Strings flags{"-std=gnu11"};
        consume_compile_standard(flags, false, "17", "SDK");
    }, "different C standard");
}

void flag_filtering() {
    Strings flags{"-Wall", "-DLEVEL=3", "-g", "-D", "-Ofast", "-ffast-math", "-Wp,-DX=2"};
    Strings definitions{"READY"};
    consume_definition_flags(flags, definitions);
    check(definitions == Strings{"READY", "LEVEL=3"}, "attached -D flags not extracted");
    check(unmapped_compile_flags(flags, {}, false) == flags, "unrequested omission");
    check(unmapped_compile_flags(flags, {"-D"}, true) == Strings{"-Ofast", "-ffast-math", "-Wp,-DX=2"},
          "semantic or forwarding flags were omitted");
}

void definitions() {
    std::set<std::string> used;
    const CompileDefinitionEdits edits{{"DATA_PATH", R"("data/presets")"}, {"HIDE", std::nullopt},
                                      {"MISSING", "7"}};
    const auto values = render_compile_definitions(
        {"LEVEL=3", "LEVEL=3", "DATA_PATH=\"/temporary/data\"", "HIDE=1", "READY"}, edits, "SDK", used);
    check(values == Strings{R"(.define("LEVEL", to: "3"))", R"(.define("DATA_PATH", to: "\"data/presets\""))",
                            R"(.define("READY"))"}, "definition values or order changed");
    check(used == std::set<std::string>{"DATA_PATH", "HIDE"}, "unmatched edits counted as applied");
}

void rejected_definitions() {
    std::set<std::string> used;
    rejects([&] { render_compile_definitions({"DUP=1", "DUP=2"}, {{"DUP", "3"}}, "SDK", used); },
            "Conflicting definitions for macro: DUP");
    rejects([&] { render_compile_definitions({"not-valid=1"}, {}, "SDK", used); }, "Invalid macro");
    rejects([&] { render_compile_definitions({"PATH=1"}, {{"PATH", R"("/absolute")"}}, "SDK", used); },
            "Unsupported value for compile definition PATH in target SDK.");
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name(argv[1]);
        if (name == "dialects") dialects();
        else if (name == "rejected_dialects") rejected_dialects();
        else if (name == "flag_filtering") flag_filtering();
        else if (name == "definitions") definitions();
        else if (name == "rejected_definitions") rejected_definitions();
        else return 2;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
