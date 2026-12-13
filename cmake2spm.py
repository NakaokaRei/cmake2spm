from pathlib import Path
import argparse
import json
import platform
import re
import shlex
import subprocess
import tempfile


def fail(message):
    raise SystemExit(message)


def read(path):
    return json.loads(path.read_text(encoding="utf-8"))


def swift(s):
    # The demo only accepts portable path and macro characters. JSON string
    # literals match the Swift syntax for this restricted input.
    if re.search(r'[^A-Za-z0-9_./+= -]', s):
        fail(f"Unsupported string: {s!r}")
    return json.dumps(s)


def build_flags(tokens):
    """Drop only the single native Darwin architecture selected by CMake."""
    selectors = [index for index, token in enumerate(tokens) if token == "-arch"]
    if not selectors:
        return tokens
    index = selectors[0]
    machine = platform.machine()
    if (platform.system() != "Darwin" or len(selectors) != 1 or index + 1 >= len(tokens)
            or machine not in {"arm64", "x86_64"} or tokens[index + 1] != machine):
        fail("Cross-architecture or universal CMake compilation is not supported.")
    return tokens[:index] + tokens[index + 2:]


def main():
    parser = argparse.ArgumentParser(description="Generate a source SwiftPM manifest for a simple CMake C library.")
    parser.add_argument("project", type=Path)
    parser.add_argument("target")
    headers_mode = parser.add_mutually_exclusive_group(required=True)
    headers_mode.add_argument("--headers", help="Public header directory relative to the package root")
    headers_mode.add_argument("--header", action="append", help="Individual public header, relative to the package root")
    parser.add_argument("--cmake-source", default=".", help="CMake source subdirectory relative to the package root")
    parser.add_argument("-D", dest="defines", action="append", default=[], metavar="NAME=VALUE", help="CMake cache definition")
    parser.add_argument("--omit-flag", action="append", default=[], help="Explicitly acknowledge a compile flag that will not be emitted; use = for a flag starting with -")
    args = parser.parse_args()
    root = args.project.resolve()
    if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]*", args.target):
        fail("Select a target whose name is a valid module identifier.")
    manifest = root / "Package.swift"
    if manifest.exists():
        fail("Package.swift already exists; refusing to overwrite it.")
    source_root = (root / args.cmake_source).resolve()
    if not source_root.is_relative_to(root) or not (source_root / "CMakeLists.txt").is_file():
        fail("Expected CMakeLists.txt inside the package root.")
    public_headers = (root / (args.headers or "SwiftPMHeaders")).resolve()
    if public_headers == root or not public_headers.is_relative_to(root):
        fail("Public headers must be in a subdirectory of the project.")
    generated_module = None
    if args.headers:
        if not public_headers.is_dir():
            fail("The public header directory does not exist.")
    else:
        directory = root / "SwiftPMHeaders"
        if directory.exists() or directory.is_symlink():
            fail("SwiftPMHeaders already exists; refusing to overwrite it.")
        headers = []
        for header in sorted(set(args.header)):
            h = (root / header).resolve()
            if not h.is_relative_to(root) or not h.is_file() or h.suffix != ".h":
                fail(f"Expected an existing .h file in the package: {header}")
            headers.append(h.relative_to(root).as_posix())
        declarations = "\n".join("  header " + swift("../" + h) for h in headers)
        generated_module = "module " + args.target + " {\n" + declarations + "\n  export *\n}\n"
    public = public_headers.relative_to(root).as_posix()

    with tempfile.TemporaryDirectory(prefix="cmake2spm-") as tmp:
        build = Path(tmp)
        query = build / ".cmake/api/v1/query/codemodel-v2"
        query.parent.mkdir(parents=True)
        query.touch()
        subprocess.run(["cmake", "-S", str(source_root), "-B", str(build), *("-D" + d for d in args.defines)], check=True)
        reply = build / ".cmake/api/v1/reply"
        index = read(next(reply.glob("index-*.json")))
        model = read(reply / index["reply"]["codemodel-v2"]["jsonFile"])
        if model["version"]["major"] != 2 or model["version"]["minor"] < 9:
            fail("CMake 4.2+ (codemodel v2.9+) is required to inspect direct link relationships.")
        if len(model["configurations"]) != 1:
            fail("Expected exactly one CMake configuration.")
        targets = model["configurations"][0]["targets"]
        matches = [t for t in targets if t["name"] == args.target]
        if len(matches) != 1:
            fail(f"Could not find a unique CMake target named {args.target}.")
        target = read(reply / matches[0]["jsonFile"])

    if target["type"] != "STATIC_LIBRARY":
        fail("Only static libraries are supported.")
    if any(target.get(key) for key in ("dependencies", "link", "fileDependencies")):
        fail("Other CMake targets and custom build inputs are not yet supported.")
    libraries = []
    for relationship in (*target.get("linkLibraries", []), *target.get("interfaceLinkLibraries", [])):
        fragment = relationship.get("fragment")
        if relationship.get("id") or fragment != "m":
            fail(f"Unsupported link relationship: {relationship}")
        if fragment not in libraries:
            libraries.append(fragment)

    if any(s.get("isGenerated") for s in target["sources"]):
        fail("Generated inputs are outside this demo.")
    groups = target.get("compileGroups", [])
    if len(groups) != 1 or groups[0]["language"] != "C":
        fail("Expected exactly one C compile group.")
    group = groups[0]
    if any(group.get(key) for key in ("languageStandard", "precompileHeaders", "sysroot")):
        fail("Custom compiler flags, C dialects, PCHs and sysroots are outside this demo.")
    flags = [token for fragment in group.get("compileCommandFragments", [])
             for token in shlex.split(fragment["fragment"])]
    flags = build_flags(flags)
    unsupported = [flag for flag in flags if flag not in args.omit_flag]
    if unsupported:
        fail("Unmapped compiler flags: " + ", ".join(unsupported))
    if flags:
        print("Explicitly omitted compiler flags: " + ", ".join(flags))
    sources = []
    for idx in group["sourceIndexes"]:
        p = (source_root / target["sources"][idx]["path"]).resolve()
        if not p.is_relative_to(root) or p.suffix != ".c" or not p.is_file():
            fail(f"Expected a checked-in C source inside the project: {p}")
        sources.append(p.relative_to(root).as_posix())

    settings = []
    for include in group.get("includes", []):
        p = Path(include["path"]).resolve()
        if include.get("isSystem") or not p.is_relative_to(root) or not p.is_dir():
            fail("External or system include directories are outside this demo.")
        if p != public_headers:
            settings.append(".headerSearchPath(" + swift(p.relative_to(root).as_posix()) + ")")
    for item in group.get("defines", []):
        key, separator, value = item["define"].partition("=")
        if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", key):
            fail(f"Invalid macro: {key!r}")
        settings.append(".define(" + swift(key) + (", to: " + swift(value) if separator else "") + ")")

    name = swift(args.target)
    source_list = ", ".join(map(swift, sorted(sources)))
    c_settings = ", ".join(settings)
    linker_settings = ", ".join(".linkedLibrary(" + swift(lib) + ")" for lib in libraries)
    output = f"""// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: {name},
    products: [.library(name: {name}, targets: [{name}])],
    targets: [
        .target(
            name: {name},
            path: ".",
            sources: [{source_list}],
            publicHeadersPath: {swift(public)},
            cSettings: [{c_settings}],
            linkerSettings: [{linker_settings}]
        )
    ]
)
"""
    if generated_module is not None:
        public_headers.mkdir()
        try:
            (public_headers / "module.modulemap").write_text(generated_module, encoding="utf-8")
            with manifest.open("x", encoding="utf-8") as fp:
                fp.write(output)
        except Exception:
            (public_headers / "module.modulemap").unlink(missing_ok=True)
            public_headers.rmdir()
            raise
    else:
        with manifest.open("x", encoding="utf-8") as fp:
            fp.write(output)


if __name__ == "__main__":
    main()

