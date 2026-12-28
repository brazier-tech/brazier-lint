/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <utility>

#include "brazier_lint/rules/FlowRule.hpp"

namespace {

    using namespace brazier_lint;

    Diagnostics format(std::string text, const char* path = "Sample.cpp") {
        Diagnostics results;

        FlowRule().check(SourceContext(path, std::move(text)), results);

        for (const auto& issue : results)
            EXPECT_NE(issue.code, "BL-CLANG") << issue.message;

        return results;
    }

    int hits(const Diagnostics& results, std::string_view code) {
        return static_cast<int>(std::count_if(results.begin(), results.end(), [&](const auto& issue) { return issue.code == code; }));
    }

    void clean(const Diagnostics& results) {
        for (const auto& issue : results)
            ADD_FAILURE() << issue.line << ':' << issue.column << ' ' << issue.code << ' ' << issue.message;
    }

    TEST(FormattingTest, NamespaceBodyUsesFourVisualColumns) {
        clean(format("namespace test {\n\n\tvoid call() {\n\t\tint n = 0;\n\t}\n\n}"));

        const auto issues = format("namespace test {\nvoid call();\n}");

        EXPECT_EQ(hits(issues, "BL-INDENT"), 1);
        EXPECT_EQ(hits(issues, "BL-NAMESPACE-START"), 1);

        EXPECT_EQ(hits(issues, "BL-NAMESPACE-END"), 1);
    }

    TEST(FormattingTest, NestedNamespacesAndClassBraces) {
        clean(format("namespace a::b {\n\n    class Server {\n    public:\n        int port;\n    };\n\n}"));

        const auto issues = format("struct Server\n{\n\n    int port;\n\n};");

        EXPECT_EQ(hits(issues, "BL-OPEN-BRACE"), 1);
        EXPECT_EQ(hits(issues, "BL-BLOCK-START"), 1);

        EXPECT_EQ(hits(issues, "BL-BLOCK-END"), 1);
    }

    TEST(FormattingTest, OpeningBracesAndBodyIndentation) {
        EXPECT_EQ(hits(format("void f()\n{\n    int i;\n}"), "BL-OPEN-BRACE"), 1);
        EXPECT_EQ(hits(format("void f(){\n    int i;\n}"), "BL-BRACE-SPACE"), 1);

        EXPECT_EQ(hits(format("void f() {\n  int x;\n  }"), "BL-INDENT"), 2);
    }

    TEST(FormattingTest, KeywordAndTemplateSpacing) {
        EXPECT_EQ(hits(format("template <class T> void run(T);"), "BL-TEMPLATE"), 1);
        EXPECT_EQ(hits(format("void f(bool ok) {\n    if(ok)\n        return;\n}"), "BL-KEYWORD"), 1);

        EXPECT_EQ(hits(format("void f() {\n    for(;;) {}\n}"), "BL-KEYWORD"), 1);
        EXPECT_EQ(hits(format("void f() {\n    try {}\n    catch(...) {}\n}"), "BL-KEYWORD"), 1);

        clean(format("template<typename T>\nvoid run(T* data, const T& value);"));
    }

    TEST(FormattingTest, DeclarationAndCallSpacing) {
        const auto issues = format("void f (int a,int b);\nvoid g() {\n    f (1,2);\n}");

        EXPECT_EQ(hits(issues, "BL-CALL-SPACE"), 2);
        EXPECT_EQ(hits(issues, "BL-COMMA"), 2);
    }

    TEST(FormattingTest, PointersAreNotMultiplication) {
        clean(format("int* get(const int&, int* p) {\n    return p;\n}"));
        clean(format("int f(int* p, int a) {\n    return *p * a + (a & 3);\n}"));

        EXPECT_GT(hits(format("void f(int *p, const int &q);"), "BL-POINTER"), 0);
        EXPECT_EQ(hits(format("int f(int a) { return a*2; }"), "BL-OPERATOR"), 2);
    }

    TEST(FormattingTest, UnariesAndCapturesAreNotBinaryOperators) {
        clean(format("int f(int a) {\n    return -a + !a;\n}"));
        clean(format("void f() {\n    auto cb = [=]() { return 1; };\n}"));

        EXPECT_EQ(hits(format("int n=3;"), "BL-OPERATOR"), 2);
    }

    TEST(FormattingTest, InitializersAndConstructors) {
        clean(format("int n{ 42 };\nint m{};"));

        EXPECT_EQ(hits(format("int n{42};"), "BL-INIT"), 2);
        EXPECT_EQ(hits(format("int n{ };"), "BL-INIT"), 1);

        EXPECT_EQ(hits(format("struct Value { Value(int); };\nValue v{2};"), "BL-INIT"), 2);
    }

