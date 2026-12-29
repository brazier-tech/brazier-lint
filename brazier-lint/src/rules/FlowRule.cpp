/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/rules/FlowRule.hpp"

namespace brazier_lint {

    namespace {

        using Cursor = CXCursor;
        using Nodes = std::vector<Cursor>;

        Position position(CXSourceLocation location) {
            Position p;

            clang_getExpansionLocation(location, nullptr, &p.line, &p.column, &p.offset);

            return p;
        }

        Position start(Cursor node) {
            return position(clang_getRangeStart(clang_getCursorExtent(node)));
        }

        Position finish(Cursor node) {
            return position(clang_getRangeEnd(clang_getCursorExtent(node)));
        }

        std::string value(CXString data) {
            const char* text = clang_getCString(data);
            std::string result = text ? text : "";

            clang_disposeString(data);

            return result;
        }

        Nodes children(Cursor node) {
            Nodes result;

            clang_visitChildren(node, [](Cursor item, Cursor, CXClientData data) {
                static_cast<Nodes*>(data)->push_back(item);

                return CXChildVisit_Continue;
            }, &result);

            return result;
        }

        bool control(CXCursorKind kind) {
            return kind == CXCursor_IfStmt || kind == CXCursor_ForStmt || kind == CXCursor_CXXForRangeStmt
                   || kind == CXCursor_WhileStmt || kind == CXCursor_DoStmt || kind == CXCursor_SwitchStmt || kind == CXCursor_CXXTryStmt;
        }

        struct Statement {
            Cursor node;
            Position first;
            unsigned last;
            bool flow{};
            bool exit{};
            bool log{};
            bool assertion{};
            bool call{};
            bool pair{};
        };

        class Flow {
        private:
            FlowChecks checks_;
            const SourceContext& source_;
            Diagnostics& results_;
            std::vector<Token> tokens_;
            CXFile main_file_{};
            std::set<unsigned> blocks_;
            std::set<unsigned> switches_;
            std::set<unsigned> branches_;
            std::set<unsigned> comment_lines_;

            std::size_t column(Position pos) const {
                if (!pos.line || pos.line > source_.line_count())
                    return 1;

                auto line = source_.line(pos.line);
                const auto bom = pos.line == 1 && source_.bytes().starts_with("\xEF\xBB\xBF") ? 3u : 0u;

                return 1 + SourceContext::visual_width(line.substr(0, pos.column > bom ? pos.column - bom - 1 : 0));
            }

            void emit(Position pos, std::string code, std::string message, Severity severity = Severity::Error) {
                results_.push_back({ source_.path(), std::max(1u, pos.line), column(pos), severity, std::move(code), std::move(message) });
            }

            bool blank(unsigned line) const {
                return line && line <= source_.line_count() && !comment_lines_.contains(line)
                       && source_.line(line).find_first_not_of(" \t") == std::string_view::npos;
            }

            bool separated(unsigned end, unsigned next) const {
                for (auto line = end + 1; line < next; ++line)
                    if (blank(line))
                        return true;

                return false;
            }

            std::size_t index(unsigned offset) const {
                const auto it = std::lower_bound(tokens_.begin(), tokens_.end(), offset, [](const Token& token, unsigned key) {
                    return token.pos.offset < key;
                });

                return static_cast<std::size_t>(it - tokens_.begin());
            }

            std::string_view word(std::size_t i) const {
                return i < tokens_.size() ? tokens_[i].text : "";
            }

            std::size_t close_paren(std::size_t i, std::size_t end) const {
                int depth = 0;

                for (; i < end; ++i) {
                    if (word(i) == "(")
                        ++depth;

                    if (word(i) == ")" && --depth == 0)
                        return i;
                }

                return end;
            }

