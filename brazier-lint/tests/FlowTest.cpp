/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "FlowTest.hpp"

namespace {

    using namespace brazier_lint;

    const std::string PREFIX = R"cpp(
void call();
void input(int);
void read(const int&);
void write(int&);
void ptr(int*);
int nested(int&);
struct Logger { static void log(); };
struct Stream { void run(); };
#define EXPECT_OK(x) do { (void)(x); } while(false)
#define ASSERT_OK(x) if (x) {} else call()
void test(bool ready, int state) {
)cpp";

    Diagnostics analyze(std::string text) {
        Diagnostics findings;

        FlowRule().check(SourceContext("FlowSample.cpp", PREFIX + text + "\n}\n"), findings);

        for (const auto& finding : findings)
            EXPECT_NE(finding.code, "BL-CLANG") << finding.message;

        return findings;
    }

    int count(const Diagnostics& results, std::string_view code) {
        return static_cast<int>(std::count_if(results.begin(), results.end(), [&](const auto& d) { return d.code == code; }));
    }

    TEST(FlowTest, FindsBuiltinResourceHeaders) {
        Diagnostics findings;

        FlowRule({ "-nostdlibinc" }).check(SourceContext("Resource.cpp", "#include <stddef.h>\nsize_t size;\n"), findings);

        for (const auto& finding : findings)
            EXPECT_NE(finding.code, "BL-CLANG") << finding.message;
    }

    TEST(FlowTest, HonorsExplicitResourceDirectory) {
        const SourceContext source("Resource.cpp", "#if __has_include(<stddef.h>)\n#error unexpected builtin headers\n#endif\n");

        for (const auto& flags : { std::vector<std::string>{ "-nostdlibinc", "-resource-dir=missing" },
                                  std::vector<std::string>{ "-nostdlibinc", "-resource-dir", "missing" } }) {
            Diagnostics findings;

            FlowRule(flags).check(source, findings);

            for (const auto& finding : findings)
                EXPECT_NE(finding.code, "BL-CLANG") << finding.message;
        }
    }

    TEST(FlowTest, IgnoresCommentsAndCountsLogicalStatements) {
        const auto results = analyze("    call();\n    // phase\n    call();\n    input(1\n          + 2);");

        ASSERT_EQ(results.size(), 2u);

        EXPECT_EQ(count(results, "BL-COMMENT"), 1);
        EXPECT_EQ(count(results, "BL-GROUP"), 1);

        EXPECT_EQ(results[0].severity, Severity::Warning);
    }

    TEST(FlowTest, WhitespaceOnlyLineBreaksGroup) {
        EXPECT_TRUE(analyze("    call();\n    call();\n\t \n    call();").empty());
    }

    TEST(FlowTest, LambdaBodyHasIndependentCounter) {
        const auto results = analyze("    auto a = [] {\n        call();\n        call();\n        call();\n    };\n    int b;\n    int c;");

        EXPECT_EQ(count(results, "BL-GROUP"), 2);
    }

    TEST(FlowTest, ControlGapsOverrideGenericGroup) {
        const auto results = analyze("    call();\n    if (ready) {\n        call();\n\n        call();\n    }\n    call();");

        EXPECT_EQ(count(results, "BL-CONTROL-GAP"), 2);
        EXPECT_EQ(count(results, "BL-GROUP"), 0);
    }

    TEST(FlowTest, KeepsResidualGroupAfterVirtualGap) {
        const auto results = analyze("    call();\n    call();\n    call();\n    return;");

        EXPECT_EQ(count(results, "BL-GROUP"), 1);
        EXPECT_EQ(count(results, "BL-EXIT-GAP"), 1);
    }

    TEST(FlowTest, ChecksTryAsOneStatement) {
        const auto results = analyze("    call();\n    try {\n        call();\n    }\n    catch (...) {\n        throw;\n    }\n    call();");

        ASSERT_EQ(results.size(), 2u);
        EXPECT_EQ(count(results, "BL-CONTROL-GAP"), 2);
    }

    TEST(FlowTest, ConditionalExitAndFirstExitAreAllowed) {
        EXPECT_TRUE(analyze("    if (!ready)\n        return;\n\n    throw 1;").empty());
        EXPECT_TRUE(analyze("    return;").empty());
    }