    TEST(FormattingTest, SkipsStringsMacrosAndInactiveCode) {
        clean(format("#define PAIR(x,y) x+y\n#if 0\nvoid x (int n,int i){\n#endif\nconst char* TEXT = \"a+b,c { if( }\";"));
        clean(format("const char* TEXT = R\"(a,b\n  if(x+y) { x++; }\n)\";"));
    }

    TEST(FormattingTest, RejectsParameterBreaksEvenWithLongLists) {
        EXPECT_GT(hits(format("void f(int a,\n       int b);"), "BL-ARGUMENTS"), 0);
        EXPECT_GT(hits(format("void f(\n    int x) {}"), "BL-ARGUMENTS"), 0);

        EXPECT_GT(hits(format("struct A { A(int a,\n             int b); };"), "BL-ARGUMENTS"), 0);
        EXPECT_GT(hits(format("auto f = [](int a,\n            int b) {};"), "BL-ARGUMENTS"), 0);

        const std::string name(155, 'a');

        EXPECT_GT(hits(format("void f(int " + name + ",\n       int b);"), "BL-ARGUMENTS"), 0);
    }

    TEST(FormattingTest, ChecksNestedCallsOnce) {
        const auto text = "int f(int, int);\nint g() {\n    return f(1, f(2,\n                  3));\n}";

        EXPECT_EQ(hits(format(text), "BL-ARGUMENTS"), 1);
        EXPECT_EQ(hits(format("void f(int);\nvoid g() {\n    f(1\n    );\n}"), "BL-ARGUMENTS"), 1);
    }

    TEST(FormattingTest, AlignsCallsAndLaterArguments) {
        clean(format("void f(int, int);\nvoid g() {\n    f(1, 2\n         + 3);\n}"));

        EXPECT_EQ(hits(format("void f(int);\nvoid g() {\n    f(1\n        + 2);\n}"), "BL-ALIGN"), 1);
        EXPECT_EQ(hits(format("void f(int);\nvoid g() {\n    f(1 +\n      2);\n}"), "BL-OPERATOR-BREAK"), 1);
    }

    TEST(FormattingTest, AlignsAssignmentsAndConditions) {
        clean(format("void run(int x) {\n    int n = x\n            + 1;\n    n = x\n        + 1;\n}"));
        clean(format("bool test(int x) {\n    const bool ready = x > 0\n                       && x < 42;\n\n    return ready;\n}"));

        EXPECT_EQ(hits(format("int n = 1\n    + 2;"), "BL-ALIGN"), 1);
    }

    TEST(FormattingTest, OverloadedConcatenationAndStreamGrouping) {
        const std::string head = "struct Text {};\nText operator+(Text, Text);\nvoid log(Text, int);\nvoid f(Text a, Text b) {\n";

        clean(format(head + "    log(a\n        + b, 0);\n}"));

        EXPECT_EQ(hits(format(head + "    log(a\n    + b, 0);\n}"), "BL-ALIGN"), 1);

        clean(format("struct Output {};\nvoid operator<<(Output, int);\nvoid run(Output out) {\n    out << (1 + 2);\n}"));
    }

    TEST(FormattingTest, EmptyFunctionsAndLambdas) {
        clean(format("void f() {}\nauto cb = []() {};"));

        EXPECT_EQ(hits(format("void f() {\n}"), "BL-EMPTY-BODY"), 1);
        EXPECT_EQ(hits(format("auto cb = []() { };"), "BL-EMPTY-BODY"), 1);
    }

    TEST(FormattingTest, HeaderOnlyShortFunctionPolicy) {
        const std::string sample = "int f() {\n    return 42;\n}";

        clean(format(sample));

        EXPECT_EQ(hits(format(sample, "Sample.hpp"), "BL-FUNCTION"), 1);
        EXPECT_EQ(hits(format("struct Service {\n    int port() const {\n        return 42;\n    }\n};", "Service.hpp"), "BL-FUNCTION"), 1);

        clean(format("/** @brief Reads. @return Result. */\nconstexpr int f() { return 42; }", "Sample.hpp"));
    }

    TEST(FormattingTest, MultiStatementFunctionsAndLambdas) {
        EXPECT_EQ(hits(format("int f() { int x = 1; return x; }", "Sample.hpp"), "BL-FUNCTION"), 1);
        EXPECT_EQ(hits(format("auto f = []() { int x = 1; return x; };"), "BL-LAMBDA"), 1);

        clean(format("auto f = []() {\n    int x = 1;\n\n    return x;\n};"));
    }

    TEST(FormattingTest, ClosingLambdaFollowsOuterIndent) {
        const auto good = "template<class F> void run(F) {}\nvoid g() {\n    run([]() {\n        int n;\n        int m;\n    });\n}";

        clean(format(good));

        const auto bad = "template<class F> void run(F) {}\nvoid g() {\n    run([]() {\n        int n;\n        int m;\n        });\n}";

        EXPECT_GT(hits(format(bad), "BL-INDENT"), 0);
    }

