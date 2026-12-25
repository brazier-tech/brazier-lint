/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>

#include "brazier_lint/core/Analyzer.hpp"
#include "brazier_lint/rules/PreambleRule.hpp"
#include "brazier_lint/rules/WhitespaceRule.hpp"

namespace {

    using namespace brazier_lint;

    const std::string LICENSE = R"lic(/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

)lic";

    Diagnostics analyze(std::string text, const char* path = "Sample.cpp") {
        const SourceContext source(path, std::move(text));
        Diagnostics results;

        WhitespaceRule().check(source, results);
        PreambleRule().check(source, results);

        return results;
    }

    std::size_t count(const Diagnostics& results, std::string_view code) {
        return std::count_if(results.begin(), results.end(), [&](const auto& finding) { return finding.code == code; });
    }

    TEST(SourceTest, SupportsBomMixedNewlinesAndUnterminatedLastLine) {
        const std::string bytes = "\xEF\xBB\xBFone\r\n\nthree";
        const SourceContext source("test.cpp", bytes);

        EXPECT_EQ(source.bytes(), bytes);
        ASSERT_EQ(source.lineCount(), 3u);

        EXPECT_EQ(source.line(1), "one");

        EXPECT_EQ(source.line(2), "");
        EXPECT_EQ(source.line(3), "three");

        EXPECT_THROW(static_cast<void>(source.line(0)), std::out_of_range);
        EXPECT_THROW(static_cast<void>(source.line(4)), std::out_of_range);
    }

    TEST(SourceTest, ExpandsTabsAtFourColumnStops) {
        EXPECT_EQ(SourceContext::visualWidth("\t"), 4u);
        EXPECT_EQ(SourceContext::visualWidth("abc\t"), 4u);

        EXPECT_EQ(SourceContext::visualWidth("abcd\t"), 8u);
        EXPECT_EQ(SourceContext::visualWidth("ячейка\t"), 8u);
    }

    TEST(AnalyzerTest, AcceptsExactly150Columns) {
        EXPECT_TRUE(analyze(LICENSE + "\t" + std::string(146, 'a') + "\n").empty());
    }

    TEST(AnalyzerTest, WarnsAt151ColumnsIncludingIndent) {
        const auto results = analyze(LICENSE + "\t" + std::string(147, 'a') + "\n");

        ASSERT_EQ(results.size(), 1u);
        EXPECT_EQ(results[0].code, "BL-LENGTH");

        EXPECT_EQ(results[0].line, 9u);
        EXPECT_EQ(results[0].column, 151u);

        EXPECT_EQ(results[0].severity, Severity::Warning);
        EXPECT_EQ(results[0].file, "Sample.cpp");
    }

    TEST(AnalyzerTest, ReportsFirstTrailingWhitespaceAtVisualColumn) {
        const auto results = analyze(LICENSE + "\tЯ; \t\r\n");

        ASSERT_EQ(results.size(), 1u);
        EXPECT_EQ(results.front().column, 7u);

        EXPECT_EQ(results.front().code, "BL-TRAILING");
        EXPECT_EQ(results.front().severity, Severity::Error);
    }

    TEST(AnalyzerTest, CountsWhitespaceOnlyLinesAsBlank) {
        const auto results = analyze(LICENSE + "a();\n\t \n\n\nb();\n");

        EXPECT_EQ(count(results, "BL-TRAILING"), 1u);
        EXPECT_EQ(count(results, "BL-BLANK"), 1u);
    }

    TEST(AnalyzerTest, AcceptsCrlfLicense) {
        std::string crlf;

        for (const char c : LICENSE)
            crlf += c == '\n' ? "\r\n" : std::string(1, c);

        EXPECT_TRUE(analyze(crlf + "int n;\r\n").empty());
    }

    TEST(AnalyzerTest, ChecksMissingAndExtraTerminators) {
        EXPECT_EQ(count(analyze(LICENSE + "int n;"), "BL-EOF"), 1u);
        EXPECT_EQ(count(analyze(LICENSE + "int n;\r\n\r\n"), "BL-EOF"), 1u);

        EXPECT_EQ(count(analyze(""), "BL-EOF"), 1u);
        EXPECT_EQ(count(analyze(""), "BL-LICENSE"), 1u);
    }

    TEST(AnalyzerTest, ChecksBothLicenseFieldsAtStartOnly) {
        EXPECT_EQ(count(analyze("// Copyright Test\n\nint n;\n"), "BL-LICENSE"), 1u);
        EXPECT_EQ(count(analyze("// SPDX-License-Identifier: MIT\n\nint n;\n"), "BL-LICENSE"), 1u);

        EXPECT_EQ(count(analyze("int n;\n" + LICENSE + "int m;\n"), "BL-LICENSE"), 1u);
        EXPECT_EQ(count(analyze("// Copyright Test SPDX-License-Identifier:\n\nint n;\n"), "BL-LICENSE"), 1u);
    }

    TEST(AnalyzerTest, EnforcesExactLicenseOnAllSevenLines) {
        std::size_t offset = 0;

        for (unsigned line = 1; line <= 7; ++line) {
            auto text = LICENSE + "int n;\n";

            text[offset] = 'X';

            const auto results = analyze(text);

            ASSERT_EQ(count(results, "BL-LICENSE"), 1u);
            EXPECT_EQ(results.front().line, line);

            offset = text.find('\n', offset) + 1;
        }
    }

    TEST(AnalyzerTest, RejectsAbbreviatedAndAlteredLicense) {
        auto wrong = LICENSE;

        wrong.replace(wrong.find("2026"), 4, "2025");

        EXPECT_EQ(count(analyze(wrong + "void run();\n"), "BL-LICENSE"), 1u);
        EXPECT_EQ(count(analyze("// Copyright Test\n// SPDX-License-Identifier: MIT\n\nvoid run();\n"), "BL-LICENSE"), 1u);

        EXPECT_TRUE(analyze("\xEF\xBB\xBF" + LICENSE + "#pragma once\n\nint n;\n", "Test.hpp").empty());
    }

    TEST(AnalyzerTest, RequiresGapAfterLicense) {
        const auto results = analyze(LICENSE.substr(0, LICENSE.size() - 1) + "int n;\n");

        ASSERT_EQ(results.size(), 1u);
        EXPECT_EQ(results.front().code, "BL-LICENSE-GAP");
    }

    TEST(AnalyzerTest, RecognizesHeaderAndPragmaWithWhitespace) {
        EXPECT_TRUE(analyze(LICENSE + "# pragma  once\n\nint value;\n", "Sample.hpp").empty());
        EXPECT_TRUE(analyze(LICENSE + "int value;\n").empty());
    }

    TEST(AnalyzerTest, IgnoresPragmaInsideString) {
        const auto results = analyze(LICENSE + "auto raw = R\"(\n#pragma once\n)\";\n", "Sample.hpp");

        EXPECT_EQ(count(results, "BL-PRAGMA"), 1u);
    }

    TEST(AnalyzerTest, RequiresBlankAfterPragma) {
        const auto results = analyze(LICENSE + "#pragma once\nint value;\n", "Sample.hpp");

        ASSERT_EQ(results.size(), 1u);
        EXPECT_EQ(results.front().code, "BL-PRAGMA-GAP");
    }

    TEST(AnalyzerTest, RejectsUnsupportedExtension) {
        EXPECT_EQ(count(analyze(LICENSE + "int n;\n", "Sample.h"), "BL-EXT"), 1u);
    }

    TEST(AnalyzerTest, ReportsInSourceOrderAndResetsBetweenFiles) {
        Analyzer analyzer;
        const SourceContext source("bad.cpp", "int a;\nint b; \n");

        const auto results = analyzer.analyze(source);

        ASSERT_EQ(results.size(), 2u);
        EXPECT_EQ(results[0].line, 1u);

        EXPECT_EQ(results[1].line, 2u);
        EXPECT_TRUE(analyzer.analyze(SourceContext("good.cpp", LICENSE + "int n;\n")).empty());
    }

    TEST(AnalyzerTest, RejectsNullRules) {
        Analyzer analyzer;

        EXPECT_THROW(analyzer.addRule(nullptr), std::invalid_argument);
    }

}