    TEST(FlowTest, ChecksBreakContinueAndThrow) {
        for (std::string keyword : { "break", "continue", "throw 1" }) {
            const auto results = analyze("    while (ready) {\n        call();\n        " + keyword + ";\n    }");

            EXPECT_EQ(count(results, "BL-EXIT-GAP"), 1) << keyword;
        }
    }

    TEST(FlowTest, CallAfterInitializationNeedsGap) {
        EXPECT_EQ(count(analyze("    int n = 0;\n    write(n);"), "BL-CALL-GAP"), 1);
        EXPECT_EQ(count(analyze("    Stream stream;\n    stream.run();"), "BL-CALL-GAP"), 1);

        EXPECT_TRUE(analyze("    int a;\n    int b = nested(a);\n\n    call();").empty());
    }

    TEST(FlowTest, AllowsOnlyActualOutputArguments) {
        EXPECT_TRUE(analyze("    int n;\n    write(n);").empty());
        EXPECT_TRUE(analyze("    int n;\n    ptr(&n);").empty());

        EXPECT_TRUE(analyze("    int n;\n    input(nested(n));").empty());

        EXPECT_EQ(count(analyze("    int n;\n    read(n);"), "BL-CALL-GAP"), 1);
        EXPECT_EQ(count(analyze("    int n;\n    input(n);"), "BL-CALL-GAP"), 1);
    }

    TEST(FlowTest, SeparatesOutputPairOnBothSides) {
        const auto results = analyze("    call();\n    int n;\n    write(n);\n    call();");

        EXPECT_EQ(count(results, "BL-OUTPUT-GAP"), 2);
        EXPECT_EQ(count(results, "BL-GROUP"), 0);
    }

    TEST(FlowTest, AdjacentOutputPairsShareOneGap) {
        EXPECT_EQ(count(analyze("    int a;\n    write(a);\n    int b;\n    write(b);"), "BL-OUTPUT-GAP"), 1);
    }

    TEST(FlowTest, LoggingHasSpecificWarningAndTwoBoundaries) {
        const auto results = analyze("    call();\n    Logger::log();\n    Logger::log();\n    Logger::log();\n    call();");

        EXPECT_EQ(count(results, "BL-LOG-GAP"), 2);
        EXPECT_EQ(count(results, "BL-LOG-GROUP"), 1);

        EXPECT_EQ(count(results, "BL-GROUP"), 0);
    }

    TEST(FlowTest, NoGapInsideSingleIfOrAtBlockEdges) {
        EXPECT_TRUE(analyze("    if (ready)\n        Logger::log();").empty());
        EXPECT_TRUE(analyze("    Logger::log();\n\n    Logger::log();").empty());
    }

    TEST(FlowTest, AssertionsGroupByOriginalMacroNames) {
        const auto results = analyze("    call();\n    EXPECT_OK(ready);\n    ASSERT_OK(ready);\n    EXPECT_OK(ready);\n    call();");

        EXPECT_EQ(count(results, "BL-TEST-GAP"), 2);
        EXPECT_EQ(count(results, "BL-GROUP"), 1);

        EXPECT_EQ(results.size(), 3u);
    }

    TEST(FlowTest, ChecksIfElseChainIncludingFinalElseIf) {
        EXPECT_EQ(count(analyze("    if (ready) {\n        call();\n    }"), "BL-BRACES"), 1);
        EXPECT_TRUE(analyze("    if (ready)\n        call();").empty());

        EXPECT_EQ(count(analyze("    if (ready) {\n        call();\n        call();\n    }"), "BL-BRACES"), 0);
        EXPECT_TRUE(analyze("    if (ready)\n        call();\n    else if (state)\n        call();\n    else\n        call();").empty());

        EXPECT_TRUE(analyze("    if (ready) {\n        call();\n    }\n    else if (state) {\n        call();\n    }").empty());
        EXPECT_TRUE(analyze("    if (ready) {\n        if (state)\n            call();\n    }\n    else\n        call();").empty());

        EXPECT_TRUE(analyze("    if (ready) {\n        call();\n    }\n    else {\n        call();\n    }").empty());
    }

