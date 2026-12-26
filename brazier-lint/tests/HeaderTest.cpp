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

    Diagnostics check_header(std::string text, const char* path = "Sample.hpp") {
        Diagnostics results;

        FlowRule().check(SourceContext(path, std::move(text)), results);

        for (const auto& issue : results)
            EXPECT_NE(issue.code, "BL-CLANG") << issue.message;

        return results;
    }

    int hits(const Diagnostics& results, std::string_view code) {
        return static_cast<int>(std::count_if(results.begin(), results.end(), [&](const auto& issue) { return issue.code == code; }));
    }

    TEST(HeaderTest, DeclarationsAndTypes) {
        const auto issues = check_header(R"cpp(using Size = unsigned;
typedef int Value;
template<class T> concept Small = sizeof(T) < 8;
struct Sample { int n = 1; void run(); virtual int get() = 0; };
void run();)cpp");

        EXPECT_EQ(hits(issues, "BL-HEADER"), 0);
    }

    TEST(HeaderTest, DefaultedAndDeleted) {
        const auto issues = check_header(R"cpp(struct Sample { Sample() = default; Sample(int) = delete; ~Sample(); };
inline Sample::~Sample() = default;)cpp");

        EXPECT_EQ(hits(issues, "BL-HEADER"), 0);
    }

    TEST(HeaderTest, OrdinaryAndInlineFunctions) {
        const auto issues = check_header(R"cpp(void run() {}
inline int get() { return 1; }
static void reset() {})cpp");

        EXPECT_EQ(hits(issues, "BL-HEADER"), 3);
    }

    TEST(HeaderTest, GettersSettersAndEmptyMethods) {
        const auto issues = check_header(R"cpp(class Sample {
    int n_;
    int get() const { return n_; }
    void set(int n) { n_ = n; }
    void reset() {}
};)cpp");

        EXPECT_EQ(hits(issues, "BL-HEADER"), 3);
    }

    TEST(HeaderTest, ConstructorsAndDestructors) {
        const auto issues = check_header(R"cpp(struct Sample {
    int n;
    Sample() : n(1) {}
    virtual ~Sample() {}
};)cpp");

        EXPECT_EQ(hits(issues, "BL-HEADER"), 2);
    }

    TEST(HeaderTest, EmptyVirtualOverrides) {
        const auto issues = check_header(R"cpp(struct Base { virtual void run() {} };
struct Sample : Base { void run() override { /* empty */ } };)cpp");

        EXPECT_EQ(hits(issues, "BL-HEADER"), 0);
    }

    TEST(HeaderTest, VirtualLogic) {
        const auto issues = check_header(R"cpp(struct Sample { virtual void run() { return; } virtual void reset() { ; } };)cpp");

        EXPECT_EQ(hits(issues, "BL-HEADER"), 2);
    }

    TEST(HeaderTest, TemplateContexts) {
        const auto issues = check_header(R"cpp(template<class T> inline void run(T) {}
template<class T> struct Sample {
    Sample() {}
    void reset();
    struct Inner { void run() {} };
};
template<class T> void Sample<T>::reset() {}
struct Other { template<class T> void run(T) {} };)cpp");

        EXPECT_EQ(hits(issues, "BL-HEADER"), 0);
    }

    TEST(HeaderTest, ConstantEvaluation) {
        const auto issues = check_header(R"cpp(inline constexpr int get() { return 1; }
consteval int size() { return 2; }
struct Sample { constexpr Sample() {} constexpr int value() const { return 3; } };)cpp");

        EXPECT_EQ(hits(issues, "BL-HEADER"), 0);
    }

    TEST(HeaderTest, OutOfClassAndOperators) {
        const auto issues = check_header(R"cpp(struct Sample { int get(); operator int() { return 1; } };
inline int Sample::get() { return 1; })cpp");

        EXPECT_EQ(hits(issues, "BL-HEADER"), 2);
    }

    TEST(HeaderTest, IgnoresNestedKeywordsAndLambdas) {
        const auto issues = check_header(R"cpp(auto callback = [] { return 1; };
void run() { constexpr int n = 1; }
void reset() { if constexpr (true) {} })cpp");

        EXPECT_EQ(hits(issues, "BL-HEADER"), 2);
    }

    TEST(HeaderTest, FunctionTryBlock) {
        const auto issues = check_header(R"cpp(void run() try {} catch (...) {})cpp");

        EXPECT_EQ(hits(issues, "BL-HEADER"), 1);
    }

    TEST(HeaderTest, ImplementationFile) {
        const auto issues = check_header(R"cpp(inline void run() {}
struct Sample { void reset() {} };)cpp", "Sample.cpp");

        EXPECT_EQ(hits(issues, "BL-HEADER"), 0);
    }

    TEST(HeaderTest, PlacementIsIndependentOfFormatting) {
        const auto issues = check_header("inline int get() {\n    return 42;\n}");

        EXPECT_EQ(hits(issues, "BL-HEADER"), 1);
        EXPECT_EQ(hits(issues, "BL-FUNCTION"), 1);

        const auto allowed = check_header("constexpr int get() {\n    return 42;\n}");

        EXPECT_EQ(hits(allowed, "BL-HEADER"), 0);
        EXPECT_EQ(hits(allowed, "BL-FUNCTION"), 1);
    }

    TEST(HeaderTest, ReportsWarningAtNameWithInlineAdvice) {
        const auto issues = check_header("/** @brief Runs. */\ninline void run() {}");

        ASSERT_EQ(issues.size(), 1u);

        EXPECT_EQ(issues.front().severity, Severity::Warning);
        EXPECT_NE(issues.front().message.find("inline"), std::string::npos);

        EXPECT_EQ(issues.front().line, 2u);
        EXPECT_EQ(issues.front().column, 13u);
    }

}
