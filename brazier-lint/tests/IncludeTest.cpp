/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "IncludeTest.hpp"

namespace include_tests {

    using namespace brazier_lint;

    Diagnostics includes(std::string text, const char* name) {
        Diagnostics results;

        const std::string root = TEST_INPUT_DIR "/includes";
        const std::string path = root + "/src/" + name;

        FlowRule({ "-I" + root + "/include", "-I" + root + "/vendor" }).check(SourceContext(path, std::move(text)), results);

        for (const auto& issue : results)
            EXPECT_NE(issue.code, "BL-CLANG") << issue.message;

        std::erase_if(results, [](const auto& issue) { return !issue.code.starts_with("BL-INCLUDE-"); });

        return results;
    }

    int hits(const Diagnostics& results, std::string_view code) {
        return static_cast<int>(std::count_if(results.begin(), results.end(), [&](const auto& issue) { return issue.code == code; }));
    }

    TEST(IncludeTest, ReviewExample) {
        const auto issues = includes(R"cpp(#include "../include/HttpServer.hpp"

#include <boost/asio.hpp>

#include <algorithm>

#include "Logger.hpp"
void HttpServer::run() {}
Io io;
Algorithm alg;
Logger logger;)cpp", "HttpServer.cpp");

        EXPECT_EQ(hits(issues, "BL-INCLUDE-EXTRA"), 2);
        EXPECT_EQ(hits(issues, "BL-INCLUDE-PROJECT"), 1);

        EXPECT_EQ(issues.size(), 3u);
    }

    TEST(IncludeTest, NoAlphabeticalOrder) {
        const auto issues = includes(R"cpp(#include <boost/asio.hpp>

#include <vector>
#include <algorithm>

#include "Logger.hpp"
Io io;
Vector v;
Algorithm a;
Logger l;)cpp");

        EXPECT_EQ(issues.size(), 0u);
    }

    TEST(IncludeTest, RejectsWrongDelimiters) {
        const auto issues = includes(R"cpp(#include "boost/asio.hpp"

#include "vector"

#include <Logger.hpp>
Io io;
Vector v;
Logger l;)cpp");

        EXPECT_EQ(hits(issues, "BL-INCLUDE-STYLE"), 3);
        EXPECT_EQ(issues.size(), 3u);
    }

    TEST(IncludeTest, ExternalLibraryBoundaries) {
        EXPECT_EQ(hits(includes("#include <boost/asio.hpp>\n#include <Feature.hpp>\n"), "BL-INCLUDE-GAP"), 1);
        EXPECT_EQ(hits(includes("#include <boost/asio.hpp>\n\n#include <Feature.hpp>\n"), "BL-INCLUDE-GAP"), 0);

        EXPECT_EQ(hits(includes("#include \"boost/asio.hpp\"\n#include \"Logger.hpp\"\n"), "BL-INCLUDE-GAP"), 0);
        EXPECT_EQ(hits(includes("#include <vector>\n#include <algorithm>\n"), "BL-INCLUDE-GAP"), 0);
    }

    TEST(IncludeTest, MissingGroupGap) {
        const auto issues = includes(R"cpp(#include <vector>
// comment
#include "Logger.hpp"
Vector v;
Logger l;)cpp");

        EXPECT_EQ(hits(issues, "BL-INCLUDE-GAP"), 1);
        EXPECT_EQ(issues.size(), 1u);
    }

    TEST(IncludeTest, WrongGroupOrder) {
        const auto issues = includes(R"cpp(#include "Types.hpp"

#include <algorithm>
Type t;
Algorithm a;)cpp");

        EXPECT_EQ(hits(issues, "BL-INCLUDE-ORDER"), 1);
        EXPECT_EQ(issues.size(), 1u);
    }

    TEST(IncludeTest, OwnHeaderFirst) {
        const auto issues = includes(R"cpp(#include <algorithm>

#include "HttpServer.hpp"
void HttpServer::run() {}
Algorithm a;)cpp", "HttpServer.cpp");

        EXPECT_EQ(hits(issues, "BL-INCLUDE-OWN"), 1);
        EXPECT_EQ(hits(issues, "BL-INCLUDE-EXTRA"), 1);

        EXPECT_EQ(issues.size(), 2u);
    }

    TEST(IncludeTest, OwnGroupSeparated) {
        const auto issues = includes(R"cpp(#include "HttpServer.hpp"
#include <vector>
Vector v;
void HttpServer::run() {})cpp", "HttpServer.cpp");

        EXPECT_EQ(hits(issues, "BL-INCLUDE-EXTRA"), 1);
        EXPECT_EQ(hits(issues, "BL-INCLUDE-GAP"), 1);

        EXPECT_EQ(issues.size(), 2u);
    }