            Statement describe(Cursor node) const {
                const auto first = start(node);

                const auto begin = index(first.offset);
                const auto end = index(finish(node).offset);

                const auto name = word(begin);
                Statement item{ node, first, finish(node).line };

                item.assertion = name.starts_with("EXPECT_") || name.starts_with("ASSERT_");
                item.flow = control(node.kind) && !item.assertion;

                item.exit = name == "return" || name == "co_return" || name == "continue" || name == "break" || name == "throw";
                item.call = node.kind == CXCursor_CallExpr || name == "co_await";

                auto expression = node;

                while (expression.kind == CXCursor_UnexposedExpr && !item.exit && !item.call) {
                    const auto inner = children(expression);

                    if (inner.size() != 1)
                        break;

                    expression = inner.front();
                    item.call = expression.kind == CXCursor_CallExpr;
                }

                if (item.call) {
                    const auto callee = clang_getCursorReferenced(expression);
                    const auto symbol = value(clang_getCursorSpelling(callee));

                    const bool op = symbol.starts_with("operator") && symbol != "operator()" && symbol.size() > 8 && name != "co_await";

                    if (op && !std::isalnum(static_cast<unsigned char>(symbol[8])) && symbol[8] != '_') {
                        const auto explicit_call = std::any_of(tokens_.begin() + begin, tokens_.begin() + end, [](const Token& t) {
                            return t.text == "operator";
                        });

                        if (!explicit_call) {
                            item.call = false;

                            return item;
                        }
                    }

                    if (symbol == "log")
                        item.log = value(clang_getCursorSpelling(clang_getCursorSemanticParent(callee))) == "Logger";

                    for (auto i = begin; i + 3 < end && !item.log; ++i) {
                        if (word(i) == "(")
                            break;

                        item.log = word(i) == "Logger" && word(i + 1) == "::" && word(i + 2) == "log" && word(i + 3) == "(";
                    }
                }

                return item;
            }

            static bool refers(Cursor node, Cursor variable) {
                if (node.kind == CXCursor_DeclRefExpr)
                    return clang_equalCursors(clang_getCursorReferenced(node), variable) != 0;

                if (node.kind != CXCursor_UnexposedExpr && node.kind != CXCursor_ParenExpr && node.kind != CXCursor_UnaryOperator)
                    return false;

                const auto inner = children(node);

                return inner.size() == 1 && refers(inner.front(), variable);
            }

            bool writes(Cursor node, Cursor variable) const {
                if (node.kind == CXCursor_LambdaExpr)
                    return false;

                if (node.kind == CXCursor_CallExpr) {
                    const auto callee = clang_getCursorReferenced(node);
                    const int count = std::min(clang_Cursor_getNumArguments(node), clang_Cursor_getNumArguments(callee));

                    for (int i = 0; i < count; ++i) {
                        const auto arg = clang_Cursor_getArgument(node, i);

                        if (!refers(arg, variable))
                            continue;

                        const auto param = clang_getCanonicalType(clang_getCursorType(clang_Cursor_getArgument(callee, i)));
                        const bool address = word(index(start(arg).offset)) == "&";

                        const bool writable = param.kind == CXType_LValueReference || (address && param.kind == CXType_Pointer);

                        if (writable && !clang_isConstQualifiedType(clang_getPointeeType(param)))
                            return true;
                    }
                }

                for (auto child : children(node))
                    if (writes(child, variable))
                        return true;

                return false;
            }

            bool output_pair(const Statement& left, const Statement& right) const {
                if (left.node.kind != CXCursor_DeclStmt || !right.call || right.log || right.assertion)
                    return false;

                const auto vars = children(left.node);

                if (vars.size() != 1 || vars.front().kind != CXCursor_VarDecl)
                    return false;

                const auto variable = vars.front();
                const auto id = index(position(clang_getCursorLocation(variable)).offset);

                return word(id + 1) == ";" && writes(right.node, variable);
            }

            void group(const std::vector<Statement>& items, std::size_t begin, std::size_t end) {
                const auto size = end - begin;

                if (size >= 2 && items[begin].log) {
                    emit(items[begin].first, "BL-LOG-GROUP", "Separate Logger::log calls with blank lines.", Severity::Warning);
                }
                else if (size >= 3) {
                    const auto message = "Consecutive statements: " + std::to_string(size) + ". Consider separating logical groups.";

                    emit(items[begin].first, "BL-GROUP", message, Severity::Warning);
                }
            }

