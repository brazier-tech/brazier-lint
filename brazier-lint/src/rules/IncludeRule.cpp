/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "IncludeRule.hpp"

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

        CXFile file_at(CXSourceLocation location) {
            CXFile file{};

            clang_getExpansionLocation(location, &file, nullptr, nullptr, nullptr);

            return file;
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

        bool standard_use(const std::string& header, std::span<const Token> tokens) {
            static constexpr std::pair<std::string_view, std::string_view> SYMBOLS[] = {
                { "algorithm", " sort stable_sort lower_bound upper_bound binary_search min max clamp find find_if count count_if "
                               " copy copy_if remove remove_if all_of any_of none_of transform reverse unique equal fill for_each " },
                { "utility", " move forward pair make_pair swap exchange as_const declval in_place " },
                { "memory", " unique_ptr shared_ptr weak_ptr make_unique make_shared allocator addressof construct_at " },
                { "string", " string wstring u8string u16string u32string basic_string to_string to_wstring stoi stoul getline " },
                { "string_view", " string_view wstring_view u8string_view u16string_view u32string_view basic_string_view " },
                { "type_traits", " enable_if enable_if_t is_same is_same_v remove_cvref_t decay_t underlying_type_t " },
                { "cstddef", " size_t ptrdiff_t byte nullptr_t max_align_t " },
                { "iostream", " cin cout cerr clog wcin wcout wcerr wclog " },
                { "functional", " function bind ref cref invoke less greater hash reference_wrapper " },
                { "filesystem", " filesystem " }
            };

            std::string_view names;

            for (const auto& [name, symbols] : SYMBOLS)
                if (header == name)
                    names = symbols;

            for (std::size_t i = 2; i < tokens.size(); ++i) {
                if (tokens[i - 2].text != "std" || tokens[i - 1].text != "::")
                    continue;

                const auto symbol = tokens[i].text;

                if (symbol == header || names.find(" " + std::string(symbol) + " ") != names.npos)
                    return true;
            }

            return false;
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

        struct Usage {
            const std::set<CXFile>& used;
            std::set<CXFile> providers;
        };

        void track_provider(CXFile file, CXSourceLocation* stack, unsigned count, CXClientData data) {
            auto& usage = *static_cast<Usage*>(data);

            if (usage.used.contains(file))
                for (unsigned i = 0; i + 1 < count; ++i)
                    usage.providers.insert(file_at(stack[i]));
        }

    }

    void IncludeRule::collect(CXCursor node) {
        if (node.kind == CXCursor_InclusionDirective) {
            directives_.push_back(node);

            return;
        }

        const auto target = clang_getCursorReferenced(node);

        if (clang_Cursor_isNull(target))
            return;

        if (!clang_equalCursors(node, target))
            used_.insert(file_at(clang_getCursorLocation(target)));

        const auto canonical = clang_getCanonicalCursor(target);

        if (!clang_equalCursors(target, canonical))
            used_.insert(file_at(clang_getCursorLocation(canonical)));
    }

    void IncludeRule::check(CXTranslationUnit unit, const SourceContext& source, std::span<const Token> tokens, Diagnostics& out, bool valid) const {
        const auto path = fs::absolute(source.path()).lexically_normal();
        const bool cpp = path.extension() == ".cpp";

        const auto root = project_root(path.parent_path());
        Usage usage{ used_, used_ };

        if (valid && !directives_.empty())
            clang_getInclusions(unit, track_provider, &usage);

        std::vector<CXFile> seen;
        bool own = false;

        Group last = Group::Own;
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

            const auto column = 1 + SourceContext::visualWidth(prefix);

            const auto report = [&](std::string code, std::string message, Severity severity = Severity::Error) {
                out.push_back({ source.path(), pos.line, column, severity, "BL-INCLUDE-" + code, message + " (" + name + ")" });
            };

            const auto match = [file](CXFile provider) { return provider && clang_File_isEqual(file, provider); };

            if (std::any_of(seen.begin(), seen.end(), match))
                report("DUPLICATE", "Повторное подключение заголовка.");

            seen.push_back(file);

            const auto marker = delimiter(tokens, pos.offset, end);
            const bool local = group == Group::Own || group == Group::Internal;

            if (marker && marker != (local ? '"' : '<'))
                report("STYLE", local ? "Используйте двойные кавычки." : "Используйте угловые скобки.");

            if (group == Group::Own) {
                own = true;

                if (previous)
                    report("OWN", "Подключите собственный заголовок первым.");
            }
            else if (group < last) {
                report("ORDER", "Порядок групп: сторонние библиотеки, стандартная библиотека, заголовки проекта.");
            }

            if (previous && last != group && !separated(source, previous, pos.line))
                report("GAP", "Разделите группы заголовков пустой строкой.");

            if (cpp && group == Group::Internal) {
                report("PROJECT", "В .cpp подключайте только собственный заголовок проекта.");
            }
            else if (cpp && !local) {
                report("EXTRA", "Дополнительное подключение в .cpp.", Severity::Warning);
            }

            const bool referenced = usage.providers.contains(file) || std::any_of(usage.providers.begin(), usage.providers.end(), match);

            if (valid && !referenced && !(group == Group::Standard && standard_use(name, tokens)))
                report("UNUSED", "Заголовок не используется напрямую.", Severity::Warning);

            last = group;
            previous = pos.line;
        }

        if (valid && cpp && !own && own_exists(path, root)) {
            unsigned line = 1;

            if (!directives_.empty())
                clang_getExpansionLocation(clang_getCursorLocation(directives_.front()), nullptr, &line, nullptr, nullptr);

            out.push_back({ source.path(), line, 1, Severity::Error, "BL-INCLUDE-OWN", "Подключите собственный заголовок первым." });
        }
    }

}
