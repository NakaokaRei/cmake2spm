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
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name(argv[1]);
        if (name == "transitive_support") transitive_support();
        else if (name == "rejects_unproven") rejects_unproven();
        else if (name == "rejects_unbounded") rejects_unbounded();
        else return 2;
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
