#!/bin/sh
set -eu
demo=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
bin=${CMAKE2SPM_BIN:-"$demo/build/cmake2spm"}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/CAdder" "$work/Consumer" "$work/no-cmake"
cp -R "$demo/CAdder/CMakeLists.txt" "$demo/CAdder/include" "$demo/CAdder/src" "$work/CAdder/"
cp -R "$demo/Consumer/Package.swift" "$demo/Consumer/Sources" "$work/Consumer/"
"$bin" "$work/CAdder" CAdder --headers include
grep -F '.define("ADDER_BIAS", to: "1")' "$work/CAdder/Package.swift" >/dev/null
if "$bin" "$work/CAdder" CAdder --headers include; then
    echo 'Generator should refuse to overwrite Package.swift' >&2
    exit 1
fi
mkdir "$work/BadTarget"
cp -R "$demo/CAdder/CMakeLists.txt" "$demo/CAdder/include" "$demo/CAdder/src" "$work/BadTarget/"
printf '\nadd_custom_target(generate_placeholder)\nadd_dependencies(CAdder generate_placeholder)\n' >> "$work/BadTarget/CMakeLists.txt"
if "$bin" "$work/BadTarget" CAdder --headers include >"$work/bad.log" 2>&1; then
    echo 'Generator should reject a build-only dependency' >&2
    exit 1
fi
grep -E 'Custom or object build inputs|Unsupported non-link build dependency' "$work/bad.log" >/dev/null
test ! -e "$work/BadTarget/Package.swift"
mv "$work/CAdder/CMakeLists.txt" "$work/original-CMakeLists.txt"
printf '#!/bin/sh\necho "SwiftPM attempted to run CMake" >&2\nexit 99\n' > "$work/no-cmake/cmake"
chmod +x "$work/no-cmake/cmake"
PATH="$work/no-cmake:$PATH" swift build --package-path "$work/CAdder"
result=$(PATH="$work/no-cmake:$PATH" swift run --package-path "$work/Consumer" Consumer)
test "$result" = "42"
printf 'Swift consumer linked the C library and returned %s\n' "$result"
