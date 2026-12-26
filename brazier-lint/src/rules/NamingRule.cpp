/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "NamingRule.hpp"

#include <algorithm>
#include <string_view>

namespace brazier_lint {

    namespace {

        enum class Style {
            Pascal,
            Camel,
            Snake,
            Field,
            Upper
        };

        struct Convention {
            unsigned number;
            Style style;
        };

        bool capital(char c) {
            return c >= 'A' && c <= 'Z';
        }

        bool lower(char c) {
            return c >= 'a' && c <= 'z';
        }

        bool digit(char c) {
            return c >= '0' && c <= '9';
        }

        bool joined_words(std::string_view text, bool pascal) {
            if (text.empty() || !(pascal ? capital(text.front()) : lower(text.front())))
                return false;

            for (std::size_t i = 1; i < text.size(); ++i) {
                if (lower(text[i]) || digit(text[i]))
                    continue;

                if (!capital(text[i]))
                    return false;

                if (capital(text[i - 1]) && (i + 1 == text.size() || !lower(text[i + 1])))
                    return false;
            }

            return true;
        }

        bool separated_words(std::string_view text, Style style) {
            if (style == Style::Field) {
                if (!text.ends_with('_'))
                    return false;

                text.remove_suffix(1);
            }

            const auto letter = style == Style::Upper ? capital : lower;

            if (text.empty() || !letter(text.front()) || text.ends_with('_') || text.find("__") != text.npos)
                return false;

            return std::all_of(text.begin(), text.end(), [letter](char c) { return letter(c) || digit(c) || c == '_'; });
        }

        std::string spelling(CXCursor node) {
            const auto data = clang_getCursorSpelling(node);
            const auto raw = clang_getCString(data);

            std::string result = raw ? raw : "";

            clang_disposeString(data);

            return result;
        }

        bool record(CXCursorKind kind) {
            return kind == CXCursor_StructDecl || kind == CXCursor_ClassDecl || kind == CXCursor_ClassTemplate
                   || kind == CXCursor_ClassTemplatePartialSpecialization || kind == CXCursor_UnionDecl;
        }

        bool is_constexpr(CXCursor node) {
            const auto unit = clang_Cursor_getTranslationUnit(node);
            const auto range = clang_getCursorExtent(node);

            CXToken* tokens = nullptr;
            unsigned count = 0;

            clang_tokenize(unit, clang_getRange(clang_getRangeStart(range), clang_getCursorLocation(node)), &tokens, &count);

            bool found = false;

            for (unsigned i = 0; i < count; ++i) {
                if (clang_getTokenKind(tokens[i]) != CXToken_Keyword)
                    continue;

                const auto token = clang_getTokenSpelling(unit, tokens[i]);
                const std::string_view text = clang_getCString(token);

                found = text == "constexpr";
                clang_disposeString(token);

                if (found)
                    break;
            }

            clang_disposeTokens(unit, tokens, count);

            return found;
        }

        bool external_alias(CXCursor node, const std::string& name) {
            const auto original = clang_getTypeDeclaration(clang_getTypedefDeclUnderlyingType(node));

            if (clang_Cursor_isNull(original) || spelling(original) != name)
                return false;

            const auto location = clang_getCursorLocation(original);

            if (clang_Location_isInSystemHeader(location))
                return true;

            CXFile file{};

            clang_getFileLocation(location, &file, nullptr, nullptr, nullptr);

            if (!file || clang_Location_isFromMainFile(location))
                return false;

            const auto filename = clang_getFileName(file);
            const std::filesystem::path path(clang_getCString(filename));

            clang_disposeString(filename);

            for (const auto& component : path)
                if (component == "vcpkg_installed" || component == "third_party" || component == "vendor" || component == "_deps")
                    return true;

            return false;
        }

        bool fixture(CXCursor type) {
            if (clang_Cursor_isNull(type))
                return false;

            if (spelling(type) == "Test" && spelling(clang_getCursorSemanticParent(type)) == "testing")
                return true;

            return clang_visitChildren(type, [](CXCursor child, CXCursor, CXClientData) {
                if (child.kind != CXCursor_CXXBaseSpecifier)
                    return CXChildVisit_Continue;

                const auto base = clang_getTypeDeclaration(clang_getCanonicalType(clang_getCursorType(child)));

                return fixture(clang_getCursorDefinition(base)) ? CXChildVisit_Break : CXChildVisit_Continue;
            }, nullptr) != 0;
        }

        bool framework_method(CXCursor node, const std::string& name) {
            if (clang_Cursor_getNumArguments(node) != 0 || clang_getCursorResultType(node).kind != CXType_Void)
                return false;

            const bool suite = name == "SetUpTestSuite" || name == "TearDownTestSuite";
            const bool test = name == "SetUp" || name == "TearDown";

            if ((!suite && !test) || suite != static_cast<bool>(clang_CXXMethod_isStatic(node)))
                return false;

            return fixture(clang_getCursorDefinition(clang_getCursorSemanticParent(node)));
        }

        Convention method(CX_CXXAccessSpecifier access) {
            if (access == CX_CXXPrivate)
                return { 6, Style::Snake };

            if (access == CX_CXXProtected)
                return { 7, Style::Snake };

            return { 5, Style::Camel };
        }

        Convention field(CX_CXXAccessSpecifier access) {
            if (access == CX_CXXPrivate)
                return { 9, Style::Field };

            if (access == CX_CXXProtected)
                return { 10, Style::Field };

            return { 11, Style::Snake };
        }

