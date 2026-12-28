/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/rules/ClassRule.hpp"

namespace brazier_lint {

    namespace {

        struct Location {
            unsigned line{};
            unsigned column{};
        };

        Location locate(CXSourceLocation location) {
            Location pos;

            clang_getExpansionLocation(location, nullptr, &pos.line, &pos.column, nullptr);

            return pos;
        }

        bool member(CXCursorKind kind) {
            return clang_isDeclaration(kind) && kind != CXCursor_TemplateTypeParameter
                   && kind != CXCursor_NonTypeTemplateParameter && kind != CXCursor_TemplateTemplateParameter;
        }

        std::vector<CXCursor> members(CXCursor node) {
            std::vector<CXCursor> result;

            clang_visitChildren(node, [](CXCursor child, CXCursor, CXClientData data) {
                if (member(child.kind))
                    static_cast<std::vector<CXCursor>*>(data)->push_back(child);

                return CXChildVisit_Continue;
            }, &result);

            return result;
        }

        bool method(CXCursorKind kind) {
            return kind == CXCursor_CXXMethod || kind == CXCursor_Constructor || kind == CXCursor_Destructor
                   || kind == CXCursor_ConversionFunction || kind == CXCursor_FunctionTemplate;
        }

        bool blank(const SourceContext& source, unsigned line) {
            return line && line <= source.line_count() && source.line(line).find_first_not_of(" \t") == std::string_view::npos;
        }

        int priority(CX_CXXAccessSpecifier access) {
            if (access == CX_CXXPrivate)
                return 1;

            return access == CX_CXXProtected ? 2 : 3;
        }

        struct Layout {
            const SourceContext& source;
            Diagnostics& findings;

            std::set<CX_CXXAccessSpecifier> seen;
            Location label;

            int highest = 0;
            unsigned previous_end = 0;

            bool populated = false;
            bool has_method = false;
            bool documented = false;

            void report(Location pos, std::string code, std::string message, Severity severity = Severity::Error) const {
                const auto bom = pos.line == 1 && source.bytes().starts_with("\xEF\xBB\xBF") ? 3u : 0u;
                const auto prefix = source.line(pos.line).substr(0, pos.column > bom ? pos.column - bom - 1 : 0);

                const auto column = 1 + SourceContext::visual_width(prefix);

                findings.push_back({ source.path(), pos.line, column, severity, "BL-CLASS-" + code, std::move(message) });
            }

            void finish() const {
                if (label.line && !populated)
                    report(label, "EMPTY", "Empty access section.");
            }

            void section(CXCursor node, Location start, unsigned end) {
                finish();

                if ((label.line || populated) && !blank(source, start.line - 1))
                    report(start, "GAP", "Insert a blank line before the next access section.");

                if (blank(source, end + 1))
                    report(start, "START", "Remove the blank line after the access label.");

                const auto access = clang_getCXXAccessSpecifier(node);
                const auto rank = priority(access);

                if (!seen.insert(access).second)
                    report(start, "REPEAT", "Repeated access label.", Severity::Warning);

                if (rank < highest)
                    report(start, "ORDER", "Order access sections as private, protected, public.", Severity::Warning);

                highest = std::max(highest, rank);
                label = start;

                populated = false;
                has_method = false;

                documented = false;
            }

            void declaration(CXCursor node, Location start, unsigned end, bool explicit_access) {
                if (explicit_access && !label.line && !populated)
                    report(start, "ACCESS", "Specify access explicitly before the first class member.");

                const bool field = node.kind == CXCursor_FieldDecl || node.kind == CXCursor_VarDecl;
                const bool callable = method(node.kind);

                if (field && has_method)
                    report(start, "FIELD", "Declare fields before methods in this access section.", Severity::Warning);

                const auto range = clang_Cursor_getCommentRange(node);
                const auto comment = locate(clang_getRangeStart(range));

                const bool block = (field || callable) && comment.line > previous_end && comment.line <= start.line;

                if (documented && block && !blank(source, comment.line - 1))
                    report(comment, "MEMBER-GAP", "Separate documented members with a blank line.");

                documented = block;
                previous_end = end;

                populated = true;
                has_method = has_method || callable;
            }
        };

    }

    void ClassRule::check(CXCursor node, const SourceContext& source, Diagnostics& findings) {
        auto kind = node.kind;

        if (kind == CXCursor_ClassTemplate || kind == CXCursor_ClassTemplatePartialSpecialization)
            kind = clang_getTemplateCursorKind(node);

        if ((kind != CXCursor_ClassDecl && kind != CXCursor_StructDecl) || !clang_isCursorDefinition(node))
            return;

        if (!clang_Location_isFromMainFile(clang_getRangeStart(clang_getCursorExtent(node))))
            return;

        Layout layout{ source, findings, {}, {} };

        for (const auto child : members(node)) {
            const auto range = clang_getCursorExtent(child);
            const auto start = locate(clang_getRangeStart(range));

            if (!start.line || start.line > source.line_count())
                continue;

            const auto end = locate(clang_getRangeEnd(range)).line;

            if (child.kind == CXCursor_CXXAccessSpecifier) {
                layout.section(child, start, end);
            }
            else {
                layout.declaration(child, start, end, kind == CXCursor_ClassDecl);
            }
        }

        layout.finish();
    }

}
