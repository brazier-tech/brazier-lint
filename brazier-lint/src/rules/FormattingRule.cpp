/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/rules/FormattingRule.hpp"

#include <algorithm>
#include <set>
#include <map>
#include <utility>

namespace brazier_lint {

    namespace {

        using Index = std::size_t;
        using Text = std::string_view;

        constexpr Index NONE = Text::npos;

        unsigned offset(CXSourceLocation location) {
            unsigned result{};

            clang_getExpansionLocation(location, nullptr, nullptr, nullptr, &result);

            return result;
        }

        std::vector<CXCursor> children(CXCursor node) {
            std::vector<CXCursor> result;

            clang_visitChildren(node, [](CXCursor child, CXCursor, CXClientData data) {
                static_cast<std::vector<CXCursor>*>(data)->push_back(child);

                return CXChildVisit_Continue;
            }, &result);

            return result;
        }

        bool one_of(Text word, std::initializer_list<Text> values) {
            return std::find(values.begin(), values.end(), word) != values.end();
        }

        bool function(CXCursorKind kind) {
            return kind == CXCursor_FunctionDecl || kind == CXCursor_CXXMethod || kind == CXCursor_Constructor
                   || kind == CXCursor_Destructor || kind == CXCursor_FunctionTemplate || kind == CXCursor_ConversionFunction;
        }

        bool control(CXCursorKind kind) {
            return kind == CXCursor_IfStmt || kind == CXCursor_ForStmt || kind == CXCursor_CXXForRangeStmt
                   || kind == CXCursor_WhileStmt || kind == CXCursor_SwitchStmt || kind == CXCursor_CXXCatchStmt;
        }

        bool record(CXCursorKind kind) {
            return kind == CXCursor_ClassDecl || kind == CXCursor_StructDecl || kind == CXCursor_EnumDecl
                   || kind == CXCursor_UnionDecl || kind == CXCursor_ClassTemplate || kind == CXCursor_ClassTemplatePartialSpecialization;
        }

        bool binary(Text word) {
            const bool assignment = one_of(word, { "=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>=" });
            const bool comparison = one_of(word, { "==", "!=", "<", ">", "<=", ">=", "<=>" });

            return assignment || comparison || one_of(word, { "+", "-", "*", "/", "%", "&", "|", "^", "<<", ">>", "&&", "||", "and", "or", "xor" });
        }

        struct Region {
            Index first;
            Index last;
        };

        class Layout {
        private:
            const SourceContext& source_;
            const std::vector<Token>& tokens_;
            Diagnostics& findings_;

            std::vector<Index> mate_;
            std::vector<Index> base_;
            std::vector<bool> ignored_;
            std::vector<bool> block_;
            std::vector<bool> initializer_;
            std::vector<bool> lists_;
            std::vector<Index> operands_;
            std::vector<bool> operators_;
            std::vector<bool> pointers_;
            std::set<std::pair<Index, Text>> issued_;
            struct Chain {
                Index end = 0;
                bool router = false;
                std::set<Index> ops;
            };

            std::map<Index, Chain> chains_;
            std::set<Index> continuations_;
            std::set<Index> aligned_assignments_;
            std::vector<Region> statements_;
            std::vector<std::pair<CXCursor, Index>> bodies_;

            Text word(Index i) const {
                return i < tokens_.size() ? tokens_[i].text : Text{};
            }

            unsigned line(Index i) const {
                return i < tokens_.size() ? tokens_[i].pos.line : 0;
            }

            Index end_line(Index i) const {
                return line(i) + std::count(word(i).begin(), word(i).end(), '\n');
            }

            Index column(Index i) const {
                const auto p = tokens_[i].pos;
                const auto bom = p.line == 1 && source_.bytes().starts_with("\xEF\xBB\xBF") ? 3u : 0u;

                return 1 + SourceContext::visualWidth(source_.line(p.line).substr(0, p.column - 1 - bom));
            }