            void sequence(std::vector<Statement> items) {
                if (items.empty())
                    return;

                for (std::size_t i = 1; i < items.size(); ++i) {
                    auto& prev = items[i - 1];
                    auto& cur = items[i];

                    if (!separated(prev.last, cur.first.line) && output_pair(prev, cur))
                        prev.pair = cur.pair = true;
                }

                std::size_t begin = 0;

                for (std::size_t i = 1; i < items.size(); ++i) {
                    const auto& a = items[i - 1];
                    const auto& b = items[i];

                    const bool gap = separated(a.last, b.first.line);
                    const bool inside_pair = a.pair && b.pair && a.node.kind == CXCursor_DeclStmt;

                    const auto report = [&](const char* code, const char* text) { emit(b.first, code, text); };

                    if (a.last == b.first.line)
                        report("BL-SAME-LINE", "Put each statement on its own line.");

                    if (!gap)
                        if (a.flow || b.flow) {
                            report("BL-CONTROL-GAP", "Separate the control statement with a blank line.");
                        }
                        else if (a.log != b.log) {
                            report("BL-LOG-GAP", "Separate Logger::log from surrounding code with a blank line.");
                        }
                        else if (a.assertion != b.assertion) {
                            report("BL-TEST-GAP", "Separate Google Test assertions from surrounding code with a blank line.");
                        }
                        else if (b.exit) {
                            report("BL-EXIT-GAP", "Insert a blank line before leaving the block.");
                        }
                        else if ((a.pair || b.pair) && !inside_pair) {
                            report("BL-OUTPUT-GAP", "Separate the output parameter declaration and call from surrounding code.");
                        }
                        else if (a.node.kind == CXCursor_DeclStmt && b.call && !inside_pair) {
                            report("BL-CALL-GAP", "Insert a blank line between declarations and a standalone call.");
                        }
                        else {
                            continue;
                        }

                    group(items, begin, i);
                    begin = i;
                }

                group(items, begin, items.size());
            }

            void switch_body(Cursor node, Cursor body) {
                switches_.insert(start(body).offset);

                const auto label_column = column(start(node)) + 4;

                bool has_default = false;
                bool seen = false;

                unsigned previous = 0;
                std::vector<Statement> items;

                for (auto part : children(body)) {
                    while (part.kind == CXCursor_CaseStmt || part.kind == CXCursor_DefaultStmt) {
                        const auto label = start(part);
                        const auto nested = children(part);

                        if (column(label) != label_column)
                            emit(label, "BL-CASE-INDENT", "Indent the label one level inside switch.");

                        if (seen) {
                            const bool gap = separated(previous, label.line);

                            constexpr auto TOGETHER = "Keep consecutive empty case labels together.";
                            constexpr auto SEPARATE = "Separate switch arms with a blank line.";

                            if (gap == items.empty())
                                emit(label, "BL-CASE-GAP", gap ? TOGETHER : SEPARATE);
                        }

                        sequence(std::move(items));
                        items.clear();

                        seen = true;
                        previous = label.line;

                        has_default |= part.kind == CXCursor_DefaultStmt;

                        if (nested.empty())
                            break;

                        part = nested.back();
                    }

                    if (part.kind == CXCursor_DefaultStmt || part.kind == CXCursor_CaseStmt)
                        continue;

                    const auto item = describe(part);

                    if (item.first.line && column(item.first) != label_column + 4 && part.kind != CXCursor_CompoundStmt)
                        emit(item.first, "BL-CASE-BODY", "Indent the statement one level below the label.");

                    items.push_back(item);
                    previous = item.last;
                }

                sequence(std::move(items));

                if (!has_default)
                    emit(start(node), "BL-DEFAULT", "This switch has no default case.", Severity::Warning);
            }

            void check_body(Cursor body, bool braces, Position owner, unsigned header_end, bool loop, bool in_chain = false) {
                const auto first = start(body);
                const auto is_block = body.kind == CXCursor_CompoundStmt;

                if (braces && !is_block)
                    emit(first, "BL-BRACES", "Enclose this branch in braces.");

                if (is_block) {
                    const auto nodes = children(body);

                    if (!in_chain && !braces && nodes.size() == 1)
                        emit(first, "BL-BRACES", "Remove braces around a single statement.");

                    if (loop && nodes.empty() && finish(body).offset != first.offset + 2)
                        emit(first, "BL-EMPTY-LOOP", "Write an empty loop body as {}.");

                    if (loop && !nodes.empty() && start(nodes.front()).line == first.line)
                        emit(first, "BL-BODY-LINE", "Start the loop body on a new line.");

                    return;
                }

                if (loop && body.kind == CXCursor_NullStmt) {
                    emit(first, "BL-EMPTY-LOOP", "Use {} instead of an empty statement.");

                    return;
                }

                if (!braces && (first.line != header_end + 1 || column(first) != column(owner) + 4))
                    emit(first, "BL-BODY-LINE", "Put the single statement on the next line, indented by four columns.");
            }