    TEST(FormattingTest, ConvertedLambdaIsNotAParameterBreak) {
        const auto text = "void run(void (*)(), int);\nvoid f() {\n    run([]() {\n        int n;\n        int m;\n    }, 3);\n}";

        clean(format(text));
    }

    TEST(FormattingTest, MeasuresEntireLambdaCallAtThreshold) {
        const std::string head = "template<class F> void run(F, int) {}\nvoid f() {\n";
        const std::string before = "    run([]() { return \"";

        const std::string after = "\"; }, 42);";
        const std::string exact(150 - before.size() - after.size(), 'a');

        const auto one = [&](std::string value) { return format(head + before + value + after + "\n}"); };
        const auto many = [&](std::string value) { return format(head + "    run([]() {\n        return \"" + value + "\";\n    }, 42);\n}"); };

        clean(one(exact));
        clean(many(exact + "x"));

        EXPECT_EQ(hits(one(exact + "x"), "BL-LAMBDA"), 1);
        EXPECT_EQ(hits(many(exact), "BL-LAMBDA"), 1);
    }

    TEST(FormattingTest, VisualWidthIncludesTabsAndUnicode) {
        const std::string prefix = "auto cb = []() { return \"";
        const std::string suffix = "\"; };";

        const std::string value(150 - 4 - prefix.size() - suffix.size() - 1, 'a');
        const auto check = [&](std::string s) { return format("void f() {\n\t" + prefix + s + suffix + "\n}"); };

        clean(check(value + "я"));

        EXPECT_EQ(hits(check(value + "яя"), "BL-LAMBDA"), 1);
    }

    TEST(FormattingTest, TemplateCommasDoNotChangeTheAnchor) {
        clean(format("template<typename A, typename B>\nint value();\nint n = value<int, int>()\n        + 3;"));
    }

    TEST(FormattingTest, SingleControlStatementRetainsRequiredLineBreak) {
        clean(format("void f();\nvoid test(bool ok) {\n    auto cb = [ok]() {\n        if (ok)\n            f();\n    };\n}"));
    }

    TEST(FormattingTest, ShortHeaderThresholdCountsSignature) {
        const std::string before = "constexpr const char* name() { return \"";
        const std::string after = "\"; }";

        const std::string exact(150 - before.size() - after.size(), 'a');

        const std::string doc = "/** @brief Reads the name. @return Name. */\n";

        clean(format(doc + before + exact + after, "Name.hpp"));

        EXPECT_EQ(hits(format(before + exact + "x" + after, "Name.hpp"), "BL-FUNCTION"), 1);
        EXPECT_EQ(hits(format("constexpr const char* name() {\n    return \"" + exact + "\";\n}", "Name.hpp"), "BL-FUNCTION"), 1);

        clean(format(doc + "constexpr const char* name() {\n    return \"" + exact + "x\";\n}", "Name.hpp"));
    }

    TEST(FormattingTest, BraceDoesNotMoveOffSignature) {
        EXPECT_GT(hits(format("auto f = []()\n{\n    return 1;\n};"), "BL-OPEN-BRACE"), 0);
        EXPECT_GT(hits(format("class Server\n{};"), "BL-OPEN-BRACE"), 0);
    }

    TEST(FormattingTest, SplittingNestedArgumentIsForbidden) {
        const auto text = R"(struct Config { int get(const char*, int); };
void f(Config& c) {
    int n = c.get("timeout",
                  60);
})";