            Index indent(Index i) const {
                const auto text = source_.line(line(i));

                return SourceContext::visualWidth(text.substr(0, text.find_first_not_of(" \t")));
            }

            bool leading(Index i) const {
                return i < tokens_.size() && column(i) == indent(i) + 1;
            }

            Index index(unsigned byte) const {
                const auto it = std::lower_bound(tokens_.begin(), tokens_.end(), byte, [](const Token& token, unsigned pos) {
                    return token.pos.offset < pos;
                });

                return static_cast<Index>(it - tokens_.begin());
            }

            Region range(CXCursor node) const {
                const auto extent = clang_getCursorExtent(node);

                return { index(offset(clang_getRangeStart(extent))), index(offset(clang_getRangeEnd(extent))) };
            }

            Text gap(Index right) const {
                if (!right || right >= tokens_.size())
                    return {};

                const auto start = tokens_[right - 1].pos.offset + word(right - 1).size();

                return source_.bytes().substr(start, tokens_[right].pos.offset - start);
            }

            void error(Index i, Text code, std::string message) {
                if (i >= tokens_.size() || ignored_[i] || !issued_.emplace(i, code).second)
                    return;

                findings_.push_back({ source_.path(), line(i), column(i), Severity::Error, std::string(code), std::move(message) });
            }

            void spacing(Index right, bool space, Text code, Text message) {
                if (right == 0 || right >= tokens_.size() || ignored_[right - 1] || end_line(right - 1) != line(right))
                    return;

                const auto between = gap(right);

                if (between.find_first_not_of(" \t") != Text::npos)
                    return;

                if (space ? between != " " : !between.empty())
                    error(right, code, std::string(message));
            }

            void pair_tokens() {
                std::vector<Index> stack;
                unsigned directive = 0;

                for (Index i = 0; i < tokens_.size(); ++i) {
                    const auto text = word(i);

                    if (text == "#" && leading(i))
                        directive = line(i);

                    while (directive && directive < line(i) && source_.line(directive).ends_with('\\'))
                        ++directive;

                    if (line(i) == directive || ignored_[i]) {
                        ignored_[i] = true;

                        continue;
                    }

                    if (!stack.empty() && one_of(text, { ")", "]", "}" })) {
                        const auto open = stack.back();

                        if ((text == ")" && word(open) == "(") || (text == "]" && word(open) == "[") || (text == "}" && word(open) == "{")) {
                            mate_[open] = i;
                            mate_[i] = open;

                            stack.pop_back();
                        }
                    }

                    if (one_of(text, { "(", "[", "{" }))
                        stack.push_back(i);
                }
            }

            void aligned(Index i, Index spaces) {
                if (leading(i) && indent(i) != spaces)
                    error(i, "BL-INDENT", "Expected indentation of " + std::to_string(spaces) + " columns.");
            }

            void scope(CXCursor node, Index open) {
                if (open >= tokens_.size() || word(open) != "{" || mate_[open] == NONE || block_[open])
                    return;

                block_[open] = true;

                const auto close = mate_[open];
                const auto base = base_[open] == NONE ? indent(open) : base_[open];

                if (open && end_line(open - 1) < line(open) && !ignored_[open - 1] && !one_of(word(open - 1), { "{", ";", "}", ":" }))
                    error(open, "BL-OPEN-BRACE", "Put the opening brace on the declaration line.");

                if (open && !one_of(word(open - 1), { "{", ";", "}", ":" }))
                    spacing(open, true, "BL-BRACE-SPACE", "Insert a space before the opening brace.");

                if (line(close) != line(open))
                    aligned(close, base);

                const auto blank = [&](unsigned n) { return source_.line(n).find_first_not_of(" \t") == Text::npos; };

                if (node.kind == CXCursor_Namespace) {
                    const bool multiline = line(close) > line(open) + 1;

                    if (!multiline || !blank(line(open) + 1))
                        error(open, "BL-NAMESPACE-START", "Insert a blank line after opening the namespace.");

                    if (!multiline || !blank(line(close) - 1))
                        error(close, "BL-NAMESPACE-END", "Insert a blank line before closing the namespace.");
                }
                else if (record(node.kind) && line(close) > line(open) + 1) {
                    if (blank(line(open) + 1))
                        error(open, "BL-BLOCK-START", "Remove the blank line at the start of the block.");

                    if (blank(line(close) - 1))
                        error(close, "BL-BLOCK-END", "Remove the blank line at the end of the block.");
                }

                bool in_switch = false;

                for (auto child : children(node)) {
                    const auto [first, last] = range(child);

                    if (first <= open || first >= close || ignored_[first])
                        continue;

                    if (child.kind == CXCursor_CaseStmt || child.kind == CXCursor_DefaultStmt)
                        in_switch = true;

                    if (!in_switch)
                        aligned(first, child.kind == CXCursor_CXXAccessSpecifier ? base : base + 4);

                    if (node.kind == CXCursor_CompoundStmt && last > first)
                        statements_.push_back({ first, last });
                }
            }