    TEST(FlowTest, ChecksLoopBodiesAndEmptyExceptions) {
        EXPECT_TRUE(analyze("    while (ready) {}\n\n    for (;;) {}\n\n    do {} while (ready);").empty());
        EXPECT_EQ(count(analyze("    while (ready);"), "BL-EMPTY-LOOP"), 1);

        EXPECT_EQ(count(analyze("    for (;;) {\n        break;\n    }"), "BL-BRACES"), 1);
        EXPECT_EQ(count(analyze("    do call(); while (ready);"), "BL-BRACES"), 1);

        EXPECT_EQ(count(analyze("    int a[2];\n\n    for (int n : a) {\n        input(n);\n    }"), "BL-BRACES"), 1);
    }

    TEST(FlowTest, ChecksBodyIndentAndMultilineConditions) {
        EXPECT_EQ(count(analyze("    if (ready) call();"), "BL-BODY-LINE"), 1);
        EXPECT_EQ(count(analyze("    while (ready)\n    call();"), "BL-BODY-LINE"), 1);

        EXPECT_EQ(count(analyze("    while (ready\n           && state)\n        call();"), "BL-CONDITION"), 1);
        EXPECT_EQ(count(analyze("    if (ready\n        && state)\n        call();"), "BL-CONDITION"), 1);
    }

    TEST(FlowTest, GroupedCasesAndIntentionalFallthrough) {
        const auto results = analyze(R"(    switch (state) {
        case 0:
        case 1:
            call();

            [[fallthrough]];

        default:
            return;
    })");