            void linked(Cursor previous, std::size_t next) {
                if (next >= tokens_.size() || (word(next) != "else" && word(next) != "catch" && word(next) != "while"))
                    return;

                const auto keyword = tokens_[next].pos;

                if (separated(finish(previous).line, keyword.line))
                    emit(keyword, "BL-LINK-GAP", "Remove the blank line between related branches.");

                if (word(next) != "while" && finish(previous).line == keyword.line)
                    emit(keyword, "BL-LINK-LINE", "Start else or catch on a new line.");
            }

            void condition(Cursor node, Position chain_owner = {}) {
                const auto first = start(node);

                const auto begin = index(first.offset);
                const auto end = index(finish(node).offset);

                if (begin >= end || !branches_.insert(first.offset).second)
                    return;

                if (word(begin) != "if" && word(begin) != "do" && word(begin) != "while" && word(begin) != "for" && word(begin) != "switch")
                    return;

                const auto nodes = children(node);

                if (nodes.empty())
                    return;

                if (node.kind == CXCursor_SwitchStmt) {
                    if (nodes.back().kind == CXCursor_CompoundStmt)
                        switch_body(node, nodes.back());

                    return;
                }

                if (node.kind == CXCursor_DoStmt) {
                    check_body(nodes.front(), true, first, first.line, true);

                    const auto next = index(finish(nodes.front()).offset);

                    if (word(next) == "while")
                        linked(nodes.front(), next);

                    return;
                }

                const auto close = close_paren(begin, end);

                if (close == end)
                    return;

                const bool is_if = node.kind == CXCursor_IfStmt;
                const auto header_end = tokens_[close].pos.line;

                if (first.line != header_end && (is_if || node.kind == CXCursor_WhileStmt)) {
                    constexpr auto LOOP_MESSAGE = "Keep the loop condition on one line and reevaluate it each iteration.";
                    const auto message = is_if ? "Extract the condition into a const bool." : LOOP_MESSAGE;

                    emit(first, "BL-CONDITION", message, Severity::Warning);
                }

                auto first_body = std::find_if(nodes.begin(), nodes.end(), [&](Cursor child) {
                    return start(child).offset > tokens_[close].pos.offset;
                });

                if (first_body == nodes.end())
                    return;

                const bool has_else = is_if && nodes.end() - first_body >= 2;

                const auto owner = chain_owner.line ? chain_owner : first;

                check_body(*first_body, false, owner, header_end, !is_if, has_else || chain_owner.line != 0);

                if (!has_else)
                    return;

                auto alternative = nodes.back();

                const auto next = index(finish(*first_body).offset);
                const auto keyword = word(next) == ";" ? next + 1 : next;

                if (word(keyword) == "else")
                    linked(*first_body, keyword);

                if (alternative.kind == CXCursor_IfStmt) {
                    condition(alternative, owner);
                }
                else {
                    const auto else_line = word(keyword) == "else" ? tokens_[keyword].pos.line : header_end;

                    check_body(alternative, false, owner, else_line, false, true);
                }
            }

            void block(Cursor node) {
                const auto first = start(node);
                const auto last = finish(node);

                if (!blocks_.insert(first.offset).second || word(index(first.offset)) != "{")
                    return;

                if (first.line + 1 < last.line && blank(first.line + 1))
                    emit(first, "BL-BLOCK-START", "Remove the blank line at the start of the block.");

                if (first.line + 1 < last.line && blank(last.line - 1) && index(last.offset) > 0)
                    emit(tokens_[index(last.offset) - 1].pos, "BL-BLOCK-END", "Remove the blank line before the closing brace.");

                if (switches_.contains(first.offset))
                    return;

                std::vector<Statement> items;

                for (auto part : children(node)) {
                    const auto item = describe(part);

                    if (item.first.offset <= first.offset || item.first.offset >= last.offset)
                        continue;

                    const bool macro_end = !items.empty() && items.back().assertion && items.back().last == item.first.line;

                    if (macro_end && part.kind == CXCursor_NullStmt)
                        continue;

                    if (!items.empty() && item.first.offset == items.back().first.offset)
                        continue;

                    items.push_back(item);
                }

                sequence(std::move(items));
            }