    TEST(IncludeTest, RequiresExistingHeader) {
        const auto issues = includes(R"cpp(int value;)cpp", "HttpServer.cpp");

        EXPECT_EQ(hits(issues, "BL-INCLUDE-OWN"), 1);
        EXPECT_EQ(issues.size(), 1u);
    }

    TEST(IncludeTest, NoMatchingHeader) {
        const auto issues = includes(R"cpp(int value;)cpp", "Other.cpp");

        EXPECT_EQ(issues.size(), 0u);
    }

    TEST(IncludeTest, DuplicateResolvedPath) {
        const auto issues = includes(R"cpp(#include "Logger.hpp"
#include "../include/Logger.hpp"
Logger l;)cpp");

        EXPECT_EQ(hits(issues, "BL-INCLUDE-DUPLICATE"), 1);
        EXPECT_EQ(issues.size(), 1u);
    }

    TEST(IncludeTest, UnusedHeaders) {
        const auto issues = includes(R"cpp(#include <algorithm>

#include "Unused.hpp")cpp");

        EXPECT_TRUE(issues.empty());
    }

    TEST(IncludeTest, UnusedProjectHeaderInSource) {
        const auto issues = includes(R"cpp(#include "Unused.hpp")cpp", "Other.cpp");

        EXPECT_EQ(hits(issues, "BL-INCLUDE-PROJECT"), 1);
        EXPECT_EQ(issues.size(), 1u);
    }

    TEST(IncludeTest, UnusedExternalHeaderInSource) {
        const auto issues = includes(R"cpp(#include <vector>)cpp", "Other.cpp");

        EXPECT_EQ(hits(issues, "BL-INCLUDE-EXTRA"), 1);
        EXPECT_EQ(issues.size(), 1u);
    }

    TEST(IncludeTest, MacroUse) {
        const auto issues = includes(R"cpp(#include <Feature.hpp>
int value = FEATURE;)cpp");

        EXPECT_EQ(issues.size(), 0u);
    }

    TEST(IncludeTest, TransitiveUse) {
        const auto issues = includes(R"cpp(#include "Alias.hpp"
Type value;)cpp");

        EXPECT_EQ(issues.size(), 0u);
    }

    TEST(IncludeTest, InactiveBranch) {
        const auto issues = includes(R"cpp(#if 0
#include "Unused.hpp"
#endif)cpp");

        EXPECT_EQ(issues.size(), 0u);
    }

    TEST(IncludeTest, OwnHeaderAlone) {
        const auto issues = includes(R"cpp(#include "../include/HttpServer.hpp"
void HttpServer::run() {})cpp", "HttpServer.cpp");

        EXPECT_EQ(issues.size(), 0u);
    }

    TEST(IncludeTest, DuplicateWithoutGuardStillReported) {
        const std::string path = TEST_INPUT_DIR "/includes/src/Bad.hpp";
        const std::string text = "#include \"BadHeader.hpp\"\n#include \"BadHeader.hpp\"\n";

        Diagnostics issues;

        FlowRule().check(SourceContext(path, text), issues);

        EXPECT_EQ(hits(issues, "BL-CLANG"), 1);
        EXPECT_EQ(hits(issues, "BL-INCLUDE-DUPLICATE"), 1);
    }

    TEST(IncludeTest, CategorySeveritiesAreIndependent) {
        const auto issues = includes("#include <vector>\n\n#include \"Unused.hpp\"\n", "Other.cpp");

        ASSERT_EQ(issues.size(), 2u);

        EXPECT_EQ(issues.front().severity, Severity::Warning);
        EXPECT_EQ(issues.back().severity, Severity::Error);
    }

    TEST(IncludeTest, MacroAndCommentAroundDirective) {
        const auto issues = includes("#define HEADER <Feature.hpp>\n# include /* header */ HEADER\nint n = FEATURE;");

        EXPECT_TRUE(issues.empty());
    }

    TEST(IncludeTest, UsesOwnHeaderWithQuotesOnly) {
        const auto issues = includes("#include <HttpServer.hpp>\nvoid HttpServer::run() {}", "HttpServer.cpp");

        EXPECT_EQ(hits(issues, "BL-INCLUDE-STYLE"), 1);
        EXPECT_EQ(issues.size(), 1u);
    }

}
