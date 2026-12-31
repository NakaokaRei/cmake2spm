#!/bin/sh
set -eu
demo=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
example="$demo/examples/01-c-adder"
bin=${CMAKE2SPM_BIN:-"$demo/build/cmake2spm"}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/CAdder" "$work/Consumer" "$work/no-cmake"
printf '#!/bin/sh\necho "SwiftPM attempted to run CMake" >&2\nexit 99\n' > "$work/no-cmake/cmake"
chmod +x "$work/no-cmake/cmake"
cp -R "$example/CAdder/CMakeLists.txt" "$example/CAdder/include" "$example/CAdder/src" "$work/CAdder/"
cp -R "$example/Consumer/Package.swift" "$example/Consumer/Sources" "$work/Consumer/"
printf '\ntarget_compile_options(CAdder PRIVATE -DRAW_DEFINITION=42)\n' >> "$work/CAdder/CMakeLists.txt"
printf '\n#if !defined(RAW_DEFINITION) || RAW_DEFINITION != 42\n#error missing forwarded definition\n#endif\n' >> "$work/CAdder/src/adder.c"
"$bin" "$work/CAdder" CAdder --headers include
grep -F '.define("RAW_DEFINITION", to: "42")' "$work/CAdder/Package.swift" >/dev/null
grep -F '.define("ADDER_BIAS", to: "1")' "$work/CAdder/Package.swift" >/dev/null
if "$bin" "$work/CAdder" CAdder --headers include; then
    echo 'Generator should refuse to overwrite Package.swift' >&2
    exit 1
fi
# Regenerate the checked-in manifest in a separate staging root. Only the
# named regular file is excluded; the original package remains untouched.
"$bin" "$work/CAdder" CAdder --headers include --stage-exclude Package.swift --stage-dir "$work/staged-cadder"
cmp "$work/CAdder/Package.swift" "$work/staged-cadder/Package.swift"
ln -s Package.swift "$work/CAdder/alias.swift"
if "$bin" "$work/CAdder" CAdder --headers include --stage-exclude alias.swift --print-manifest >"$work/alias.swift.log" 2>&1; then
    echo 'Stage exclusion must reject symlink files' >&2
    exit 1
fi
grep -F 'must name an existing file or directory inside the project without symlinks' "$work/alias.swift.log" >/dev/null
rm "$work/CAdder/alias.swift"
if "$bin" "$work/CAdder" CAdder --headers include --stage-exclude Package.swift --stage-exclude src/adder.c --stage-dir "$work/missing-source" >"$work/missing-source.log" 2>&1; then
    echo 'A required CMake source cannot be excluded and still converted' >&2
    exit 1
fi
test ! -e "$work/missing-source"

if cmake --version | awk -F '[ .]+' 'NR == 1 { exit !($3 > 4 || ($3 == 4 && $4 >= 5)) }'; then
    "$bin" "$work/CAdder" CAdder --auto-headers --print-manifest > "$work/auto.swift"
    cmp "$work/auto.swift" "$work/CAdder/Package.swift"
    mkdir -p "$work/AutoHeaders/include" "$work/AutoHeaders/other" "$work/outside"
    cp "$example/CAdder/src/adder.c" "$work/AutoHeaders/adder.c"
    ln -s include "$work/AutoHeaders/alias"
    cat > "$work/AutoHeaders/base.txt" <<'CMAKE'
cmake_minimum_required(VERSION 4.2)
project(AutoHeaders LANGUAGES C)
add_library(AutoHeaders STATIC adder.c)
CMAKE
    reject_auto_headers() {
        cp "$work/AutoHeaders/base.txt" "$work/AutoHeaders/CMakeLists.txt"
        printf '%s\n' "$1" >> "$work/AutoHeaders/CMakeLists.txt"
        if "$bin" "$work/AutoHeaders" AutoHeaders --auto-headers >"$work/auto.log" 2>&1; then
            echo "Auto headers should reject: $1" >&2
            exit 1
        fi
        grep -F "$2" "$work/auto.log" >/dev/null || { cat "$work/auto.log" >&2; exit 1; }
        test ! -e "$work/AutoHeaders/Package.swift"
    }
    reject_auto_headers 'target_include_directories(AutoHeaders PRIVATE include)' 'no public include directory'
    reject_auto_headers 'target_include_directories(AutoHeaders PUBLIC include other)' 'multiple public include directories'
    reject_auto_headers 'target_include_directories(AutoHeaders INTERFACE ../outside)' 'below the source directory'
    reject_auto_headers 'target_include_directories(AutoHeaders INTERFACE .)' 'below the source directory'
    reject_auto_headers 'target_include_directories(AutoHeaders INTERFACE "${CMAKE_BINARY_DIR}")' 'below the source directory'
    reject_auto_headers 'target_include_directories(AutoHeaders INTERFACE alias)' 'cannot follow a symlink'
    reject_auto_headers 'target_include_directories(AutoHeaders INTERFACE missing)' 'existing public include directory'
    reject_auto_headers 'target_include_directories(AutoHeaders SYSTEM INTERFACE include)' 'system or language-specific public includes'
    if "$bin" "$work/CAdder" CAdder --auto-headers --headers include --print-manifest >/dev/null 2>&1; then
        echo 'Auto headers cannot be combined with explicit headers' >&2
        exit 1
    fi
