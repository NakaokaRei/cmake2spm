#include "header_dependency_closure.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <regex>
#include <sstream>
#include <vector>

namespace cmake2spm {
namespace {

// C translation phases splice lines before replacing comments. Preserve
// literals so a quoted include can be parsed without mistaking comments or
// strings mentioning include directives for actual preprocessing tokens.
std::optional<std::string> preprocessing_text(const std::string &bytes) {
    // Do not infer through legacy trigraphs that could synthesize a
    // preprocessing hash or escape before normal line splicing.
    if (bytes.find('\0') != std::string::npos || bytes.find("?" "?=") != std::string::npos ||
        bytes.find("?" "?/") != std::string::npos) return {};
    std::string spliced;
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (bytes[i] == '\\' && i + 1 < bytes.size()) {
            if (bytes[i + 1] == '\n') { ++i; continue; }
            if (bytes[i + 1] == '\r' && i + 2 < bytes.size() && bytes[i + 2] == '\n') { i += 2; continue; }
        }
        spliced += bytes[i];
    }
    std::string text;
    bool block = false, line = false, escaped = false;
    char literal = 0;
    for (std::size_t i = 0; i < spliced.size(); ++i) {
        const auto ch = spliced[i];
        const auto next = i + 1 < spliced.size() ? spliced[i + 1] : '\0';
        if (block) {
            if (ch == '*' && next == '/') { block = false; ++i; }
            continue;
        }
        if (line) {
            if (ch == '\n') { line = false; text += ch; }
            continue;
        }
        if (literal) {
            if (ch == '\n') return {};
            text += ch;
            if (escaped) escaped = false;
            else if (ch == '\\') escaped = true;
            else if (ch == literal) literal = 0;
            continue;
        }
        if (ch == '/' && next == '*') { block = true; text += ' '; ++i; }
        else if (ch == '/' && next == '/') { line = true; text += ' '; ++i; }
        else {
            if (ch == '"' || ch == '\'') literal = ch;
            text += ch;
        }
    }
    if (block || literal) return {};
    return text;
}

bool portable_header(const fs::path &file) {
    static const std::regex syntax("[A-Za-z0-9_][A-Za-z0-9_.+-]*[.]h");
    return file == file.filename() && std::regex_match(file.string(), syntax);
}

std::string folded_name(const fs::path &file) {
    auto name = file.filename().generic_string();
    std::transform(name.begin(), name.end(), name.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return name;
}

} // namespace

std::optional<std::set<fs::path>> flat_c_header_closure(
    const fs::path &directory, const std::set<fs::path> &public_headers) {
    try {
        if (directory != fs::canonical(directory) || !fs::is_directory(directory) || public_headers.empty())
            return {};
        // Exact literal paths in the sole evaluated include directory.
        // A missing quoted header or unsupported directive cannot justify
        // assuming the public headers are independently importable.
        static const std::regex directive("^[[:space:]]*(#|%:)[[:space:]]*(include_next|include|import)\\b(.*)$");
        static const std::regex quoted(R"rx(^[[:space:]]*"([^"\\]+)"[[:space:]]*$)rx");
        static const std::regex angled(R"rx(^[[:space:]]*<([^<>]+)>[[:space:]]*$)rx");
        const auto maximum_bytes = 4 * 1024 * 1024;
        std::set<fs::path> selected;
        std::set<std::string> names;
        std::vector<fs::path> pending(public_headers.begin(), public_headers.end());
        std::uintmax_t total = 0;
        while (!pending.empty()) {
            const auto file = pending.back();
            pending.pop_back();
            if (selected.count(file)) continue;
            if (file.parent_path() != directory || !portable_header(file.filename()) ||
                file != fs::canonical(file) || !fs::is_regular_file(file) ||
                !names.insert(folded_name(file)).second) return {};
            const auto size = fs::file_size(file);
            if (selected.size() >= 256 || size > maximum_bytes || total > maximum_bytes - size) return {};
            total += size;
            selected.insert(file);
            std::ifstream stream(file, std::ios::binary);
            if (!stream) return {};
            const std::string bytes{std::istreambuf_iterator<char>(stream), {}};
            if (bytes.size() != size) return {};
            const auto text = preprocessing_text(bytes);
            if (!text) return {};
            std::istringstream lines(*text);
            std::string line_text;
            while (std::getline(lines, line_text)) {
                if (!line_text.empty() && line_text.back() == '\r') line_text.pop_back();
                const auto first = line_text.find_first_not_of(" \t\f\v\r");
                if (first == std::string::npos ||
                    (line_text[first] != '#' && line_text.compare(first, 2, "%:") != 0)) continue;
                // Keep regular expression processing bounded even if a
                // malformed header contains a multi-megabyte logical line.
                if (line_text.size() - first > 4096) return {};
                line_text.erase(0, first);
                std::smatch match, operand;
                if (!std::regex_match(line_text, match, directive)) continue;
                if (match[2] != "include") return {};
                const auto argument = match[3].str();
                if (std::regex_match(argument, operand, quoted)) {
                    const fs::path name(operand[1].str());
                    if (!portable_header(name) || !exists_any(directory / name)) return {};
                    pending.push_back(directory / name);
                } else if (std::regex_match(argument, operand, angled)) {
                    const fs::path name(operand[1].str());
                    if (name.is_absolute() || name != name.lexically_normal() ||
                        std::find(name.begin(), name.end(), "..") != name.end()) return {};
                    if (portable_header(name) && exists_any(directory / name))
                        pending.push_back(directory / name);
                    // Ordinary system headers remain the compiler's concern;
                    // an existing non-flat local include cannot be proven.
                    else if (!name.is_absolute() && within(directory, directory / name) &&
                             exists_any(directory / name)) return {};
                } else return {};
            }
        }
        return selected;
    } catch (const std::exception &) {
        return {};
    }
}

std::optional<fs::path> infer_single_c_entry_header(const fs::path &directory) {
    try {
        if (directory != fs::canonical(directory) || !fs::is_directory(directory)) return {};
        const auto portable = [](const fs::path &path) {
            if (path.empty() || path.is_absolute() || path != path.lexically_normal()) return false;
            for (const auto &part : path) {
                if (part == "." || part == ".." ||
                    !std::regex_match(part.string(), std::regex("[A-Za-z0-9_][A-Za-z0-9_.+-]*")))
                    return false;
            }
            return true;
        };
        std::set<fs::path> files;
        std::set<std::string> names;
        fs::path root_header;
        std::uintmax_t total = 0;
        const std::uintmax_t maximum_bytes = 8 * 1024 * 1024;
        std::size_t entries = 0;
        for (auto iter = fs::recursive_directory_iterator(directory);
             iter != fs::recursive_directory_iterator(); ++iter) {
            const auto relative = iter->path().lexically_relative(directory);
            auto folded = relative.generic_string();
            std::transform(folded.begin(), folded.end(), folded.begin(),
                           [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            if (++entries > 512 || iter.depth() > 15 || !portable(relative) ||
                !names.insert(folded).second || fs::is_symlink(iter->symlink_status())) return {};
            if (fs::is_directory(iter->symlink_status())) continue;
            if (!fs::is_regular_file(iter->symlink_status()) || relative.extension() != ".h") return {};
            const auto size = fs::file_size(iter->path());
            if (size > maximum_bytes - total) return {};
            total += size;
            files.insert(relative);
            if (relative.parent_path().empty()) {
                if (!root_header.empty()) return {};
                root_header = relative;
            }
        }
        if (root_header.empty() || files.size() < 2) return {};
        // Identify include-like directives without running a regex on enormous
        // unrelated macro definitions (for example libuv's tree macros).
        const auto include_like = [](std::string_view line) {
            std::size_t i = 0;
            const auto whitespace = [&] {
                while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
            };
            whitespace();
            if (i < line.size() && line[i] == '#') ++i;
            else if (line.substr(i, 2) == "%:") i += 2;
            else return false;
            whitespace();
            const auto start = i;
            while (i < line.size() && (std::isalnum(static_cast<unsigned char>(line[i])) || line[i] == '_')) ++i;
            const auto word = line.substr(start, i - start);
            return word == "include" || word == "include_next" || word == "import";
        };
        const std::regex directive("^[[:space:]]*(#|%:)[[:space:]]*(include_next|include|import)\\b(.*)$");
        const std::regex quoted(R"rx(^[[:space:]]*"([^"\\]+)"[[:space:]]*$)rx");
        const std::regex angled(R"rx(^[[:space:]]*<([^<>]+)>[[:space:]]*$)rx");
        std::set<fs::path> visited;
        std::vector<fs::path> pending{root_header};
        while (!pending.empty()) {
            const auto file = pending.back();
            pending.pop_back();
            if (!visited.insert(file).second) continue;
            std::ifstream stream(directory / file, std::ios::binary);
            if (!stream) return {};
            const std::string bytes{std::istreambuf_iterator<char>(stream), {}};
            // Do not silently overlook alternative preprocessing tokens.
            if (bytes.find("?" "?=") != std::string::npos ||
                bytes.find("?" "?/") != std::string::npos) return {};
            const auto text = preprocessing_text(bytes);
            if (!text) return {};
            std::istringstream lines(*text);
            std::string line;
            while (std::getline(lines, line)) {
                if (!include_like(line)) continue;
                // Bound regex recursion for include-like preprocessing directives.
                if (line.size() > 8192) return {};
                std::smatch match, operand;
                if (!std::regex_match(line, match, directive)) return {};
                if (match[2] != "include") return {};
                const auto argument = match[3].str();
                const bool is_quoted = std::regex_match(argument, operand, quoted);
                if (!is_quoted && !std::regex_match(argument, operand, angled)) return {};
                const fs::path name(operand[1].str());
                if (!portable(name)) return {};
                const auto sibling = file.parent_path() / name;
                const auto case_alias = [&](const fs::path &candidate) {
                    auto folded = candidate.generic_string();
                    std::transform(folded.begin(), folded.end(), folded.begin(),
                                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                    return names.count(folded) && !files.count(candidate);
                };
                if (case_alias(name) || (is_quoted && case_alias(sibling))) return {};
                if (is_quoted && files.count(sibling)) {
                    if (sibling != name && files.count(name)) return {};
                    pending.push_back(sibling);
                } else if (files.count(name)) {
                    pending.push_back(name);
                } else if (is_quoted || exists_any(directory / name)) {
                    return {};
                }
                // An angle-bracket include outside the public directory is
                // resolved by the real compiler, not by this lexical graph.
            }
        }
        if (visited != files) return {};
        return root_header;
    } catch (const std::exception &) {
        return {};
    }
}

} // namespace cmake2spm
