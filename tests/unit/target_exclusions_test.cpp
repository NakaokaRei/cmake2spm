#include "target_exclusions.hpp"
#include "files.hpp"

#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace cmake2spm;

namespace {
void check(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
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

struct Fixture {
    TempDirectory temporary;
    fs::path root = fs::canonical(temporary.path) / "root";

    Fixture() {
        fs::create_directories(root / "Examples" / "fr.lproj");
        fs::create_directories(root / "src" / "internal");
        fs::create_directories(root / "include");
        fs::create_directory_symlink(root / "Examples", root / "alias");
    }
};

void explicit_exclusions() {
    Fixture f;
    TargetExclusions exclusions(f.root, {"Examples/fr.lproj", "src/internal"}, false);
    check(exclusions.entries() == Strings{"Examples/fr.lproj", "src/internal"}, "Explicit order lost");
    check(exclusions.overlaps("examples"), "Parent overlap ignored");
    check(exclusions.overlaps("EXAMPLES/fr.lproj/strings"), "Case-folded child overlap ignored");
    check(!exclusions.overlaps("Examples2"), "Unrelated path overlapped");
    rejects([&] { exclusions.protect(f.root / "Examples", "runtime resource"); }, "overlaps a runtime resource");
    rejects([&] { exclusions.protect(f.root / "src" / "internal" / "implementation.cpp", "compiled source"); },
            "overlaps a compiled source");
    exclusions.protect(f.root / "src" / "other.cpp", "compiled source");
    exclusions.protect(f.root.parent_path() / "outside", "public header directory");
}

void invalid_exclusions() {
    Fixture f;
    for (const auto &path : Strings{".", "../outside", "src/../include", "missing", "alias", "src/"})
        rejects([&] { TargetExclusions invalid(f.root, {path}, true); }, "existing project-relative directory");
    rejects([&] { TargetExclusions invalid(f.root, {"Examples", "Examples/fr.lproj"}, true); },
            "overlaps a target exclusion");
    rejects([&] { TargetExclusions invalid(f.root, {"Examples", "Examples"}, true); },
            "overlaps a target exclusion");
}

void inferred_localization() {
    Fixture f;
    create_file(f.root / "Examples/fr.lproj/Localizable.strings", "\"text\" = \"value\";\n");
    fs::create_directories(f.root / "vendor/en.lproj");
    create_file(f.root / "vendor/en.lproj/Localizable.strings", "\"text\" = \"value\";\n");
    fs::create_directories(f.root / "mixed/de.lproj");
    create_file(f.root / "mixed/de.lproj/Localizable.strings", "\"text\" = \"value\";\n");
    create_file(f.root / "mixed/de.lproj/input.txt", "data");
    fs::create_directories(f.root / "linked/es.lproj");
    fs::create_symlink(f.root / "vendor/en.lproj/Localizable.strings",
                       f.root / "linked/es.lproj/Localizable.strings");

    TargetExclusions preview(f.root, {}, false, true);
    preview.protect(f.root / "Examples", "CMake resource or source input");
    check(preview.infer_localized_strings("vendor/en.lproj"), "Unreferenced strings should be excluded in preview");
    check(!preview.infer_localized_strings("vendor/en.lproj"), "Duplicate automatic exclusion accepted");
    check(!preview.infer_localized_strings("Examples/fr.lproj"), "Protected localization excluded");
    check(!preview.infer_localized_strings("mixed/de.lproj"), "Mixed localization contents excluded");
    check(!preview.infer_localized_strings("linked/es.lproj"), "Symlinked localization excluded");
    check(!preview.infer_localized_strings("../other.lproj"), "Out-of-tree localization excluded");
    check(preview.entries() == Strings{"vendor/en.lproj"}, "Wrong automatic exclusions");
    check(fs::is_regular_file(f.root / "vendor/en.lproj/Localizable.strings"), "Inference removed source file");
    TargetExclusions disabled(f.root, {}, false);
    check(!disabled.infer_localized_strings("vendor/en.lproj"), "Disabled preview inferred exclusion");
}
void protected_inputs() {
    Fixture f;
    TargetExclusions staged(f.root, {}, true);
    staged.protect(f.root / "include" / "public.h", "public header directory");
    staged.protect(f.root / "Examples" / "fr.lproj" / "strings", "runtime resource");
    staged.protect(f.root.parent_path() / "outside", "runtime resource");
    check(staged.overlaps("include"), "Protected input parent not recorded");
    check(staged.overlaps("examples/fr.lproj"), "Protected resource not recorded");
    check(!staged.overlaps("src"), "Unrelated source considered protected");
    check(!staged.overlaps("outside"), "Outside input incorrectly protected");
    TargetExclusions preview(f.root, {}, false);
    preview.protect(f.root / "include", "public header directory");
    check(!preview.overlaps("include"), "Preview should not track protected inputs without exclusions");
    check(staged.entries().empty(), "Protection emitted a user exclusion");
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view name(argv[1]);
        if (name == "explicit_exclusions") explicit_exclusions();
        else if (name == "invalid_exclusions") invalid_exclusions();
        else if (name == "protected_inputs") protected_inputs();
        else if (name == "inferred_localization") inferred_localization();
        else return 2;
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
