/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/rules/IncludeRule.hpp"

namespace brazier_lint {

    namespace {

        namespace fs = std::filesystem;

        enum class Group {
            Own,
            External,
            Standard,
            Internal
        };

        std::string text(CXString value) {
            const auto* raw = clang_getCString(value);
            std::string result(raw ? raw : "");

            clang_disposeString(value);

            return result;
        }

        bool standard_header(const std::string& name) {
            static constexpr std::string_view HEADERS = " algorithm any array atomic barrier bit bitset cassert cctype cerrno cfenv cfloat charconv "
                " chrono cinttypes climits clocale cmath "
                " codecvt compare complex concepts condition_variable coroutine csetjmp csignal cstdarg cstddef cstdint cstdio cstdlib cstring ctime "
                " cuchar cwchar cwctype deque exception execution expected filesystem flat_map flat_set format forward_list fstream functional "
                " future generator initializer_list iomanip ios iosfwd iostream istream iterator latch limits list locale map mdspan memory "
                " memory_resource mutex new numbers numeric optional ostream print queue random ranges ratio regex scoped_allocator semaphore "
                " set shared_mutex source_location span spanstream sstream stack stacktrace stdexcept stop_token streambuf string string_view "
                " strstream syncstream system_error thread tuple type_traits typeindex typeinfo unordered_map unordered_set utility valarray "
                " variant vector version assert.h ctype.h errno.h fenv.h float.h inttypes.h limits.h locale.h math.h setjmp.h signal.h stdarg.h "
                " stddef.h stdint.h stdio.h stdlib.h string.h time.h uchar.h wchar.h wctype.h stdatomic.h stdbool.h iso646.h stdalign.h "
                " stdnoreturn.h complex.h tgmath.h ccomplex ciso646 cstdalign cstdbool ctgmath ";

            return HEADERS.find(" " + name + " ") != HEADERS.npos;
        }

        fs::path project_root(const fs::path& directory) {
            auto fallback = directory;

            for (auto path = directory; path != path.root_path(); path = path.parent_path()) {
                const auto name = path.filename();
                const bool subtree = name == "src" || name == "include" || name == "tests" || name == "app";

                if (fs::exists(path / ".git") || (!subtree && fs::exists(path / "CMakeLists.txt")))
                    return path;

                if (subtree)
                    fallback = path.parent_path();
            }

            return fallback;
        }

        bool dependency(const fs::path& relative) {
            for (auto it = relative.begin(); it != relative.end(); ++it) {
                if (*it == "vendor" && std::distance(relative.begin(), it) == 2 && *relative.begin() == "include")
                    continue;

                if (*it == "vendor" || *it == "external" || *it == "third_party" || *it == "vcpkg_installed" || *it == "_deps")
                    return true;
            }

            return false;
        }

        bool own_exists(const fs::path& source, const fs::path& root) {
            auto header = source;

            header.replace_extension(".hpp");

            if (fs::is_regular_file(header))
                return true;

            const auto relative = header.lexically_relative(root / "src");
            const auto include = root / "include";

            if (fs::is_regular_file(include / header.filename()))
                return true;

            if (relative.empty() || *relative.begin() == ".." || !fs::is_directory(include))
                return false;

            if (fs::is_regular_file(include / relative))
                return true;

            for (const auto& entry : fs::directory_iterator(include))
                if (entry.is_directory() && fs::is_regular_file(entry.path() / relative))
                    return true;

            return false;
        }

        Group classify(CXTranslationUnit unit, CXFile file, const fs::path& root, const fs::path& source, const std::string& name) {
            if (standard_header(name))
                return Group::Standard;

            const auto path = fs::absolute(text(clang_getFileName(file))).lexically_normal();
            const auto relative = path.lexically_relative(root);

            const bool local = !relative.empty() && *relative.begin() != ".." && !dependency(relative);

            if (!local || clang_Location_isInSystemHeader(clang_getLocationForOffset(unit, file, 0)))
                return Group::External;

            if (source.extension() == ".cpp" && path.extension() == ".hpp") {
                const auto expected = path.parent_path() / (source.stem().string() + ".hpp");
                std::error_code error;

                if (path == expected || fs::equivalent(path, expected, error))
                    return Group::Own;
            }

            return Group::Internal;
        }

