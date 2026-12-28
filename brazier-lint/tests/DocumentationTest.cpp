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

    Diagnostics docs(std::string text) {
        Diagnostics results;

        FlowRule().check(SourceContext("Sample.hpp", std::move(text)), results);

        for (const auto& issue : results)
            EXPECT_NE(issue.code, "BL-CLANG") << issue.message;

        return results;
    }

    int hits(const Diagnostics& results, std::string_view code) {
        return static_cast<int>(std::count_if(results.begin(), results.end(), [&](const auto& issue) { return issue.code == code; }));
    }

    TEST(DocumentationTest, MalformedBriefHasOneDiagnostic) {
        const auto issues = docs("/* @brief Opening price. */\nstruct Candle {};");

        EXPECT_EQ(hits(issues, "BL-DOC-FORMAT"), 1);
        EXPECT_EQ(hits(issues, "BL-COMMENT"), 0);
        EXPECT_EQ(hits(issues, "BL-DOC-MISSING"), 0);
        EXPECT_EQ(hits(issues, "BL-DOC-LAYOUT"), 0);
        EXPECT_EQ(hits(docs("/* Ordinary comment */\nstruct Candle {};"), "BL-COMMENT"), 1);
    }

    TEST(DocumentationTest, RequiresAllMembers) {
        const auto issues = docs(R"cpp(class Sample {
    Sample(); ~Sample(); int n_; static int count_; void run();
    enum class State { Ready, Done }; };)cpp");

        EXPECT_EQ(hits(issues, "BL-DOC-MISSING"), 9);
    }

    TEST(DocumentationTest, ExemptsLicense) {
        const auto issues = docs(R"cpp(/** Copyright 2026 */
void a();
/** @brief Runs. */
void b();
void b();)cpp");

        EXPECT_EQ(hits(issues, "BL-DOC-MISSING"), 2);
    }

    TEST(DocumentationTest, AcceptsFunctionTemplate) {
        const auto issues = docs(R"cpp(/**
 * @brief Looks up a value.
 * @tparam T Type.
 * @tparam N Size.
 * @param[in] value Key.
 * @return Entry.
 */
template<class T, int N>
[[nodiscard]] T lookup(T value);)cpp");

        EXPECT_TRUE(issues.empty());
    }

    TEST(DocumentationTest, AcceptsClassTemplate) {
        const auto issues = docs(R"cpp(/** @brief Stores a value. @tparam T Value type. */
template<class T>
struct Sample {
    /** @brief Reads. @return Stored value. */
    [[nodiscard]] T read() const;
};)cpp");

        EXPECT_TRUE(issues.empty());
    }

    TEST(DocumentationTest, ChecksParameterNames) {
        const auto issues = docs(R"cpp(/** @brief Runs. @param a First. @param a Again. @param old Removed. */
int run(int a, int b);)cpp");

        EXPECT_EQ(hits(issues, "BL-DOC-PARAM"), 3);
        EXPECT_EQ(hits(issues, "BL-DOC-RETURN"), 1);
    }

    TEST(DocumentationTest, ChecksEmptyDescriptions) {
        const auto issues = docs(R"cpp(/** @brief Reads. @tparam Old Name. @param x @return */
template<class T> T read(T x);)cpp");

        EXPECT_EQ(hits(issues, "BL-DOC-TPARAM"), 2);
        EXPECT_EQ(hits(issues, "BL-DOC-PARAM"), 1);

        EXPECT_EQ(hits(issues, "BL-DOC-RETURN"), 1);
    }

    TEST(DocumentationTest, ChecksLanguageAndBrief) {
        const auto issues = docs(R"cpp(/** Запускает сервер. */
void run();)cpp");

        EXPECT_EQ(hits(issues, "BL-DOC-BRIEF"), 1);
        EXPECT_EQ(hits(issues, "BL-DOC-LANGUAGE"), 1);
    }

    TEST(DocumentationTest, ChecksLayout) {
        const auto issues = docs(R"cpp(/**
 * @brief Stops.
 */

void stop();)cpp");

        EXPECT_EQ(hits(issues, "BL-DOC-LAYOUT"), 1);
        EXPECT_EQ(hits(issues, "BL-DOC-GAP"), 1);
    }

    TEST(DocumentationTest, WarnsAboutThrows) {
        const auto issues = docs(R"cpp(/** @brief Runs. */
void run() { throw 1; }
/** @brief Stops. */
void stop() noexcept(false);)cpp");

        EXPECT_EQ(hits(issues, "BL-DOC-THROWS"), 2);

        for (const auto& issue : issues)
            EXPECT_EQ(issue.severity, Severity::Warning);
    }

    TEST(DocumentationTest, IgnoresNestedLambda) {
        const auto issues = docs(R"cpp(/** @brief Runs. @throws int Failure. */
void run() { throw 1; }
/** @brief Stops. */
void stop() { auto f = [] { throw 1; }; })cpp");

        EXPECT_EQ(hits(issues, "BL-HEADER"), 2);
        EXPECT_EQ(issues.size(), 2u);
    }

    TEST(DocumentationTest, AcceptsLineSeries) {
        const auto issues = docs(R"cpp(/// @brief Checks a value.
/// @param n Number.
/// @return Result.
bool check(int n);)cpp");

        EXPECT_TRUE(issues.empty());
    }

    TEST(DocumentationTest, ChecksUnattachedBlock) {
        const auto issues = docs(R"cpp(/** Missing tag. */)cpp");

        EXPECT_EQ(hits(issues, "BL-DOC-BRIEF"), 1);
    }

}