            void visit(Cursor node) {
                if (node.kind == CXCursor_CompoundStmt) {
                    block(node);
                }
                else if (node.kind == CXCursor_CXXTryStmt && word(index(start(node).offset)) == "try") {
                    const auto nodes = children(node);

                    for (std::size_t i = 1; i < nodes.size(); ++i)
                        linked(nodes[i - 1], index(start(nodes[i]).offset));
                }
                else if (control(node.kind)) {
                    condition(node);
                }
            }

        public:
            Flow(const SourceContext& input, Diagnostics& findings)
                : checks_{ {}, {}, {}, NamingRule(input, findings), {} }, source_(input), results_(findings) {}

            void run(CXTranslationUnit unit, const char* file_name) {
                auto file = clang_getFile(unit, file_name);

                main_file_ = file;

                if (!file) {
                    emit({ 1, 1, 0 }, "BL-CLANG", "Clang could not open the main file.");

                    return;
                }

                const auto location = [&](unsigned offset) { return clang_getLocationForOffset(unit, file, offset); };
                const auto range = clang_getRange(location(0), location(static_cast<unsigned>(source_.bytes().size())));

                CXToken* raw = nullptr;
                unsigned size = 0;

                clang_tokenize(unit, range, &raw, &size);

                bool preamble = true;

                for (unsigned i = 0; i < size; ++i) {
                    const auto extent = clang_getTokenExtent(unit, raw[i]);

                    const auto pos = position(clang_getRangeStart(extent));
                    const auto end = position(clang_getRangeEnd(extent));

                    if (pos.offset > end.offset || end.offset > source_.bytes().size())
                        continue;

                    const auto spelling = source_.bytes().substr(pos.offset, end.offset - pos.offset);

                    if (clang_getTokenKind(raw[i]) == CXToken_Comment) {
                        const bool marker = spelling.find("Copyright") != spelling.npos || spelling.find("SPDX-License-Identifier:") != spelling.npos;
                        const bool license = preamble && marker;

                        const auto prefix = spelling.substr(0, 3);
                        const bool malformed = prefix != "/**" && prefix != "/*!" && spelling.starts_with("/*")
                                               && (spelling.find("@brief") != spelling.npos || spelling.find("\\brief") != spelling.npos);

                        const bool doc = malformed || prefix == "/**" || prefix == "///" || prefix == "/*!" || prefix == "//!";

                        if (!license && doc && source_.path().extension() == ".hpp")
                            checks_.documentation.collect({ pos, spelling }, source_);

                        if (!license && !doc)
                            emit(pos, "BL-COMMENT", "Check whether this comment is necessary.", Severity::Warning);

                        if (!license && doc && source_.path().extension() == ".cpp")
                            emit(pos, "BL-DOC-CPP", "Move Doxygen documentation to the .hpp file.");

                        for (auto line = pos.line; line <= end.line; ++line)
                            comment_lines_.insert(line);

                        continue;
                    }

                    preamble = false;

                    tokens_.push_back({ pos, spelling });
                }

                clang_disposeTokens(unit, raw, size);

                bool valid = true;

                for (unsigned i = 0; i < clang_getNumDiagnostics(unit); ++i) {
                    auto diagnostic = clang_getDiagnostic(unit, i);

                    const auto where = clang_getDiagnosticLocation(diagnostic);
                    const auto option = value(clang_getDiagnosticOption(diagnostic, nullptr));

                    if (option == "-Wimplicit-fallthrough" && clang_Location_isFromMainFile(where))
                        emit(position(where), "BL-FALLTHROUGH", "Add [[fallthrough]]; or end this switch arm.");

                    if (clang_getDiagnosticSeverity(diagnostic) >= CXDiagnostic_Error) {
                        const auto pos = clang_Location_isFromMainFile(where) ? position(where) : Position{ 1, 1, 0 };

                        emit(pos, "BL-CLANG", value(clang_formatDiagnostic(diagnostic, clang_defaultDiagnosticDisplayOptions())));
                        clang_disposeDiagnostic(diagnostic);

                        valid = false;

                        break;
                    }

                    clang_disposeDiagnostic(diagnostic);
                }

                if (!valid) {
                    clang_visitChildren(clang_getTranslationUnitCursor(unit), [](Cursor node, Cursor, CXClientData data) {
                        if (node.kind == CXCursor_InclusionDirective && clang_Location_isFromMainFile(clang_getCursorLocation(node)))
                            static_cast<Flow*>(data)->checks_.includes.collect(node);

                        return CXChildVisit_Continue;
                    }, this);

                    checks_.includes.check(unit, source_, tokens_, results_, false);

                    return;
                }

                clang_visitChildren(clang_getTranslationUnitCursor(unit), [](Cursor node, Cursor, CXClientData data) {
                    CXFile expanded{};

                    clang_getExpansionLocation(clang_getCursorLocation(node), &expanded, nullptr, nullptr, nullptr);

                    if (!expanded && clang_isExpression(node.kind)) {
                        const auto begin = clang_getRangeStart(clang_getCursorExtent(node));

                        clang_getExpansionLocation(begin, &expanded, nullptr, nullptr, nullptr);
                    }

                    if (expanded != static_cast<Flow*>(data)->main_file_)
                        return CXChildVisit_Continue;

                    auto& pass = *static_cast<Flow*>(data);

                    ClassRule::check(node, pass.source_, pass.results_);

                    if (node.kind == CXCursor_InclusionDirective)
                        pass.checks_.includes.collect(node);

                    pass.checks_.formatting.collect(node);
                    pass.checks_.naming.check(node);

                    if (pass.source_.path().extension() == ".hpp") {
                        pass.checks_.documentation.check(node, pass.source_, pass.results_);
                        pass.checks_.header.check(node, pass.source_, pass.tokens_, pass.results_);
                    }

                    pass.visit(node);

                    return CXChildVisit_Recurse;
                }, this);

                checks_.includes.check(unit, source_, tokens_, results_);
                checks_.documentation.finish(source_, results_);

                checks_.formatting.check(source_, tokens_, results_);
            }
        };

    }