        for (const auto& result : results)
            ADD_FAILURE() << result.code << " " << result.line;
    }

    TEST(FlowTest, ChecksSwitchFormattingAndFallthrough) {
        const auto results = analyze("    switch (state) {\n    case 1:\n        call();\n    case 2:\n        break;\n    }");

        EXPECT_EQ(count(results, "BL-CASE-INDENT"), 2);
        EXPECT_EQ(count(results, "BL-CASE-BODY"), 2);

        EXPECT_EQ(count(results, "BL-CASE-GAP"), 1);

        EXPECT_EQ(count(results, "BL-FALLTHROUGH"), 1);
        EXPECT_EQ(count(results, "BL-DEFAULT"), 1);
    }

    TEST(FlowTest, ReportsInvalidTranslationUnit) {
        Diagnostics results;

        FlowRule().check(SourceContext("Bad.cpp", "void broken( {\n"), results);

        ASSERT_EQ(results.size(), 1u);
        EXPECT_EQ(results[0].code, "BL-CLANG");
    }

    const std::string COROUTINE_TYPES = R"cpp(namespace std {
    template<class P = void> struct coroutine_handle {
        static coroutine_handle from_address(void*);
    };
    template<class R, class... A> struct coroutine_traits { using promise_type = typename R::promise_type; };
}
struct Awaiter {
    bool await_ready();
    template<typename T> void await_suspend(T);
    void await_resume();
};
struct Task {
    struct promise_type {
        Task get_return_object();
        Awaiter initial_suspend();
        struct End {
            bool await_ready() noexcept;
            template<typename T> void await_suspend(T) noexcept;
            void await_resume() noexcept;
        };
        End final_suspend() noexcept;
        void return_void();
        void unhandled_exception();
    };
};
struct Error {};
int redirect(Error&);
Awaiter handshake(int);
void call();
)cpp";

    TEST(FlowTest, ChecksCoroutineExitAndNestedOutput) {
        const std::string source = COROUTINE_TYPES + R"cpp(Task process() {
    call();
    Error ec;
    co_await handshake(redirect(ec));
    call();
    co_return;
})cpp";
        Diagnostics results;

        FlowRule().check(SourceContext("Coroutine.cpp", source), results);

        ASSERT_EQ(count(results, "BL-CLANG"), 0);

        EXPECT_EQ(count(results, "BL-OUTPUT-GAP"), 2);
        EXPECT_EQ(count(results, "BL-EXIT-GAP"), 1);
    }

    TEST(FlowTest, ChecksCoroutineLambdaAndAwaitArguments) {
        const std::string source = COROUTINE_TYPES + R"cpp(template<class F> void run(F) {}
void test() {
    run([]() -> Task {
        co_return;
    });

    run([]() -> Task {
        co_await handshake(
            1);

        co_return;
    });
})cpp";
        Diagnostics results;

        FlowRule({ "-std=c++2b" }).check(SourceContext("Coroutine.cpp", source), results);

        ASSERT_EQ(count(results, "BL-CLANG"), 0);

        EXPECT_EQ(count(results, "BL-LAMBDA"), 1);
        EXPECT_EQ(count(results, "BL-ARGUMENTS"), 1);
    }

    TEST(FlowTest, HandlesDocumentationAndLicenseSeparately) {
        const std::string text = "/** Copyright 2026 Test SPDX-License-Identifier: MIT */\n\n/** @brief Example. */\nvoid f();\n";
        Diagnostics results;

        FlowRule().check(SourceContext("Doc.hpp", text), results);

        EXPECT_TRUE(results.empty());

        FlowRule().check(SourceContext("Doc.cpp", text), results);

        EXPECT_EQ(count(results, "BL-DOC-CPP"), 1);
        EXPECT_EQ(count(results, "BL-COMMENT"), 0);
    }

    TEST(FlowTest, ChecksLinkedConstructs) {
        EXPECT_EQ(count(analyze("    if (ready) {\n        call();\n    }\n\n    else {\n        call();\n    }"), "BL-LINK-GAP"), 1);

        EXPECT_EQ(count(analyze("    try {}\n\n    catch (...) {}"), "BL-LINK-GAP"), 1);
        EXPECT_EQ(count(analyze("    do {}\n\n    while (ready);"), "BL-LINK-GAP"), 1);
    }

    TEST(FlowTest, SuppressionKeepsIndependentCommentWarnings) {
        const auto results = analyze("    Logger::log();\n    // reason\n    Logger::log();\n    Logger::log();");

        ASSERT_EQ(results.size(), 2u);
        EXPECT_EQ(count(results, "BL-LOG-GROUP"), 1);

        EXPECT_EQ(count(results, "BL-COMMENT"), 1);
    }

    TEST(FlowTest, HandlesSeparateSwitchArmsAndExits) {
        const auto results = analyze(R"(    switch (state) {
        case 0:
            throw 1;

        case 1:
            call();
            break;

        default:
            return;
    })");

        ASSERT_EQ(results.size(), 1u);
        EXPECT_EQ(results[0].code, "BL-EXIT-GAP");
    }

    TEST(FlowTest, FlagsBlankBlockEdgesAndMultipleStatements) {
        const auto results = analyze("\n    call(); call();\n");

        EXPECT_EQ(count(results, "BL-BLOCK-START"), 1);
        EXPECT_EQ(count(results, "BL-BLOCK-END"), 1);

        EXPECT_EQ(count(results, "BL-SAME-LINE"), 1);
    }

    TEST(FlowTest, VariableInitializedWithBracesIsNotAnOutputPair) {
        EXPECT_EQ(count(analyze("    int n{};\n    write(n);"), "BL-CALL-GAP"), 1);
    }

    TEST(FlowTest, ConditionCanHaveInitStatement) {
        EXPECT_TRUE(analyze("    if (int n = state; n > 0)\n        input(n);").empty());
    }

    TEST(FlowTest, NoControlGapAtOuterEdges) {
        EXPECT_TRUE(analyze("    for (;;) {\n        call();\n\n        break;\n    }").empty());
        EXPECT_TRUE(analyze("    if (ready)\n        call();\n\n    while (ready)\n        call();").empty());
    }

    TEST(FlowTest, ChecksOnlyActiveSource) {
        Diagnostics results;

        FlowRule({ "-DFEATURE=1" }).check(SourceContext("Test.cpp", "#if FEATURE\nvoid test() { int i; i++; return; }\n#endif\n"), results);

        EXPECT_EQ(count(results, "BL-EXIT-GAP"), 1);
    }
    TEST(FlowTest, IgnoresCatchInsideMacroExpansion) {
        const auto results = analyze("#define EXPECT_THROWN() try { call(); } catch (...) {}\n    EXPECT_THROWN();");

        EXPECT_TRUE(results.empty());
    }

    TEST(FlowTest, IgnoresSemicolonsInsideForHeader) {
        EXPECT_TRUE(analyze("    for (int i = 0; i < state; ++i)\n        input(i);").empty());
    }

    TEST(FlowTest, MultilineCallIsOneInstruction) {
        EXPECT_TRUE(analyze("    input(state\n          + state\n          + 1);\n    call();").empty());
    }

    TEST(FlowTest, ConditionalBreakDoesNotPreventFallthrough) {
        const auto results = analyze(R"(    switch (state) {
        case 1:
            if (ready)
                break;

        default:
            return;
    })");

        EXPECT_EQ(count(results, "BL-FALLTHROUGH"), 1);
    }

}
