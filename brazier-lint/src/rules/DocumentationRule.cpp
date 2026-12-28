/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/rules/DocumentationRule.hpp"

#include <algorithm>
#include <regex>
#include <set>

namespace brazier_lint {

    namespace {

        Position locate(CXSourceLocation location) {
            Position pos;

            clang_getExpansionLocation(location, nullptr, &pos.line, &pos.column, &pos.offset);

            return pos;
        }

        std::string spelling(CXCursor node) {
            const auto value = clang_getCursorSpelling(node);
            const auto* raw = clang_getCString(value);

            std::string result(raw ? raw : "");

            clang_disposeString(value);

            return result;
        }

        struct Report {
            const SourceContext& source;
            Diagnostics& findings;
            Position pos;

            void operator()(std::string code, std::string message, Severity severity = Severity::Error) const {
                const auto prefix = source.line(pos.line).substr(0, pos.column - 1);
                const auto column = 1 + SourceContext::visualWidth(prefix);

                findings.push_back({ source.path(), pos.line, column, severity, "BL-DOC-" + code, std::move(message) });
            }
        };

        using Tags = std::map<std::string, std::vector<std::string>>;

        std::string trim(std::string text) {
            const auto start = text.find_first_not_of(" \t\r\n");

            if (start == text.npos)
                return {};

            return text.substr(start, text.find_last_not_of(" \t\r\n") - start + 1);
        }

        Tags parse(Token token, const Report& report) {
            static const std::regex leader(R"(\r?\n[ \t]*(?:///|//!|\*)?[ \t]*)");
            static const std::regex tag(R"((?:^|\s)[@\\]([a-zA-Z]+)\b)");

            static const std::regex cyrillic(R"([\xD0-\xD3][\x80-\xBF])");

            const bool malformed = token.text.starts_with("/*") && !token.text.starts_with("/**") && !token.text.starts_with("/*!");

            if (malformed)
                report("FORMAT", "Expected '/**' instead of '/*' to begin a Doxygen comment.");

            auto body = token.text.substr(malformed ? 2 : 3);

            if (body.starts_with("<"))
                body.remove_prefix(1);

            if (body.ends_with("*/"))
                body.remove_suffix(2);

            const auto paragraphs = trim(std::regex_replace(std::string(body), leader, "\n"));
            const auto text = std::regex_replace(std::string(body), leader, " ");
            Tags tags;

            for (std::sregex_iterator it(text.begin(), text.end(), tag), end; it != end;) {
                const auto name = (*it)[1].str();
                const auto start = it->position() + it->length();

                ++it;

                const auto stop = it == end ? text.size() : static_cast<std::size_t>(it->position());

                tags[name].push_back(trim(text.substr(start, stop - start)));
            }

            if (std::regex_search(text, cyrillic))
                report("LANGUAGE", "Write documentation in English.");

            if (!tags.contains("brief") || tags.at("brief").front().empty())
                report("BRIEF", "Add a nonempty @brief.");

            const bool brief_only = tags.size() == 1 && tags.contains("brief") && paragraphs.find("\n\n") == paragraphs.npos;

            if (brief_only && !malformed && (!token.text.starts_with("/**") || token.text.find('\n') != token.text.npos))
                report("LAYOUT", "Put a standalone brief on one line as /** @brief ... */.");

            return tags;
        }

        bool callable(CXCursorKind kind) {
            return kind == CXCursor_FunctionDecl || kind == CXCursor_CXXMethod || kind == CXCursor_FunctionTemplate
                   || kind == CXCursor_Constructor || kind == CXCursor_Destructor || kind == CXCursor_ConversionFunction;
        }

        bool required(CXCursor node) {
            const auto parent = clang_getCursorSemanticParent(node).kind;

            if (callable(parent) || parent == CXCursor_LambdaExpr)
                return false;

            if (node.kind == CXCursor_VarDecl)
                return parent == CXCursor_ClassDecl || parent == CXCursor_StructDecl || parent == CXCursor_ClassTemplate;

            return callable(node.kind) || node.kind == CXCursor_ClassDecl || node.kind == CXCursor_StructDecl
                   || node.kind == CXCursor_ClassTemplate || node.kind == CXCursor_ClassTemplatePartialSpecialization
                   || node.kind == CXCursor_FieldDecl || node.kind == CXCursor_EnumDecl || node.kind == CXCursor_EnumConstantDecl;
        }

        struct Signature {
            std::vector<std::string> params;
            std::vector<std::string> templates;
            bool throws = false;
        };

        CXChildVisitResult inspect(CXCursor child, CXCursor parent, CXClientData data) {
            auto& signature = *static_cast<Signature*>(data);

            const bool generic = child.kind == CXCursor_TemplateTypeParameter || child.kind == CXCursor_NonTypeTemplateParameter
                                 || child.kind == CXCursor_TemplateTemplateParameter;

            if (child.kind == CXCursor_ParmDecl && callable(parent.kind)) {
                signature.params.push_back(spelling(child));
            }
            else if (generic) {
                signature.templates.push_back(spelling(child));
            }
            else if (child.kind == CXCursor_CXXThrowExpr) {
                signature.throws = true;
            }
            else if (child.kind != CXCursor_LambdaExpr && !clang_isDeclaration(child.kind) && child.kind != CXCursor_CXXTryStmt) {
                return CXChildVisit_Recurse;
            }

            return CXChildVisit_Continue;
        }