fi
mkdir -p "$work/SystemZlib/include"
printf 'const char *system_version(void);\n' > "$work/SystemZlib/include/version.h"
printf '#include <zlib.h>\nconst char *system_version(void) { return zlibVersion(); }\n' > "$work/SystemZlib/version.c"
cat > "$work/SystemZlib/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 4.2)
project(SystemZlib LANGUAGES C)
find_package(ZLIB MODULE REQUIRED)
add_library(SystemZlib STATIC version.c)
target_link_libraries(SystemZlib PRIVATE ZLIB::ZLIB)
CMAKE
if "$bin" "$work/SystemZlib" SystemZlib --headers include >"$work/zlib.log" 2>&1; then
    echo 'An imported zlib dependency must be explicitly mapped' >&2
    exit 1
fi
grep -F 'Unsupported imported CMake dependency: ZLIB::ZLIB' "$work/zlib.log" >/dev/null
test ! -e "$work/SystemZlib/Package.swift"
"$bin" "$work/SystemZlib" SystemZlib --headers include --system-zlib --print-manifest >"$work/zlib.swift"
test "$(grep -Fc '.linkedLibrary("z")' "$work/zlib.swift")" -eq 1
mkdir "$work/unrelated"
printf '%s\n' 'target_include_directories(SystemZlib SYSTEM PRIVATE "../unrelated")' >> "$work/SystemZlib/CMakeLists.txt"
if "$bin" "$work/SystemZlib" SystemZlib --headers include --system-zlib >"$work/zlib.log" 2>&1; then
    echo 'The zlib mapping must not waive unrelated include checks' >&2
    exit 1
fi
grep -F 'External or system include directories are not supported' "$work/zlib.log" >/dev/null
test ! -e "$work/SystemZlib/Package.swift"
if "$bin" "$work/CAdder" CAdder --headers include --system-zlib --print-manifest >"$work/zlib.log" 2>&1; then
    echo 'An unused zlib mapping should be rejected' >&2
    exit 1