            void declarator(Index begin, Index name) {
                if (name <= begin || name >= tokens_.size())
                    return;

                for (auto i = name; i > begin && one_of(word(i - 1), { "*", "&", "&&", "const", "volatile", "..." }); --i) {
                    if (!one_of(word(i - 1), { "*", "&", "&&" }) || word(i - 2) == "(")
                        continue;

                    pointers_[i - 1] = true;
                    spacing(i - 1, false, "BL-POINTER", "Attach the pointer or reference symbol to the type.");

                    if (!one_of(word(i), { "*", "&", "&&", "...", ")", ",", ">" }))
                        spacing(i, true, "BL-POINTER", "Insert a space between the type and the name.");
                }
            }

            void operation(CXCursor node, Index begin, Index end) {
                const auto args = children(node);

                if (args.size() < 2)
                    return;

                const auto op = range(args.front()).last;

                if (op > begin && op < end && binary(word(op))) {
                    operators_[op] = true;
                    operands_[op] = std::min(operands_[op], begin);

                    if (one_of(word(op), { "<<", ">>" })) {
                        auto& chain = chains_[begin];
                        chain.ops.insert(op);
                        chain.end = std::max(chain.end, end);

                        const auto type = clang_getCanonicalType(clang_getCursorType(args.front()));
                        const auto spelling = clang_getTypeSpelling(type);
                        const auto* name = clang_getCString(spelling);

                        if (name && Text(name) == "brazier::Router")
                            chain.router = true;

                        clang_disposeString(spelling);
                    }
                }
            }

            void argument_list(Index open) {
                if (open >= tokens_.size() || word(open) != "(" || mate_[open] == NONE)
                    return;

                lists_[open] = true;

                if (!open || one_of(word(open - 1), { "if", "while", "switch", "for", "catch", "return", "co_return" }))
                    return;

                if (line(open) != end_line(open - 1)) {
                    error(open, "BL-CALL-SPACE", "Keep the opening parenthesis on the same line as the function name.");
                }
                else {
                    spacing(open, false, "BL-CALL-SPACE", "Remove the space before the parameter or argument list.");
                }
            }

            void callable(CXCursor node, Index begin, Index end, Index name) {
                auto search = node.kind == CXCursor_LambdaExpr ? begin : name;

                if (node.kind == CXCursor_LambdaExpr) {
                    if (word(begin) != "[" || mate_[begin] == NONE)
                        return;

                    search = mate_[begin] + 1;
                }
                else {
                    declarator(begin, name);
                }

                for (auto i = search; i < end && word(i) != "{"; ++i) {
                    if (word(i) != "(")
                        continue;

                    if (word(i - 1) == "operator" && word(i + 1) == ")")
                        continue;

                    argument_list(i);

                    break;
                }

                for (auto child : children(node)) {
                    if (child.kind == CXCursor_UnexposedStmt) {
                        const auto parts = children(child);

                        if (parts.empty() || parts.front().kind != CXCursor_CompoundStmt)
                            continue;

                        child = parts.front();
                    }

                    if (child.kind != CXCursor_CompoundStmt)
                        continue;

                    const auto open = range(child).first;

                    if (open >= end || word(open) != "{" || mate_[open] == NONE)
                        continue;

                    bodies_.emplace_back(child, node.kind == CXCursor_LambdaExpr ? begin : NONE);

                    const auto origin = node.kind == CXCursor_LambdaExpr ? expression(begin, mate_[open]).first : begin;

                    base_[open] = indent(origin);
                }
            }

