/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/rules/HeaderRule.hpp"

#include <algorithm>

namespace brazier_lint {

    namespace {

        bool candidate(CXCursorKind kind) {
            return kind == CXCursor_FunctionDecl || kind == CXCursor_CXXMethod || kind == CXCursor_Constructor
                   || kind == CXCursor_Destructor || kind == CXCursor_ConversionFunction;
        }

        bool templated(CXCursor node) {
            auto parent = clang_getCursorSemanticParent(node);

            while (!clang_Cursor_isNull(parent)) {
                const auto kind = parent.kind;
                const bool generic = kind == CXCursor_ClassTemplate || kind == CXCursor_ClassTemplatePartialSpecialization;

                if (generic || kind == CXCursor_FunctionTemplate)
                    return true;

                parent = clang_getCursorSemanticParent(parent);
            }

            return false;
        }

        CXCursor definition_body(CXCursor node) {
            auto body = clang_getNullCursor();

            clang_visitChildren(node, [](CXCursor child, CXCursor, CXClientData data) {
                if (child.kind != CXCursor_CompoundStmt && child.kind != CXCursor_CXXTryStmt)
                    return CXChildVisit_Continue;

                *static_cast<CXCursor*>(data) = child;

                return CXChildVisit_Break;
            }, &body);

            return body;
        }

        bool empty_virtual(CXCursor node, CXCursor body) {
            if (node.kind != CXCursor_CXXMethod && node.kind != CXCursor_ConversionFunction)
                return false;

            if (!clang_CXXMethod_isVirtual(node) || body.kind != CXCursor_CompoundStmt)
                return false;

            return !clang_visitChildren(body, [](CXCursor, CXCursor, CXClientData) { return CXChildVisit_Break; }, nullptr);
        }

        unsigned start_offset(CXCursor node) {
            unsigned offset{};

            clang_getExpansionLocation(clang_getRangeStart(clang_getCursorExtent(node)), nullptr, nullptr, nullptr, &offset);

            return offset;
        }

    }

    void HeaderRule::check(CXCursor node, const SourceContext& source, const std::vector<Token>& tokens, Diagnostics& findings) {
        if (!candidate(node.kind) || !clang_isCursorDefinition(node) || templated(node))
            return;

        if (clang_CXXMethod_isDefaulted(node))
            return;

        const auto body = definition_body(node);

        if (clang_Cursor_isNull(body) || empty_virtual(node, body))
            return;

        const auto location = clang_getCursorLocation(node);
        Position pos;

        clang_getExpansionLocation(location, nullptr, &pos.line, &pos.column, &pos.offset);

        if (!pos.line || pos.line > source.lineCount())
            return;

        const auto first = std::lower_bound(tokens.begin(), tokens.end(), start_offset(node), [](const Token& token, unsigned offset) {
            return token.pos.offset < offset;
        });

        bool explicit_inline = false;

        for (auto it = first; it != tokens.end() && it->pos.offset < pos.offset; ++it) {
            if (it->text == "constexpr" || it->text == "consteval")
                return;

            if (it->text == "inline")
                explicit_inline = true;
        }

        if (!reported_.insert(start_offset(body)).second)
            return;

        const auto line = source.line(pos.line);
        const auto bom = pos.line == 1 && source.bytes().starts_with("\xEF\xBB\xBF") ? 3u : 0u;

        const auto column = 1 + SourceContext::visualWidth(line.substr(0, pos.column > bom ? pos.column - bom - 1 : 0));
        std::string message = "Consider moving the definition from .hpp to .cpp.";

        if (explicit_inline)
            message += " Reconsider the inline specifier when moving it.";

        findings.push_back({ source.path(), pos.line, column, Severity::Warning, "BL-HEADER", std::move(message) });
    }

}