fi
grep -F 'does not link an imported ZLIB::ZLIB' "$work/zlib.log" >/dev/null
cat > "$work/SystemZlib/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 4.2)
project(SystemZlib LANGUAGES C)
add_library(ZLIB::ZLIB UNKNOWN IMPORTED)
set_target_properties(ZLIB::ZLIB PROPERTIES IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/libfake.a")
add_library(SystemZlib STATIC version.c)
target_link_libraries(SystemZlib PRIVATE ZLIB::ZLIB)
CMAKE
if "$bin" "$work/SystemZlib" SystemZlib --headers include --system-zlib >"$work/zlib.log" 2>&1; then
    echo 'An arbitrary imported target named ZLIB::ZLIB must not be mapped' >&2
    exit 1
fi
grep -F 'Unsupported imported CMake dependency: ZLIB::ZLIB' "$work/zlib.log" >/dev/null
test ! -e "$work/SystemZlib/Package.swift"
if cmake --version | awk -F '[ .]+' 'NR == 1 { exit !($3 > 4 || ($3 == 4 && $4 >= 5)) }'; then
    mkdir -p "$work/PackageClient/include" "$work/FoundFoo/include" "$work/map-unrelated"
    printf 'int client(void);\n' > "$work/PackageClient/include/client.h"
    printf '#include <foo.h>\nint client(void) { return foo(); }\n' > "$work/PackageClient/client.c"
    printf 'int foo(void);\n' > "$work/FoundFoo/include/foo.h"
    cat > "$work/FoundFoo/FooConfig.cmake" <<'CMAKE'
add_library(Foo::Foo STATIC IMPORTED)
set_target_properties(Foo::Foo PROPERTIES
  IMPORTED_LOCATION "${CMAKE_CURRENT_LIST_DIR}/libfoo.a"
  INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_LIST_DIR}/include")
CMAKE
    cat > "$work/PackageClient/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 4.2)
project(PackageClient LANGUAGES C)
find_package(Foo CONFIG REQUIRED)
add_library(PackageClient STATIC client.c)
target_include_directories(PackageClient PUBLIC include)
target_link_libraries(PackageClient PRIVATE Foo::Foo)
CMAKE
    printf '%s\n' '{"Foo::Foo":{"url":"https://example.com/acme/foo-source.git","version":"1.2.3","product":"CFoo"}}' > "$work/packages.json"
    mapped_client() {
        "$bin" "$work/PackageClient" PackageClient --headers include --package-map "$work/packages.json" "-DFoo_DIR=$work/FoundFoo" "$@"
    }
    reject_mapping() {
        if mapped_client >"$work/package-error.log" 2>&1; then
            echo "Package mapping should fail: $1" >&2
            exit 1
        fi
        grep -F "$1" "$work/package-error.log" >/dev/null || { cat "$work/package-error.log" >&2; exit 1; }
        test ! -e "$work/PackageClient/Package.swift"
    }
    mapped_client --print-manifest > "$work/mapped.swift"
    grep -F '.package(url: "https://example.com/acme/foo-source.git", exact: "1.2.3")' "$work/mapped.swift" >/dev/null
    grep -F '.product(name: "CFoo", package: "foo-source")' "$work/mapped.swift" >/dev/null
    if grep -F "$work/FoundFoo" "$work/mapped.swift"; then
        echo 'Packaged include provenance must not leak absolute configure-time paths' >&2
        exit 1
    fi
    cp "$work/packages.json" "$work/good-packages.json"
    sed 's/1\.2\.3/main/' "$work/good-packages.json" > "$work/packages.json"
    reject_mapping 'requires an exact MAJOR.MINOR.PATCH version'
    sed 's/Foo::Foo/Other::Other/' "$work/good-packages.json" > "$work/packages.json"
    reject_mapping 'Unsupported imported CMake dependency: Foo::Foo'
    printf '%s\n' '{"Foo::Foo":{"url":"https://example.com/foo","version":"1.0.0","version":"2.0.0","product":"CFoo"}}' > "$work/packages.json"
    reject_mapping 'Duplicate key in --package-map JSON'
    cp "$work/good-packages.json" "$work/packages.json"
    cp "$work/PackageClient/CMakeLists.txt" "$work/package-client-good.txt"
    printf '%s\n' 'target_include_directories(PackageClient PRIVATE "../map-unrelated")' >> "$work/PackageClient/CMakeLists.txt"
    reject_mapping 'External or system include directories are not supported'
    cp "$work/package-client-good.txt" "$work/PackageClient/CMakeLists.txt"
    printf '%s\n' 'set_property(TARGET Foo::Foo PROPERTY INTERFACE_LINK_LIBRARIES m)' >> "$work/FoundFoo/FooConfig.cmake"
    reject_mapping 'Mapped CMake target must be a leaf imported library'
fi
mkdir "$work/BadTarget"
cp -R "$example/CAdder/CMakeLists.txt" "$example/CAdder/include" "$example/CAdder/src" "$work/BadTarget/"
printf '\nadd_custom_target(generate_placeholder)\nadd_dependencies(CAdder generate_placeholder)\n' >> "$work/BadTarget/CMakeLists.txt"
if "$bin" "$work/BadTarget" CAdder --headers include >"$work/bad.log" 2>&1; then
    echo 'Generator should reject a build-only dependency' >&2
    exit 1
fi
grep -E 'Custom or object build inputs|Unsupported non-link build dependency' "$work/bad.log" >/dev/null
test ! -e "$work/BadTarget/Package.swift"
mkdir "$work/Conflict"
cp -R "$example/CAdder/CMakeLists.txt" "$example/CAdder/include" "$example/CAdder/src" "$work/Conflict/"
printf '\ntarget_compile_options(CAdder PRIVATE -DADDER_BIAS=2)\n' >> "$work/Conflict/CMakeLists.txt"
if "$bin" "$work/Conflict" CAdder --headers include >"$work/conflict.log" 2>&1; then
    echo 'Generator should reject conflicting compile definitions' >&2
    exit 1
fi
grep -F 'Conflicting definitions for macro: ADDER_BIAS' "$work/conflict.log" >/dev/null
test ! -e "$work/Conflict/Package.swift"
mkdir "$work/Reserved"
printf 'preserve me\n' > "$work/Reserved/keep"
if "$bin" "$work/BadTarget" CAdder --headers include --stage-dir "$work/Reserved" >"$work/stage.log" 2>&1; then
    echo 'Generator should not overwrite an existing staging destination' >&2
    exit 1
fi
grep -F 'must be a new directory' "$work/stage.log" >/dev/null
grep -Fx 'preserve me' "$work/Reserved/keep" >/dev/null
if "$bin" "$work/BadTarget" CAdder --headers include --stage-dir "$work/BadTarget/new" >"$work/stage.log" 2>&1; then
    echo 'Generator should reject staging inside the original checkout' >&2
    exit 1
fi
test ! -e "$work/BadTarget/new"
mkdir "$work/MixedC99"
cp -R "$example/CAdder/CMakeLists.txt" "$example/CAdder/include" "$example/CAdder/src" "$work/MixedC99/"
printf 'int dependency_value(void) { return 42; }\n' > "$work/MixedC99/src/dependency.c"
cat >> "$work/MixedC99/CMakeLists.txt" <<'CMAKE'
add_library(Dependency STATIC src/dependency.c)
target_link_libraries(CAdder PRIVATE Dependency)
set_target_properties(CAdder PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
CMAKE
if "$bin" "$work/MixedC99" CAdder --headers include >"$work/c-standard.log" 2>&1; then
    echo 'Generator should not change the modes of linked C targets' >&2
    exit 1
fi
grep -F 'cannot mix explicit and implicit C modes' "$work/c-standard.log" >/dev/null
test ! -e "$work/MixedC99/Package.swift"
cat >> "$work/MixedC99/CMakeLists.txt" <<'CMAKE'
set_target_properties(Dependency PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS ON)
CMAKE
if "$bin" "$work/MixedC99" CAdder --headers include >"$work/c-standard.log" 2>&1; then
    echo 'Generator should not mix ISO C99 and GNU C99 across targets' >&2
    exit 1
fi
grep -F 'requires a single C dialect' "$work/c-standard.log" >/dev/null
test ! -e "$work/MixedC99/Package.swift"
mkdir -p "$work/MixedCxx/include"
cat > "$work/MixedCxx/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 4.2)
project(MixedCxx LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_library(GNU STATIC gnu.cpp)
set_target_properties(GNU PROPERTIES CXX_EXTENSIONS ON)
add_library(ISO STATIC iso.cpp)
set_target_properties(ISO PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(ISO PRIVATE GNU)
CMAKE
printf 'int iso() { return 42; }\n' > "$work/MixedCxx/iso.cpp"
printf 'int gnu() { return 42; }\n' > "$work/MixedCxx/gnu.cpp"
printf 'int iso();\n' > "$work/MixedCxx/include/iso.h"
if "$bin" "$work/MixedCxx" ISO --headers include >"$work/cxx-standard.log" 2>&1; then
    echo 'Generator should not mix ISO and GNU C++ modes across targets' >&2
    exit 1
fi
grep -F 'requires a single C++ standard and dialect' "$work/cxx-standard.log" >/dev/null
test ! -e "$work/MixedCxx/Package.swift"
mkdir -p "$work/IsoC90/include"
cat > "$work/IsoC90/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 4.2)
project(IsoC90 LANGUAGES C)
add_library(IsoC90 STATIC answer.c)
set_target_properties(IsoC90 PROPERTIES C_STANDARD 90 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
CMAKE
printf 'int answer(void) { return 42; }\n' > "$work/IsoC90/answer.c"
printf 'int answer(void);\n' > "$work/IsoC90/include/answer.h"
"$bin" "$work/IsoC90" IsoC90 --headers include
grep -F 'cLanguageStandard: .c90' "$work/IsoC90/Package.swift" >/dev/null
swift build --package-path "$work/IsoC90"
# Discovery must inventory the configured copy, not run configure on the caller's tree.
mkdir -p "$work/Discovery/project"
cat > "$work/Discovery/project/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 4.2)
project(Discovery LANGUAGES C)
file(WRITE "${CMAKE_CURRENT_SOURCE_DIR}/configure-write" "only in the disposable copy")
option(ENABLE_SECOND "Include a second static library" OFF)
add_library(First STATIC main.c)
add_executable(Tool main.c)
if(ENABLE_SECOND)
    add_library(Second STATIC main.c)
endif()
CMAKE
printf 'int main(void) { return 0; }\n' > "$work/Discovery/project/main.c"
printf 'leave this alone\n' > "$work/Discovery/Package.swift"
mkdir "$work/Discovery/optional"
ln -s nowhere "$work/Discovery/optional/not-a-file"
"$bin" "$work/Discovery" --list-targets --cmake-source project --stage-exclude optional/ -DENABLE_SECOND=ON \
    >"$work/targets.txt" 2>"$work/targets.log"
printf 'First\tSTATIC_LIBRARY\nSecond\tSTATIC_LIBRARY\nTool\tEXECUTABLE\n' >"$work/expected.txt"
cmp "$work/targets.txt" "$work/expected.txt"
grep -Fx 'leave this alone' "$work/Discovery/Package.swift" >/dev/null
test ! -e "$work/Discovery/project/configure-write"
test ! -e "$work/Discovery/SwiftPMHeaders"
if "$bin" "$work/Discovery" --list-targets --cmake-source ../CAdder >"$work/targets.txt" 2>"$work/targets.log"; then
    echo 'Discovery should not configure a source outside the project' >&2
    exit 1
fi
test ! -s "$work/targets.txt"
grep -F 'relative CMake directory inside the project' "$work/targets.log" >/dev/null
if "$bin" "$work/Discovery" --list-targets --cmake-source project --stage-exclude ../CAdder >"$work/targets.txt" 2>"$work/targets.log"; then
    echo 'Discovery should reject an exclusion outside the project' >&2
    exit 1
fi
test ! -s "$work/targets.txt"
grep -F 'must name an existing file or directory inside the project' "$work/targets.log" >/dev/null
test -L "$work/Discovery/optional/not-a-file"
if "$bin" "$work/Discovery" --list-targets --headers include >"$work/targets.txt" 2>"$work/targets.log"; then
    echo 'Discovery should reject conversion-only options' >&2
    exit 1
fi
grep -F 'accepts only PROJECT' "$work/targets.log" >/dev/null
for dialect in 11 17; do
    package="$work/Gnu$dialect"
    mkdir -p "$package/include"
    cat > "$package/CMakeLists.txt" <<CMAKE
cmake_minimum_required(VERSION 4.2)
project(GnuC LANGUAGES C)
add_library(GnuC STATIC answer.c)
set_target_properties(GnuC PROPERTIES C_STANDARD $dialect C_STANDARD_REQUIRED ON C_EXTENSIONS ON)
CMAKE
    printf '_Static_assert(__STDC_VERSION__ / 100 - 2000 == %s, "wrong standard");\nint answer(void) { typeof(42) value = 42; return value; }\n' "$dialect" > "$package/answer.c"
    printf 'int answer(void);\n' > "$package/include/answer.h"
    "$bin" "$package" GnuC --headers include
    grep -F "cLanguageStandard: .gnu$dialect" "$package/Package.swift" >/dev/null
    swift build --package-path "$package"
done
mkdir -p "$work/Preview/include"
cat > "$work/Preview/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 4.2)
project(Preview LANGUAGES C)
file(WRITE "${CMAKE_CURRENT_SOURCE_DIR}/configure-write" "temporary copy")
add_library(Preview STATIC answer.c)
CMAKE
printf 'int answer(void) { return 42; }\n' > "$work/Preview/answer.c"
printf 'int answer(void);\n' > "$work/Preview/include/answer.h"
printf 'existing manifest\n' > "$work/Preview/Package.swift"
"$bin" "$work/Preview" Preview --headers include --print-manifest \
    >"$work/preview.swift" 2>"$work/preview.log"
head -n 1 "$work/preview.swift" | grep -Fx '// swift-tools-version: 5.9' >/dev/null
grep -Fx 'existing manifest' "$work/Preview/Package.swift" >/dev/null
test ! -e "$work/Preview/configure-write"
test ! -e "$work/Preview/SwiftPMHeaders"
mkdir "$work/Preview/SwiftPMHeaders"
printf 'keep this module map\n' > "$work/Preview/SwiftPMHeaders/module.modulemap"
"$bin" "$work/Preview" Preview --header include/answer.h --print-manifest \
    >"$work/preview-module.swift" 2>"$work/preview.log"
grep -F 'publicHeadersPath: "SwiftPMHeaders"' "$work/preview-module.swift" >/dev/null
grep -Fx 'keep this module map' "$work/Preview/SwiftPMHeaders/module.modulemap" >/dev/null
if "$bin" "$work/Preview" Preview --headers include --print-manifest \
    --stage-dir "$work/PreviewOutput" >"$work/rejected.swift" 2>"$work/preview.log"; then
    echo 'Preview should not be combined with a persistent staged output' >&2
    exit 1
fi
test ! -e "$work/PreviewOutput"
test ! -s "$work/rejected.swift"
mkdir -p "$work/GeneratedCopy/include"
cat > "$work/GeneratedCopy/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 4.2)
project(GeneratedCopy LANGUAGES C)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/real/config.h" "#define GENERATED_VALUE 42\n")
file(CREATE_LINK "${CMAKE_CURRENT_BINARY_DIR}/real/config.h"
                 "${CMAKE_CURRENT_BINARY_DIR}/linked.h" SYMBOLIC)
file(CREATE_LINK "${CMAKE_CURRENT_BINARY_DIR}/real"
                 "${CMAKE_CURRENT_BINARY_DIR}/linked-dir" SYMBOLIC)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/ready.c" "int value(void) { return 42; }\n")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/unused.c" "int unused(void) { return 0; }\n")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/later.c"
    COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/later.c")
add_library(GeneratedCopy STATIC "${CMAKE_CURRENT_BINARY_DIR}/ready.c")
CMAKE
printf 'int value(void);\n' > "$work/GeneratedCopy/include/value.h"
generated() {
    "$bin" "$work/GeneratedCopy" GeneratedCopy --headers include --stage-dir "$work/GeneratedOutput" "$@"
}
reject_generated() {
    diagnostic=$1
    shift
    if generated "$@" >"$work/generated.log" 2>&1; then
        echo 'Generator should reject an unsupported generated input' >&2
        exit 1
    fi
    grep -F "$diagnostic" "$work/generated.log" >/dev/null
    test ! -e "$work/GeneratedOutput"
}
reject_generated 'Generated input is not an explicitly staged header or C source'
reject_generated 'Missing configure-generated source or source is a symlink' --generated-source later.c
reject_generated 'not compiled by the selected target graph' --generated-source ready.c --generated-source unused.c
reject_generated 'Expected a relative configure-generated C or C++ source file' --generated-source ../ready.c
printf '/* original file */\n' > "$work/GeneratedCopy/ready.c"
reject_generated 'would overwrite or follow a staged input' --generated-source ready.c
grep -Fx '/* original file */' "$work/GeneratedCopy/ready.c" >/dev/null
rm "$work/GeneratedCopy/ready.c"
reject_generated 'Generated header must not follow a symlink' --generated-header linked.h
reject_generated 'Generated header must not follow a symlink' --generated-header linked-dir/config.h
generated --generated-source ready.c --generated-header real/config.h
grep -Fx '#define GENERATED_VALUE 42' "$work/GeneratedOutput/real/config.h" >/dev/null
test ! -e "$work/GeneratedCopy/real"
test ! -e "$work/GeneratedCopy/ready.c"
test ! -e "$work/GeneratedCopy/Package.swift"
grep -F 'sources: ["ready.c"]' "$work/GeneratedOutput/Package.swift" >/dev/null
rm "$work/GeneratedOutput/CMakeLists.txt"
PATH="$work/no-cmake:$PATH" swift build --package-path "$work/GeneratedOutput"
mkdir -p "$work/ObjectGraph/include"
cat > "$work/ObjectGraph/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 4.2)
project(ObjectGraph LANGUAGES C)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
add_library(Parts OBJECT part.c)
target_compile_definitions(Parts PRIVATE PART_VALUE=42)
add_library(Aggregate STATIC aggregate.c $<TARGET_OBJECTS:Parts>)
if(ADD_UNOWNED_OBJECT)
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/unowned.o" PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)
    target_sources(Aggregate PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/unowned.o")
endif()
CMAKE
printf 'int part(void) { return PART_VALUE; }\n' > "$work/ObjectGraph/part.c"
printf 'int part(void);\nint answer(void) { return part(); }\n' > "$work/ObjectGraph/aggregate.c"
printf 'int answer(void);\n' > "$work/ObjectGraph/include/answer.h"
if "$bin" "$work/ObjectGraph" Parts --headers include >"$work/objects.log" 2>&1; then
    echo 'Generator should not export a CMake object-only product' >&2
    exit 1
fi
grep -F 'Only static and standalone shared libraries can be converted as products.' "$work/objects.log" >/dev/null
if "$bin" "$work/ObjectGraph" Aggregate --headers include -DADD_UNOWNED_OBJECT=ON >"$work/objects.log" 2>&1; then
    echo 'Generator should reject object files not owned by an object dependency' >&2
    exit 1
fi
grep -E 'Unowned object file is not supported|Unsupported link relationship' "$work/objects.log" >/dev/null
test ! -e "$work/ObjectGraph/Package.swift"
"$bin" "$work/ObjectGraph" Aggregate --headers include
grep -F 'dependencies: ["Parts"]' "$work/ObjectGraph/Package.swift" >/dev/null
grep -F '.define("PART_VALUE", to: "42")' "$work/ObjectGraph/Package.swift" >/dev/null
rm "$work/ObjectGraph/CMakeLists.txt"
PATH="$work/no-cmake:$PATH" swift build --package-path "$work/ObjectGraph"
mkdir -p "$work/SharedReject/include"
cat > "$work/SharedReject/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 4.2)
project(SharedReject LANGUAGES C)
add_library(SharedReject SHARED main.c)
target_link_options(SharedReject PRIVATE -Wl,--cmake2spm-test-option)
CMAKE
printf 'int answer(void) { return 42; }\n' > "$work/SharedReject/main.c"
printf 'int answer(void);\n' > "$work/SharedReject/include/answer.h"
if "$bin" "$work/SharedReject" SharedReject --headers include >"$work/shared.log" 2>&1; then
    echo 'Generator should reject unsupported shared linker options' >&2
    exit 1
fi
grep -F 'Unsupported shared link flag: -Wl,--cmake2spm-test-option' "$work/shared.log" >/dev/null
test ! -e "$work/SharedReject/Package.swift"
sed '/target_link_options/d' "$work/SharedReject/CMakeLists.txt" > "$work/project.cmake"
mv "$work/project.cmake" "$work/SharedReject/CMakeLists.txt"
cat >> "$work/SharedReject/CMakeLists.txt" <<'CMAKE'
add_library(Dependency STATIC dependency.c)
target_link_libraries(SharedReject PRIVATE Dependency)
CMAKE
printf 'int dependency(void) { return 42; }\n' > "$work/SharedReject/dependency.c"
if "$bin" "$work/SharedReject" SharedReject --headers include >"$work/shared.log" 2>&1; then
    echo 'Generator should reject dependencies of a shared library' >&2
    exit 1
fi
grep -F 'Shared libraries must be the sole target' "$work/shared.log" >/dev/null
test ! -e "$work/SharedReject/Package.swift"
mkdir -p "$work/NestedStage/cmake" "$work/NestedStage/include"
cat > "$work/NestedStage/cmake/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 4.2)
project(NestedStage LANGUAGES C)
file(WRITE "${CMAKE_CURRENT_SOURCE_DIR}/configure-write" "copy only")
add_library(NestedStage STATIC ../answer.c)
CMAKE
printf 'int answer(void) { return 42; }\n' > "$work/NestedStage/answer.c"
printf 'int answer(void);\n' > "$work/NestedStage/include/answer.h"
if "$bin" "$work/NestedStage" NestedStage --headers include --cmake-source ../CAdder \
    --stage-dir "$work/EscapedStage" > "$work/nested-stage.log" 2>&1; then
    echo 'Staged conversion should not configure outside the original project' >&2
    exit 1
fi
grep -F 'relative CMake directory inside the project' "$work/nested-stage.log" >/dev/null
test ! -e "$work/EscapedStage"
"$bin" "$work/NestedStage" NestedStage --headers include --cmake-source cmake --stage-dir "$work/NestedOutput"
test ! -e "$work/NestedStage/cmake/configure-write"
test ! -e "$work/NestedStage/Package.swift"
test -f "$work/NestedOutput/cmake/configure-write"
grep -F 'sources: ["answer.c"]' "$work/NestedOutput/Package.swift" >/dev/null
rm "$work/NestedOutput/cmake/CMakeLists.txt"
PATH="$work/no-cmake:$PATH" swift build --package-path "$work/NestedOutput"
mkdir -p "$work/Configurations/include"
cat > "$work/Configurations/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 4.2)
project(Configurations LANGUAGES C)
add_library(Configurations STATIC answer.c)
target_compile_definitions(Configurations PRIVATE
    "$<$<CONFIG:Alpha>:ANSWER=7>"
    "$<$<CONFIG:Beta>:ANSWER=42>"
)
if(NOT CMAKE_CONFIGURATION_TYPES)
    message(FATAL_ERROR "Expected a multi-config generator")
endif()
CMAKE
printf '#if ANSWER != 42\n#error unexpected snapshot\n#endif\nint answer(void) { return ANSWER; }\n' > "$work/Configurations/answer.c"
printf 'int answer(void);\n' > "$work/Configurations/include/answer.h"
multi() {
    CMAKE_GENERATOR="Ninja Multi-Config" "$bin" "$work/Configurations" "-DCMAKE_CONFIGURATION_TYPES=Alpha;Beta" "$@"
}
if multi Configurations --headers include >"$work/config.log" 2>&1; then
    echo 'Generator should not guess which configuration to use' >&2
    exit 1
fi
grep -F 'Multiple CMake configurations; specify --configuration. Available: Alpha, Beta' "$work/config.log" >/dev/null
if multi Configurations --headers include --configuration Release >"$work/config.log" 2>&1; then
    echo 'Generator should not fall back to a different configuration' >&2
    exit 1
fi
grep -F 'CMake configuration not found: Release. Available: Alpha, Beta' "$work/config.log" >/dev/null
test ! -e "$work/Configurations/Package.swift"
printf 'Configurations\tSTATIC_LIBRARY\n' > "$work/config-expected.txt"
multi --list-targets --configuration Beta >"$work/config-targets.txt" 2>"$work/config.log"
cmp "$work/config-expected.txt" "$work/config-targets.txt"
multi Configurations --headers include --configuration Beta
grep -F '.define("ANSWER", to: "42")' "$work/Configurations/Package.swift" >/dev/null
if grep -F '.define("ANSWER", to: "7")' "$work/Configurations/Package.swift" >/dev/null; then
    echo 'Settings from an unselected configuration leaked into the manifest' >&2
    exit 1
fi
rm "$work/Configurations/CMakeLists.txt"
PATH="$work/no-cmake:$PATH" swift build --package-path "$work/Configurations"
mv "$work/CAdder/CMakeLists.txt" "$work/original-CMakeLists.txt"
PATH="$work/no-cmake:$PATH" swift build --package-path "$work/CAdder"
result=$(PATH="$work/no-cmake:$PATH" swift run --package-path "$work/Consumer" Consumer)
test "$result" = "42"
printf 'Swift consumer linked the C library and returned %s\n' "$result"


mkdir -p "$work/ExecGraph"
cat > "$work/ExecGraph/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 4.2)
project(ExecGraph LANGUAGES C)
add_executable(Tool main.c)
add_library(Lib STATIC library.c)
add_executable(LinkedTool linked.c)
target_link_libraries(LinkedTool PRIVATE Lib)
if(EXTRA_LINK_OPTION)
    target_link_options(Tool PRIVATE "-fuse-ld=unrecognized")
endif()
if(EXTRA_SYSTEM_LIBRARY)
    target_link_libraries(Tool PRIVATE m)
endif()
if(EXTRA_TRANSITIVE_DEP)
    add_library(deep-lib STATIC deep.c)
    target_link_libraries(Lib PRIVATE deep-lib)
endif()
if(EXTENDED_CHAIN)
    add_library(Deeper STATIC deeper.c)
    target_link_libraries(deep-lib PRIVATE Deeper)
endif()
if(BRANCH)
    add_library(Sibling STATIC deeper.c)
    target_link_libraries(Lib PRIVATE Sibling)
endif()
CMAKE
printf 'int main(void) { return 0; }\n' > "$work/ExecGraph/main.c"
printf 'int answer(void) { return 42; }\n' > "$work/ExecGraph/library.c"
printf 'int answer(void); int main(void) { return answer() != 42; }\n' > "$work/ExecGraph/linked.c"
printf 'int deep(void) { return 1; }\n' > "$work/ExecGraph/deep.c"
printf 'int deeper(void) { return 2; }\n' > "$work/ExecGraph/deeper.c"
reject_exe() {
    diagnostic=$1
    shift
    if "$bin" "$work/ExecGraph" "$@" --executable --stage-dir "$work/ExecOut" >"$work/exec.log" 2>&1; then
        echo "Unexpected executable conversion: $*" >&2
        exit 1
    fi
    grep -F -- "$diagnostic" "$work/exec.log" >/dev/null
    test ! -e "$work/ExecOut"
}
reject_exe '--executable requires a CMake EXECUTABLE target.' Lib
reject_exe 'does not accept public header options' Tool --header main.h
reject_exe 'does not accept extra linker libraries' Tool --link-library m
reject_exe 'Unsupported executable link flag' Tool -DEXTRA_LINK_OPTION=ON
reject_exe 'requires an in-tree static dependency' Tool -DEXTRA_SYSTEM_LIBRARY=ON
reject_exe 'must form one non-branching chain' LinkedTool -DEXTRA_TRANSITIVE_DEP=ON -DBRANCH=ON
reject_exe 'Invalid or duplicate SwiftPM target name' LinkedTool -DEXTRA_TRANSITIVE_DEP=ON --module-name deep_lib
"$bin" "$work/ExecGraph" Tool --executable --print-manifest >"$work/tool.swift"
grep -F '.executableTarget(' "$work/tool.swift" >/dev/null
test ! -e "$work/ExecGraph/Package.swift"
"$bin" "$work/ExecGraph" Tool --executable --stage-dir "$work/Standalone"
cmp "$work/tool.swift" "$work/Standalone/Package.swift"
"$bin" "$work/ExecGraph" LinkedTool --executable --stage-dir "$work/ExecOut"
grep -F 'dependencies: ["Lib"]' "$work/ExecOut/Package.swift" >/dev/null
sed 's/return 42;/return deep() + 41;/' "$work/ExecGraph/library.c" > "$work/rewrite.c"
printf 'int deep(void);\n' > "$work/ExecGraph/library.c"
cat "$work/rewrite.c" >> "$work/ExecGraph/library.c"
"$bin" "$work/ExecGraph" LinkedTool --executable --stage-dir "$work/Chain" -DEXTRA_TRANSITIVE_DEP=ON
grep -F 'dependencies: ["deep_lib"]' "$work/Chain/Package.swift" >/dev/null
printf 'int deeper(void); int deep(void) { return deeper() - 1; }\n' > "$work/ExecGraph/deep.c"
"$bin" "$work/ExecGraph" LinkedTool --executable --stage-dir "$work/ExtendedChain" -DEXTRA_TRANSITIVE_DEP=ON -DEXTENDED_CHAIN=ON
grep -F 'dependencies: ["Deeper"]' "$work/ExtendedChain/Package.swift" >/dev/null
for pair in Standalone:Tool ExecOut:LinkedTool Chain:LinkedTool ExtendedChain:LinkedTool; do
    rm "$work/${pair%:*}/CMakeLists.txt"
    PATH="$work/no-cmake:$PATH" swift run --package-path "$work/${pair%:*}" "${pair#*:}"
done