            void inspect(CXCursor node) {
                const auto [begin, end] = range(node);

                if (begin >= end || end > tokens_.size() || ignored_[begin])
                    return;

                const auto name = index(offset(clang_getCursorLocation(node)));
                const auto kind = node.kind;

                if (control(kind)) {
                    for (const auto child : children(node)) {
                        if (child.kind != CXCursor_CompoundStmt)
                            continue;

                        const auto open = range(child).first;

                        if (open < end && word(open) == "{")
                            base_[open] = indent(begin);
                    }
                }
                else if (kind == CXCursor_CompoundStmt) {
                    scope(node, begin);
                }
                else if (record(kind) || kind == CXCursor_Namespace) {
                    if (word(end - 1) == "}")
                        scope(node, mate_[end - 1]);
                }
                else if (kind == CXCursor_LambdaExpr || function(kind)) {
                    callable(node, begin, end, name);
                }
                else if (kind == CXCursor_CallExpr) {
                    const auto open = mate_[end - 1];

                    if (clang_Cursor_getNumArguments(node) == 2)
                        operation(node, begin, end);

                    if (open != NONE && open > begin && word(open) == "(" && !operators_[open - 1]) {
                        const auto prior = word(open - 1);
                        const bool infix = binary(prior) && prior != ">" && prior != ">>" && word(open - 2) != "operator";

                        if (!infix)
                            argument_list(open);
                    }

                    if (open != NONE && word(open) == "{")
                        initializer_[open] = true;
                }
                else if (kind == CXCursor_BinaryOperator || kind == CXCursor_CompoundAssignOperator) {
                    operation(node, begin, end);
                }
                else if (kind == CXCursor_VarDecl || kind == CXCursor_ParmDecl || kind == CXCursor_FieldDecl) {
                    declarator(begin, name);

                    if (kind == CXCursor_VarDecl)
                        statements_.push_back({ begin, end });
                }
                else if (kind == CXCursor_InitListExpr && word(begin) == "{") {
                    initializer_[begin] = true;
                }

                if (clang_isDeclaration(kind) && clang_getCursorLexicalParent(node).kind == CXCursor_TranslationUnit)
                    aligned(begin, 0);
            }

            Index anchor(Index op) const {
                auto i = op;

                while (i > 0) {
                    const auto prev = word(i - 1);

                    if (one_of(prev, { ";", "{", "(", "[", ",", "return", "co_return", "throw", "=", "+=", "-=", "*=", "/=", "?", ":" }))
                        break;

                    if (one_of(prev, { ")", "]", "}" }) && mate_[i - 1] < i) {
                        i = mate_[i - 1];
                    }
                    else {
                        --i;
                    }
                }

                return i;
            }

            void check_chains() {
                for (const auto& [begin, chain] : chains_) {
                    const auto first = *chain.ops.begin();
                    auto previous = first;
                    bool wrapped = false;

                    for (const auto op : chain.ops) {
                        if (op == first)
                            continue;

                        if (line(op) != end_line(op - 1)) {
                            wrapped = true;
                            continuations_.insert(op);

                            if (column(op) != column(first))
                                error(op, "BL-ALIGN", "Align with the first operator at column " + std::to_string(column(first)) + ".");
                        }
                        else if (chain.router && line(op) == line(previous)) {
                            error(op, "BL-ROUTE-LINE", "Put each router registration on a separate line.");
                        }

                        previous = op;
                    }

                    if (!chain.router && (wrapped || line(first) != end_line(first - 1))
                        && folded_width(begin, chain.end, NONE, NONE) <= 150)
                        error(first, "BL-CHAIN-LENGTH", "This operator chain fits on one line (150 columns or fewer).");
                }
            }