        Convention variable(CXCursor node) {
            const auto parent = clang_getCursorSemanticParent(node).kind;
            const auto type = clang_getCanonicalType(clang_getCursorType(node));

            const bool global = parent == CXCursor_TranslationUnit || parent == CXCursor_Namespace || parent == CXCursor_LinkageSpec;

            if (is_constexpr(node) || (global && clang_isConstQualifiedType(type)))
                return { 14, Style::Upper };

            if (record(parent))
                return field(clang_getCXXAccessSpecifier(node));

            if (type.kind == CXType_Bool)
                return { 20, Style::Snake };

            return { global ? 0u : 12u, Style::Snake };
        }

        Convention convention(CXCursor node, const std::string& name) {
            const auto kind = node.kind == CXCursor_ClassTemplate || node.kind == CXCursor_ClassTemplatePartialSpecialization
                            ? clang_getTemplateCursorKind(node) : node.kind;

            switch (kind) {
                case CXCursor_ClassDecl:
                    return { 1, Style::Pascal };

                case CXCursor_StructDecl:
                    return { 2, Style::Pascal };

                case CXCursor_EnumDecl:
                    return { 3, Style::Pascal };

                case CXCursor_EnumConstantDecl:
                    return { 4, Style::Pascal };

                case CXCursor_CXXMethod:
                    if (framework_method(node, name))
                        return {};

                    return method(clang_getCXXAccessSpecifier(node));

                case CXCursor_FunctionTemplate:
                case CXCursor_FunctionDecl:
                    if (record(clang_getCursorSemanticParent(node).kind))
                        return method(clang_getCXXAccessSpecifier(node));

                    return { 8, Style::Snake };

                case CXCursor_FieldDecl:
                    return field(clang_getCXXAccessSpecifier(node));

                case CXCursor_UnexposedDecl:
                    if (name.starts_with('['))
                        return { 0, Style::Snake };

                    return variable(node);

                case CXCursor_VarDecl:
                    return variable(node);

                case CXCursor_ParmDecl:
                    return { 13, Style::Snake };

                case CXCursor_MacroDefinition:
                    return { 15, Style::Upper };

                case CXCursor_Namespace:
                case CXCursor_NamespaceAlias:
                    return { 16, Style::Snake };

                case CXCursor_TypeAliasDecl:
                case CXCursor_TypedefDecl:
                    return { external_alias(node, name) ? 0u : 17u, Style::Pascal };

                case CXCursor_TemplateTypeParameter:
                case CXCursor_TemplateTemplateParameter:
                    return { 18, Style::Pascal };

                default:
                    return { 0, Style::Snake };
            }
        }

        const char* expected(Style style) {
            switch (style) {
                case Style::Pascal:
                    return "PascalCase";

                case Style::Camel:
                    return "camelCase";

                case Style::Field:
                    return "snake_case_";

                case Style::Upper:
                    return "UPPER_CASE";

                default:
                    return "snake_case";
            }
        }

    }

    NamingRule::NamingRule(const SourceContext& source, Diagnostics& findings) : source_(source), findings_(findings) {}

    void NamingRule::check(CXCursor node) {
        if (!clang_isDeclaration(node.kind) && node.kind != CXCursor_MacroDefinition)
            return;

        const auto location = clang_getCursorLocation(node);

        if (!clang_Location_isFromMainFile(location))
            return;

        unsigned line = 0;
        unsigned offset = 0;

        clang_getExpansionLocation(location, nullptr, &line, nullptr, &offset);

        const auto name = spelling(node);

        if (name.empty() || !line || line > source_.lineCount() || offset >= source_.bytes().size())
            return;

        if (!source_.bytes().substr(offset).starts_with(name))
            return;

        const auto owner = clang_getCursorSemanticParent(node);
        const bool member = record(owner.kind) && clang_isCursorDefinition(node);

        if (!checked_filename_ && ((record(node.kind) && clang_isCursorDefinition(node)) || member)) {
            const auto stem = source_.path().stem().string();

            if (!joined_words(stem, true)) {
                const auto message = "Имя файла класса «" + stem + "» должно быть в PascalCase.";

                findings_.push_back({ source_.path(), 1, 1, Severity::Error, "BL-NAME-19", message });
            }

            checked_filename_ = true;
        }

        const bool overload = name.starts_with("operator") && name.size() > 8 && !lower(name[8]) && !capital(name[8]) && name[8] != '_';

        if (overload)
            return;

        const auto [number, style] = convention(node, name);

        if (!number)
            return;

        const bool joined = style == Style::Pascal || style == Style::Camel;
        const bool valid = joined ? joined_words(name, style == Style::Pascal) : separated_words(name, style);

        if (valid || !reported_.insert(offset).second)
            return;

        const auto prefix = source_.bytes().substr(0, offset);
        const auto bom = line == 1 && prefix.starts_with("\xEF\xBB\xBF") ? 3u : 0u;

        const auto column = 1 + SourceContext::visualWidth(prefix.substr(prefix.rfind('\n') + 1 + bom));

        const auto code = std::string(number < 10 ? "BL-NAME-0" : "BL-NAME-") + std::to_string(number);
        const auto message = "Для «" + name + "» требуется " + expected(style) + ".";

        findings_.push_back({ source_.path(), line, column, Severity::Error, code, message });
    }

}