        EXPECT_EQ(hits(format(text), "BL-ARGUMENTS"), 1);
    }

    TEST(FormattingTest, ConstructorCallUsesTheSameArgumentPolicy) {
        EXPECT_EQ(hits(format("struct A { A(int, int); };\nvoid f() {\n    A a(1,\n        2);\n}"), "BL-ARGUMENTS"), 1);
    }

    TEST(FormattingTest, AllowsAlignedOperatorsInTemplateArguments) {
        clean(format("template<class T> void run(T value) {\n    value.log(1\n              + 2);\n}"));
    }

    TEST(FormattingTest, NestedInvocationWithMultiStatementCallback) {
        clean(format(R"(template<class F> int invoke(F f) { return f(); }
void consume(int, int);
void test() {
    consume(invoke([]() {
        int n = 0;

        return n;
    }), 2);
})"));
    }

    TEST(FormattingTest, ReferencesAndPointerTypesWithoutNames) {
        clean(format("struct A { int get() const &; };\nusing Ptr = int*;"));

        EXPECT_EQ(hits(format("using Ptr = int *;"), "BL-POINTER"), 1);
        EXPECT_EQ(hits(format("auto value() -> int *;"), "BL-POINTER"), 1);

        EXPECT_EQ(hits(format("void f(void* p) {\n    auto q = static_cast<int *>(p);\n}"), "BL-POINTER"), 1);
    }

    TEST(FormattingTest, AssignmentColumns) {
        const auto aligned = format("int a    = 1;\nint name = 2;");

        EXPECT_EQ(hits(aligned, "BL-OPERATOR"), 0);
        EXPECT_EQ(hits(aligned, "BL-ASSIGN-ALIGN"), 0);

        const auto group = format("int a = 1;\nint name = 2;\nint other = 3;");

        EXPECT_EQ(hits(group, "BL-ASSIGN-ALIGN"), 0);
        EXPECT_EQ(hits(format("int a = 1;\n\nint name = 2;"), "BL-ASSIGN-ALIGN"), 0);
        EXPECT_EQ(hits(format("int n=1;"), "BL-OPERATOR"), 2);
    }

    TEST(FormattingTest, WarnsOnlyForMixedAssignmentAlignment) {
        const auto mixed = format("int a    = 1;\nint name = 2;\nint b = 3;\nint c = 4;");

        EXPECT_EQ(hits(mixed, "BL-ASSIGN-ALIGN"), 1);
        EXPECT_EQ(hits(mixed, "BL-OPERATOR"), 0);
        EXPECT_EQ(hits(format("int a = 1;\nint name = 2;\nint b    = 3;"), "BL-ASSIGN-ALIGN"), 1);
        EXPECT_EQ(hits(format("int a    = 1;\nint name = 2;\n\nint b = 3;"), "BL-ASSIGN-ALIGN"), 0);

        const auto excess = format("int a      = 1;\nint name = 2;");

        EXPECT_EQ(hits(excess, "BL-ASSIGN-ALIGN"), 0);
        EXPECT_EQ(hits(excess, "BL-OPERATOR"), 1);
    }

    TEST(FormattingTest, PaddingRequiresAlignment) {
        EXPECT_EQ(hits(format("int a     = 1;"), "BL-OPERATOR"), 1);
        EXPECT_EQ(hits(format("int a    = 1;\n\nint name = 2;"), "BL-OPERATOR"), 1);
        EXPECT_EQ(hits(format("int name = 2;\nint a    = 1;"), "BL-OPERATOR"), 0);
        EXPECT_EQ(hits(format("int a     = 1;\nint name  = 2;"), "BL-OPERATOR"), 2);
        EXPECT_EQ(hits(format("int a = 1;\nint name = 2;"), "BL-OPERATOR"), 0);
    }

    TEST(FormattingTest, RouterChains) {
        const std::string head = "namespace brazier { struct Router { Router& operator<<(int); }; }\n"
                                 "#define R(x) (x)\n#define CORS(x) (x)\n"
                                 "brazier::Router& run(brazier::Router& router) {\n    return router << R(1)";

        const auto aligned = format(head + "\n                  << CORS(2);\n}");

        EXPECT_EQ(hits(aligned, "BL-CHAIN-LENGTH"), 0);
        EXPECT_EQ(hits(aligned, "BL-ALIGN"), 0);
        EXPECT_EQ(hits(aligned, "BL-ROUTE-LINE"), 0);
        EXPECT_EQ(hits(format(head + " << CORS(2);\n}"), "BL-ROUTE-LINE"), 1);
        EXPECT_EQ(hits(format(head + "\n           << CORS(2);\n}"), "BL-ALIGN"), 1);
    }

    TEST(FormattingTest, ChainLengthBoundary) {
        const std::string head = "struct Stream { Stream& operator<<(const char*); };\nvoid run(Stream& out) {\n";
        const std::string line = "    out << \"\" << \"\";";
        const auto sample = [&](int width) {
            return format(head + "    out << \"" + std::string(width - line.size(), 'a') + "\"\n        << \"\";\n}");
        };

        EXPECT_EQ(hits(sample(150), "BL-CHAIN-LENGTH"), 1);
        EXPECT_EQ(hits(sample(151), "BL-CHAIN-LENGTH"), 0);
        EXPECT_EQ(hits(sample(151), "BL-ALIGN"), 0);
        EXPECT_EQ(hits(format("int run(int n) {\n    return n >> 1\n             >> 2;\n}"), "BL-CHAIN-LENGTH"), 1);
    }

    TEST(FormattingTest, ElseAlignsWithConditional) {
        const auto sample = "void f(bool ok) {\n    if (ok) {\n        return;\n    }\n        else {\n            return;\n        }\n}";

        EXPECT_GT(hits(format(sample), "BL-INDENT"), 0);
    }

}