            void assignment_groups() {
                std::vector<Index> group;
                Index target = 0;

                const auto finish = [&]() {
                    bool padded = false;
                    Index mismatch = NONE;

                    for (const auto op : group) {
                        if (gap(op) == " ") {
                            if (column(op) != target && mismatch == NONE)
                                mismatch = op;
                        }
                        else if (group.size() > 1 && column(op) == target) {
                            aligned_assignments_.insert(op);
                            padded = true;
                        }
                    }

                    if (padded && mismatch != NONE)
                        findings_.push_back({ source_.path(), line(mismatch), column(mismatch), Severity::Warning, "BL-ASSIGN-ALIGN",
                                              "Use consistent alignment or a single space before each assignment operator." });

                    group.clear();
                    target = 0;
                };

                for (Index i = 1; i + 1 < tokens_.size(); ++i) {
                    if (ignored_[i] || word(i) != "=" || word(i - 1) == "operator")
                        continue;

                    auto start = i;
                    auto end = i;

                    while (start && line(start - 1) == line(i))
                        --start;

                    while (end + 1 < tokens_.size() && line(end + 1) == line(i))
                        ++end;

                    if (start == i || word(end) != ";" || !leading(start) || ignored_[start])
                        continue;

                    bool nested = false;

                    for (auto k = start; k < i; ++k)
                        if (one_of(word(k), { ";", "=" }) || (one_of(word(k), { "(", "[", "{" }) && mate_[k] > i))
                            nested = true;

                    if (nested || gap(i).empty() || gap(i + 1).empty())
                        continue;

                    if (gap(i).find_first_not_of(" \t") != Text::npos)
                        continue;

                    if (!group.empty() && (line(i) != line(group.back()) + 1 || indent(i) != indent(group.back())))
                        finish();

                    group.push_back(i);
                    target = std::max(target, column(i - 1) + SourceContext::visualWidth(word(i - 1)) + 1);
                }

                finish();
            }

            void check_operator(Index i) {
                if (!i || i + 1 >= tokens_.size() || pointers_[i] || word(i - 1) == "operator")
                    return;

                if (line(i) != end_line(i - 1)) {
                    const auto first = std::min(anchor(i), operands_[i]);

                    if (!continuations_.contains(i) && first < i && column(first) != column(i))
                        error(i, "BL-ALIGN", "Align the operator with the expression at column " + std::to_string(column(first)) + ".");
                }
                else {
                    if (word(i) == "=" && !gap(i).empty() && !aligned_assignments_.contains(i))
                        spacing(i, true, "BL-OPERATOR", "Use one space before = unless aligning assignments.");
                    else if (!aligned_assignments_.contains(i))
                        spacing(i, true, "BL-OPERATOR", "Insert a space before the binary operator.");
                }

                if (line(i + 1) != end_line(i)) {
                    error(i, "BL-OPERATOR-BREAK", "Place the operator at the start of the continuation line.");
                }
                else {
                    spacing(i + 1, true, "BL-OPERATOR", "Insert a space after the binary operator.");
                }
            }

            bool lambda_body(Index open, Index brace) const {
                if (word(brace) != "{")
                    return false;

                for (auto i = brace; i > open + 1; --i) {
                    const auto prev = i - 1;

                    if (word(prev) == "]" && mate_[prev] != NONE && mate_[prev] > open) {
                        const auto before = word(mate_[prev] - 1);

                        return one_of(before, { "(", ",", "=", "return", "co_return", "{", ":" });
                    }

                    if (one_of(word(prev), { ";", "{", "}" }))
                        break;

                    if (word(prev) == ")" && mate_[prev] != NONE && mate_[prev] > open)
                        i = mate_[prev] + 1;
                }

                return false;
            }