        void parameters(const std::vector<std::string>& names, const Tags& tags, bool generic, const Report& report) {
            const std::string tag = generic ? "tparam" : "param";
            const std::string code = generic ? "TPARAM" : "PARAM";

            std::set<std::string> seen;

            if (tags.contains(tag))
                for (auto entry : tags.at(tag)) {
                    if (!generic && entry.starts_with('[') && entry.find(']') != entry.npos)
                        entry = trim(entry.substr(entry.find(']') + 1));

                    const auto split = entry.find_first_of(" \t");
                    const auto name = entry.substr(0, split);

                    if (name.empty() || std::find(names.begin(), names.end(), name) == names.end()) {
                        report(code, "Unknown parameter @" + tag + " " + name + ".");
                    }
                    else if (!seen.insert(name).second) {
                        report(code, "Duplicate @" + tag + " " + name + ".");
                    }
                    else if (split == entry.npos) {
                        report(code, "Add a description for @" + tag + " " + name + ".");
                    }
                }

            for (const auto& name : names)
                if (!seen.contains(name))
                    report(code, "Add @" + tag + " " + name + " with a description.");
        }

    }

    void DocumentationRule::collect(Token token, const SourceContext& source) {
        if (token.text.starts_with("//") && !comments_.empty()) {
            auto& last = comments_.rbegin()->second;
            const auto end = last.pos.offset + last.text.size();

            const auto gap = source.bytes().substr(end, token.pos.offset - end);

            if (last.text.starts_with("//") && trim(std::string(gap)).empty() && std::count(gap.begin(), gap.end(), '\n') == 1) {
                last.text = source.bytes().substr(last.pos.offset, token.pos.offset + token.text.size() - last.pos.offset);

                return;
            }
        }

        comments_.emplace(token.pos.offset, token);
    }

    void DocumentationRule::check(CXCursor node, const SourceContext& source, Diagnostics& findings) {
        if (!clang_isDeclaration(node.kind) || !required(node))
            return;

        const auto location = clang_getCursorLocation(node);
        const auto pos = locate(location);

        if (!clang_Location_isFromMainFile(location) || !pos.line || (spelling(node).empty() && node.kind != CXCursor_EnumDecl))
            return;

        const auto extent = clang_getCursorExtent(node);
        const auto start = locate(clang_getRangeStart(extent));

        const auto range = clang_Cursor_getCommentRange(node);
        auto it = comments_.end();

        if (!clang_Range_isNull(range) && clang_Location_isFromMainFile(clang_getRangeStart(range)))
            it = comments_.find(locate(clang_getRangeStart(range)).offset);

        if (it == comments_.end()) {
            auto next = comments_.lower_bound(start.offset);

            if (next != comments_.begin()) {
                const auto previous = std::prev(next);
                const auto end = previous->first + previous->second.text.size();

                if (end <= start.offset && trim(std::string(source.bytes().substr(end, start.offset - end))).empty())
                    it = previous;
            }
        }

        const Report report{ source, findings, pos };

        if (it == comments_.end()) {
            report("MISSING", "Missing Doxygen documentation for " + spelling(node) + ".");

            return;
        }

        const auto token = it->second;

        comments_.erase(it);

        const auto end = token.pos.offset + token.text.size();

        if (end <= start.offset) {
            const auto gap = source.bytes().substr(end, start.offset - end);
            static const std::regex blank(R"(\n[ \t\r]*\n)");

            if (std::regex_search(gap.begin(), gap.end(), blank))
                report("GAP", "Remove the blank line between the documentation and declaration.");
        }

        const auto tags = parse(token, { source, findings, token.pos });
        Signature signature;

        clang_visitChildren(node, inspect, &signature);

        const auto stop = locate(clang_getRangeEnd(extent)).offset;
        const auto text = source.bytes().substr(start.offset, stop - start.offset);

        static const std::regex special(R"(=\s*(delete|default)\s*$)");

        if (callable(node.kind) && std::regex_search(text.begin(), text.end(), special))
            std::erase(signature.params, std::string{});

        parameters(signature.params, tags, false, report);
        parameters(signature.templates, tags, true, report);

        if (!callable(node.kind))
            return;

        const auto result = clang_getCanonicalType(clang_getCursorResultType(node)).kind;
        const bool returns = result != CXType_Invalid && result != CXType_Void
                             && node.kind != CXCursor_Constructor && node.kind != CXCursor_Destructor;

        if (returns && (!tags.contains("return") || tags.at("return").front().empty()))
            report("RETURN", "Describe the result with @return.");

        const auto spec = clang_getCursorExceptionSpecificationType(node);

        static const std::regex may_throw(R"(\bnoexcept\s*\(\s*false\s*\))");

        const bool computed = spec == CXCursor_ExceptionSpecificationKind_ComputedNoexcept;
        const bool explicit_throw = computed && std::regex_search(text.begin(), text.end(), may_throw);

        if ((signature.throws || explicit_throw) && spec != CXCursor_ExceptionSpecificationKind_BasicNoexcept && !tags.contains("throws"))
            report("THROWS", "Document possible exceptions with @throws.", Severity::Warning);
    }

    void DocumentationRule::finish(const SourceContext& source, Diagnostics& findings) const {
        for (const auto& [offset, token] : comments_)
            parse(token, { source, findings, token.pos });
    }

}