    FlowRule::FlowRule(std::vector<std::string> flags) : flags_(std::move(flags)) {}

    void FlowRule::check(const SourceContext& source, Diagnostics& findings) const {
        if (source.path().extension() != ".cpp" && source.path().extension() != ".hpp")
            return;

        std::unique_ptr<void, decltype(&clang_disposeIndex)> index(clang_createIndex(0, 0), clang_disposeIndex);

        const auto path = std::filesystem::absolute(source.path()).string();
        CXUnsavedFile snapshot{ path.c_str(), source.bytes().data(), static_cast<unsigned long>(source.bytes().size()) };

        std::vector<const char*> args{ "-xc++", "-std=c++20" };

        static const auto resource = resource_flag();

        const auto explicit_resource = [](const auto& flag) { return flag == "-resource-dir" || flag.starts_with("-resource-dir="); };

        if (!resource.empty() && std::none_of(flags_.begin(), flags_.end(), explicit_resource))
            args.push_back(resource.c_str());

        for (const auto& flag : flags_)
            args.push_back(flag.c_str());

        args.push_back("-Wimplicit-fallthrough");
        args.push_back("-Wno-error=implicit-fallthrough");

        const auto count = static_cast<int>(args.size());
        const auto options = CXTranslationUnit_DetailedPreprocessingRecord;

        const auto parsed = clang_parseTranslationUnit(index.get(), path.c_str(), args.data(), count, &snapshot, 1, options);
        std::unique_ptr<CXTranslationUnitImpl, decltype(&clang_disposeTranslationUnit)> unit(parsed, clang_disposeTranslationUnit);

        if (!unit) {
            findings.push_back({ source.path(), 1, 1, Severity::Error, "BL-CLANG", "Clang could not create the translation unit." });

            return;
        }

        Flow(source, findings).run(unit.get(), path.c_str());
    }

}