            void check_list(Index open) {
                const auto close = mate_[open];

                for (auto i = open + 1; i <= close; ++i) {
                    if (line(i) != end_line(i - 1) && !operators_[i] && !operators_[i - 1]) {
                        error(i, "BL-ARGUMENTS", "Keep the parameter or argument list on one line.");

                        return;
                    }

                    if (mate_[i] > i && mate_[i] < close && (block_[i] || lists_[i] || lambda_body(open, i)))
                        i = mate_[i];
                }
            }

            void initialization(Index open) {
                const auto close = mate_[open];

                if (close == NONE || block_[open])
                    return;

                if (close == open + 1) {
                    if (!gap(close).empty())
                        error(open, "BL-INIT", "Write an empty initializer as {}.");

                    return;
                }

                spacing(open + 1, true, "BL-INIT", "Insert a space after { in a nonempty initializer.");
                spacing(close, true, "BL-INIT", "Insert a space before } in a nonempty initializer.");
            }

            void keyword_gap(Index next, bool space, Text code, Text message) {
                if (line(next - 1) != line(next)) {
                    error(next, code, std::string(message));
                }
                else {
                    spacing(next, space, code, message);
                }
            }

            void syntax() {
                for (Index i = 0; i < tokens_.size(); ++i) {
                    if (ignored_[i])
                        continue;

                    const auto text = word(i);

                    if (text == ",")
                        spacing(i + 1, true, "BL-COMMA", "Insert a space after the comma.");

                    if (one_of(text, { "if", "while", "for", "switch", "catch" }) && word(i + 1) == "(")
                        keyword_gap(i + 1, true, "BL-KEYWORD", "Insert a space between the keyword and the parenthesis.");

                    if (text == "template" && word(i + 1) == "<")
                        keyword_gap(i + 1, false, "BL-TEMPLATE", "Write template< without a space.");

                    if (text == "=" && !one_of(word(i - 1), { "operator", "[" }) && !one_of(word(i + 1), { "]", "," }))
                        operators_[i] = true;

                    const bool type_end = one_of(word(i + 1), { ">", ">>", ";", ")", "," });
                    const bool qualifier = one_of(word(i - 1), { ")", "...", "operator", "const", "volatile", "noexcept" });

                    if (type_end && !qualifier && !operators_[i] && one_of(text, { "*", "&", "&&" }))
                        spacing(i, false, "BL-POINTER", "Attach the pointer or reference symbol to the type.");

                    if (one_of(text, { "else", "catch" }) && word(i - 1) == "}" && mate_[i - 1] != NONE)
                        aligned(i, indent(mate_[i - 1]));

                    if (text == "{" && !block_[i] && (initializer_[i] || word(i - 1) == "="))
                        initialization(i);

                    if (operators_[i])
                        check_operator(i);

                    if (lists_[i])
                        check_list(i);
                }
            }

            Region expression(Index lambda, Index close) const {
                Region result{ NONE, NONE };

                for (const auto& region : statements_)
                    if (region.first <= lambda && region.last > close && (result.first == NONE || region.first > result.first))
                        result = region;

                return result.first == NONE ? Region{ lambda, close + 1 } : result;
            }

            Index folded_width(Index first, Index last, Index open, Index close) const {
                auto i = first;

                while (i && end_line(i - 1) == line(first))
                    --i;

                auto width = column(i) - 1;

                while (last < tokens_.size() && line(last) == end_line(last - 1))
                    ++last;

                for (const auto begin = i; i < last; ++i) {
                    if (word(i).find('\n') != Text::npos)
                        return NONE;

                    if (i > begin) {
                        const auto between = gap(i);

                        if (between.find_first_not_of(" \t\r\n") != Text::npos)
                            return NONE;

                        const bool body_space = open != NONE && (i == open || i == open + 1 || i == close);

                        if (body_space || !between.empty())
                            ++width;
                    }

                    width += SourceContext::visualWidth(word(i));
                }

                return width;
            }