        bool separated(const SourceContext& source, unsigned previous, unsigned line) {
            for (auto i = previous + 1; i < line; ++i)
                if (source.line(i).find_first_not_of(" \t") == std::string_view::npos)
                    return true;

            return false;
        }

        char delimiter(std::span<const Token> tokens, unsigned offset, unsigned end) {
            auto it = std::lower_bound(tokens.begin(), tokens.end(), offset, [](const Token& token, unsigned byte) {
                return token.pos.offset < byte;
            });

            for (; it != tokens.end() && it->pos.offset < end; ++it)
                if (it->text.starts_with('"') || it->text.starts_with('<'))
                    return it->text.front();

            return 0;
        }

    }

    void IncludeRule::collect(CXCursor node) {
        directives_.push_back(node);
    }

    void IncludeRule::check(CXTranslationUnit unit, const SourceContext& source, std::span<const Token> tokens, Diagnostics& out, bool valid) const {
        const auto path = fs::absolute(source.path()).lexically_normal();
        const bool cpp = path.extension() == ".cpp";

        const auto root = project_root(path.parent_path());

        std::vector<CXFile> seen;
        bool own = false;

        Group last = Group::Own;
        std::string last_library;

        unsigned previous = 0;

        for (const auto directive : directives_) {
            const auto file = clang_getIncludedFile(directive);

            if (!file)
                continue;

            const auto name = text(clang_getCursorSpelling(directive));
            const auto group = classify(unit, file, root, path, name);

            Position pos;
            unsigned end{};

            clang_getExpansionLocation(clang_getCursorLocation(directive), nullptr, &pos.line, &pos.column, &pos.offset);
            clang_getExpansionLocation(clang_getRangeEnd(clang_getCursorExtent(directive)), nullptr, nullptr, nullptr, &end);

            const auto bom = pos.line == 1 && source.bytes().starts_with("\xEF\xBB\xBF") ? 3u : 0u;
            const auto prefix = source.line(pos.line).substr(0, pos.column > bom ? pos.column - bom - 1 : 0);

            const auto column = 1 + SourceContext::visual_width(prefix);

            const auto report = [&](std::string code, std::string message, Severity severity = Severity::Error) {
                out.push_back({ source.path(), pos.line, column, severity, "BL-INCLUDE-" + code, message + " (" + name + ")" });
            };

            const auto match = [file](CXFile provider) { return provider && clang_File_isEqual(file, provider); };

            if (std::any_of(seen.begin(), seen.end(), match))
                report("DUPLICATE", "Duplicate include.");

            seen.push_back(file);

            const auto marker = delimiter(tokens, pos.offset, end);
            const bool local = group == Group::Own || group == Group::Internal;

            if (marker && marker != (local ? '"' : '<'))
                report("STYLE", local ? "Use double quotes." : "Use angle brackets.");

            auto layout = group;

            if (marker && group != Group::Own)
                layout = marker == '"' ? Group::Internal : standard_header(name) ? Group::Standard : Group::External;

            const auto library = name.substr(0, name.find_first_of("/\\"));

            if (group == Group::Own) {
                own = true;

                if (previous)
                    report("OWN", "Include the matching header first.");
            }
            else if (layout < last && marker == (local ? '"' : '<')) {
                report("ORDER", "Order includes by group: external, standard, project.");
            }

            const bool different_library = layout == Group::External && last == layout && library != last_library;

            if (previous && (last != layout || different_library) && !separated(source, previous, pos.line))
                report("GAP", "Separate include groups with a blank line.");

            if (cpp && group == Group::Internal) {
                report("PROJECT", "Only include the matching project header in a .cpp file.");
            }
            else if (cpp && !local) {
                report("EXTRA", "Additional include in a .cpp file.", Severity::Warning);
            }

            last = layout;
            last_library = library;

            previous = pos.line;
        }

        if (valid && cpp && !own && own_exists(path, root)) {
            unsigned line = 1;

            if (!directives_.empty())
                clang_getExpansionLocation(clang_getCursorLocation(directives_.front()), nullptr, &line, nullptr, nullptr);

            out.push_back({ source.path(), line, 1, Severity::Error, "BL-INCLUDE-OWN", "Include the matching header first." });
        }
    }

}
