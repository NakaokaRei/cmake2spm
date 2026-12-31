#include "header_dependency_closure.hpp"
#include "files.hpp"

#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace cmake2spm;

namespace {
void check(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}

struct Fixture {
    TempDirectory tmp;
    fs::path directory = fs::canonical(tmp.path) / "include";
    Fixture() { fs::create_directories(directory); }
    void write(std::string_view name, const std::string &text) {
        const auto path = directory / name;
        fs::remove(path);
        create_file(path, text);
    }
    auto plan() const { return flat_c_header_closure(directory, {directory / "api.h"}); }
};

void transitive_support() {
    Fixture f;
    f.write("api.h", "/*\n#include \"private.h\"\n*/\n"
                      "# include \"support.h\" /* dependency */\n"
                      "// #include \"private.h\"\n"
                      "#include <stddef.h>\n"
                      "const char *description=\"#include private.h\";\n");
    f.write("support.h", "#include \\" "\r\n" "\"leaf.h\"\r\n#include <stdint.h>\r\n");
    f.write("leaf.h", "#include \"api.h\"\r\n# /* multiline\ncomment */ include <angle.h>\r\n");
    f.write("angle.h", "/* local angle include */\n# \f include \"leaf.h\"\r\n");
    f.write("private.h", "#define PRIVATE 1\n");
    const auto result = f.plan();
    check(result && *result == std::set<fs::path>{f.directory / "api.h", f.directory / "support.h",
                                                f.directory / "leaf.h", f.directory / "angle.h"},
          "Literal transitive header closure differs");
}

void rejects_unproven() {
    Fixture f;
    for (const auto &text : {"#include \"missing.h\"\n", "#include \"../secret.h\"\n",
                             "#include HEADER_MACRO\n", "#include_next <stdint.h>\n",
                             "#include <../outside.h>\n", "#include \"legacy.inc\"\n",
                             "#import \"private.h\"\n", "?" "?=include \"private.h\"\n",
                             "/* unterminated\n", "#include \"bad.h\n"}) {
        f.write("api.h", text);
        check(!f.plan(), "Unsupported include accepted");
    }
    f.write("real.h", "/* actual */\n");
    fs::create_symlink(f.directory / "real.h", f.directory / "alias.h");
    f.write("api.h", "#include \"alias.h\"\n");
    check(!f.plan(), "Symlinked support header accepted");
    f.write("api.h", "#include <sub/header.h>\n");
    fs::create_directories(f.directory / "sub");
    create_file(f.directory / "sub/header.h", "/* not flat */\n");
    check(!f.plan(), "Nested local dependency accepted");
}
void rejects_unbounded() {
    Fixture f;
    std::string includes;
    for (int i = 0; i < 256; ++i) {
        const auto name = "header" + std::to_string(i) + ".h";
        f.write(name, "/* support */\n");
        includes += "#include \"" + name + "\"\n";
    }
    f.write("api.h", includes);
    check(!f.plan(), "Unbounded header count accepted");
    f.write("api.h", std::string(4 * 1024 * 1024 + 1, ' '));
    check(!f.plan(), "Unbounded header bytes accepted");
    f.write("real.h", "/* support */\n");
    f.write("api.h", "#" + std::string(8192, ' ') + "include \"real.h\"\n");
    check(!f.plan(), "Unbounded preprocessing directive accepted");
}
void nested_entry_proof() {
    Fixture f;
    fs::create_directories(f.directory / "platform");
    f.write("api.h", "#if defined(_WIN32)\n#include \"platform/win.h\"\n"
                      "#else\n#include \"platform/unix.h\"\n#endif\n");
    f.write("platform/win.h", "#include <windows.h>\n#include \"common.h\"\n");
    f.write("platform/unix.h", "#include <unistd.h>\n#include <platform/common.h>\n");
    f.write("platform/common.h", "int api(void);\n");
    const auto plan = [&] { return infer_single_c_entry_header(f.directory); };
    check(plan() == fs::path("api.h"), "Unique nested root not found");
    f.write("platform/other.h", "int separate_api(void);\n");
    check(!plan(), "Unreachable API accepted");
    fs::remove(f.directory / "platform/other.h");
    f.write("other.h", "int separate_api(void);\n");
    check(!plan(), "Multiple top-level headers accepted");
    fs::remove(f.directory / "other.h");
    f.write("platform/unix.h", "#include HEADER_MACRO\n");
    check(!plan(), "Unproven macro include accepted");
    f.write("platform/unix.h", "#include \"../api.h\"\n");
    check(!plan(), "Traversal accepted");
    f.write("platform/unix.h", "#include <platform/common.h>\n");
    f.write("platform/unix.h", "#include <platform/Common.h>\n");
    check(!plan(), "Case mismatch accepted");
    f.write("platform/unix.h", "#include <platform/common.h>\n");
    fs::create_symlink(f.directory / "platform/common.h", f.directory / "platform/link.h");
    check(!plan(), "Symlink accepted");
    fs::remove(f.directory / "platform/link.h");
    f.write("platform/unix.h", "#" + std::string(8192, ' ') + "include <platform/common.h>\n");
    check(!plan(), "Unbounded preprocessing directive accepted");
    f.write("platform/unix.h", "#define HUGE " + std::string(16384, 'x') + "\n#include <platform/common.h>\n");
    check(plan() == fs::path("api.h"), "Long unrelated macro rejected");
    f.write("platform/metadata.txt", "not a header");
    check(!plan(), "Unknown public payload accepted");
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name(argv[1]);
        if (name == "transitive_support") transitive_support();
        else if (name == "nested_entry_proof") nested_entry_proof();
        else if (name == "rejects_unproven") rejects_unproven();
        else if (name == "rejects_unbounded") rejects_unbounded();
        else return 2;
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
