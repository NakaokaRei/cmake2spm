#include "installed_source_list.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <sstream>

namespace cmake2spm {

bool verify_generated_source_list(const fs::path &script, const std::string &written,
                                  const fs::path &target_source_dir, const std::set<fs::path> &sources) {
    try {
        if (script.extension() != ".cmake" || !fs::is_regular_file(script) ||
            script != fs::canonical(script) || fs::file_size(script) > 64 * 1024 ||
            written.size() != fs::file_size(script) || sources.empty()) return false;
        std::ifstream input(script, std::ios::binary);
        const std::string bytes{std::istreambuf_iterator<char>(input), {}};
        if (input.bad() || bytes != written) return false;
        // Remove only whole-line comments; no variables, generator expressions,
        // escaped values, semicolons or arbitrary executable CMake syntax.
        std::istringstream lines(bytes);
        std::string line, content;
        while (std::getline(lines, line)) {
            const auto first = line.find_first_not_of(" \t\r");
            if (first == std::string::npos || line[first] == '#') continue;
            content += line + "\n";
        }
        const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
        const auto alpha = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_'; };
        const auto name_char = [&](char c) { return alpha(c) || (c >= '0' && c <= '9'); };
        const auto path_char = [&](char c) { return name_char(c) || c == '.' || c == '/' || c == '+' || c == '-'; };
        std::size_t pos = 0;
        const auto skip_space = [&] { while (pos < content.size() && space(content[pos])) ++pos; };
        std::set<std::string> names;
        std::set<fs::path> c_sources;
        bool source_list = false, header_list = false;
        for (;;) {
            skip_space();
            if (pos == content.size()) break;
            if (content.size() - pos < 4 || std::tolower(static_cast<unsigned char>(content[pos])) != 's' ||
                std::tolower(static_cast<unsigned char>(content[pos + 1])) != 'e' ||
                std::tolower(static_cast<unsigned char>(content[pos + 2])) != 't') return false;
            pos += 3;
            skip_space();
            if (pos == content.size() || content[pos++] != '(') return false;
            skip_space();
            if (pos == content.size() || !alpha(content[pos])) return false;
            const auto name_start = pos++;
            while (pos < content.size() && name_char(content[pos])) ++pos;
            const auto name = content.substr(name_start, pos - name_start);
            if (pos == content.size() || !space(content[pos]) || !names.insert(name).second ||
                name.rfind("CMAKE_", 0) == 0 || name.rfind("CPACK_", 0) == 0 ||
                name.rfind("PROJECT_", 0) == 0) return false;
            std::set<fs::path> items;
            std::optional<bool> is_c;
            for (;;) {
                skip_space();
                if (pos == content.size()) return false;
                if (content[pos] == ')') { ++pos; break; }
                const auto begin = pos;
                while (pos < content.size() && path_char(content[pos])) ++pos;
                if (pos == begin || pos == content.size() || (!space(content[pos]) && content[pos] != ')')) return false;
                const fs::path relative(content.substr(begin, pos - begin)), file = target_source_dir / relative;
                if (relative.is_absolute() || relative != relative.lexically_normal() ||
                    std::find(relative.begin(), relative.end(), "..") != relative.end() ||
                    !within(target_source_dir, file) || !fs::is_regular_file(file) ||
                    file != fs::canonical(file) || !items.insert(file).second) return false;
                const bool c = file.extension() == ".c";
                if ((!c && file.extension() != ".h") || (is_c && *is_c != c)) return false;
                is_c = c;
            }
            if (!is_c) return false;
            if (*is_c) {
                if (source_list) return false;
                source_list = true;
                c_sources = std::move(items);
            } else {
                if (header_list) return false;
                header_list = true;
            }
        }
        return source_list && c_sources == sources;
    } catch (const std::exception &) {
        return false;
    }
}

} // namespace cmake2spm