            void body(CXCursor compound, Index lambda) {
                const auto open = range(compound).first;
                const auto close = mate_[open];

                const bool is_lambda = lambda != NONE;

                if (open + 1 == close) {
                    if (!gap(close).empty() && gap(close).find_first_not_of(" \t\r\n") == Text::npos)
                        error(open, "BL-EMPTY-BODY", "Write an empty body as {}.");

                    return;
                }

                const bool multiline = line(open) != line(close);
                const auto nodes = children(compound);

                if (multiline && (!leading(close) || line(open + 1) == line(open)))
                    error(open, "BL-BODY-LAYOUT", "Start the body on a new line and align the closing brace.");

                if (!multiline) {
                    spacing(open + 1, true, "BL-BODY-SPACE", "Insert a space after {.");
                    spacing(close, true, "BL-BODY-SPACE", "Insert a space before }.");
                }

                if (!is_lambda && source_.path().extension() != ".hpp")
                    return;

                const auto region = is_lambda ? expression(lambda, close) : Region{ open, close + 1 };
                const auto width = folded_width(region.first, region.last, open, close);

                const auto code = is_lambda ? "BL-LAMBDA" : "BL-FUNCTION";

                const auto first = word(open + 1);
                const bool structured = one_of(first, { "if", "for", "while", "switch", "do", "try", "{" });

                if (nodes.size() == 1 && width <= 150 && multiline && !structured)
                    error(open, code, "This statement fits on one line (" + std::to_string(width) + " of 150 columns).");

                if (!multiline && (nodes.size() > 1 || (width != NONE && width > 150)))
                    error(open, code, "Use a multiline body.");
            }

        public:
            Layout(const SourceContext& source, const std::vector<Token>& tokens, Diagnostics& findings)
                : source_(source), tokens_(tokens), findings_(findings), mate_(tokens.size(), NONE), base_(tokens.size(), NONE),
                  ignored_(tokens.size()), block_(tokens.size()), initializer_(tokens.size()), lists_(tokens.size()),
                  operands_(tokens.size(), NONE), operators_(tokens.size()), pointers_(tokens.size()) {}

            void run(const std::vector<CXCursor>& nodes) {
                if (nodes.empty())
                    return;

                const auto unit = clang_Cursor_getTranslationUnit(nodes.front());
                const auto path = std::filesystem::absolute(source_.path()).string();

                auto* skipped = clang_getSkippedRanges(unit, clang_getFile(unit, path.c_str()));

                if (skipped) {
                    for (unsigned i = 0; i < skipped->count; ++i) {
                        const auto begin = index(offset(clang_getRangeStart(skipped->ranges[i])));
                        const auto end = index(offset(clang_getRangeEnd(skipped->ranges[i])));

                        if (begin < end)
                            std::fill(ignored_.begin() + begin, ignored_.begin() + end, true);
                    }

                    clang_disposeSourceRangeList(skipped);
                }

                pair_tokens();

                for (auto node : nodes)
                    inspect(node);

                check_chains();
                assignment_groups();
                syntax();

                for (const auto& [compound, lambda] : bodies_)
                    body(compound, lambda);
            }
        };

    }

    void FormattingRule::collect(CXCursor node) {
        const auto kind = node.kind;
        const bool block = kind == CXCursor_CompoundStmt || kind == CXCursor_LambdaExpr;

        const bool op = kind == CXCursor_BinaryOperator || kind == CXCursor_CompoundAssignOperator;
        const bool expression = kind == CXCursor_CallExpr || kind == CXCursor_InitListExpr;

        if (block || op || expression || control(kind) || clang_isDeclaration(kind))
            nodes_.push_back(node);
    }

    void FormattingRule::check(const SourceContext& source, const std::vector<Token>& tokens, Diagnostics& findings) const {
        Layout(source, tokens, findings).run(nodes_);
    }

}
