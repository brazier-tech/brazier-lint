/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>

#include <fstream>
#include <sstream>
#include <string>

#include "brazier_lint/cli/Cli.hpp"
#include "brazier_lint/cli/Project.hpp"
#include "brazier_lint/reporters/GitHubReporter.hpp"
#include "brazier_lint/reporters/JsonReporter.hpp"
#include "brazier_lint/reporters/MarkdownReporter.hpp"

TEST(CliTest, UnlistedSourceDoesNotBorrowTargetFlags) {
    using namespace brazier_lint;
    const std::filesystem::path root(TEST_INPUT_DIR);
    const auto common = root.string();
    const auto vendor = (root / "includes/vendor").string();
    const auto other = (root / "includes/include").string();
    const CompilationDatabase db{
        { root / "One.cpp", { "-I", common, "-isystem", vendor, "-D", "ONE", "-include", "config.h", "-std=c++23" } },
        { root / "other/Probe.cpp", { "-I", common, "-I", other, "-U", "ONE", "--target=other", "-m32" } }
    };
    const auto probe = root / "Probe.cpp";
    const CompileFlags shared{ "-I", common };
    const CompileFlags expected{ "-I", common, "-isystem", vendor };

    EXPECT_EQ(file_flags(db, root / "One.cpp"), db.at(root / "One.cpp"));
    EXPECT_EQ(file_flags(db, probe, "int main();"), shared);
    EXPECT_EQ(file_flags(db, probe, "#include <Feature.hpp>"), expected);
    EXPECT_EQ(file_flags(db, probe, "#include <Feature.hpp>\n#include <Types.hpp>"), shared);
    EXPECT_TRUE(file_flags({}, probe).empty());
}

TEST(CliTest, AmbiguousIncludeDoesNotSelectPrivateDirectory) {
    using namespace brazier_lint;
    const std::filesystem::path root(TEST_INPUT_DIR);
    const auto first = (root / "includes/include").string();
    const auto second = (root / "includes/vendor").string();
    std::ofstream(root / "includes/include/Shared.hpp") << "#define FIRST 1\n";
    std::ofstream(root / "includes/vendor/Shared.hpp") << "#define SECOND 1\n";
    const CompilationDatabase db{
        { root / "One.cpp", { "-I", first, "-D", "FIRST" } },
        { root / "Two.cpp", { "-I", second, "-D", "SECOND" } }
    };

    EXPECT_TRUE(file_flags(db, root / "Probe.cpp", "#include <Shared.hpp>").empty());
}

TEST(CliTest, PrintsConfiguredVersion) {
    std::ostringstream output;
    std::ostringstream errors;

    const char* args[] = { "--version" };

    EXPECT_EQ(brazier_lint::run_cli(args, output, errors), 0);

    EXPECT_EQ(output.str(), "BrazierLint " EXPECTED_VERSION "\n");
    EXPECT_TRUE(errors.str().empty());
}

TEST(CliTest, PrintsHelp) {
    std::ostringstream output;
    std::ostringstream errors;

    const char* args[] = { "--help" };

    EXPECT_EQ(brazier_lint::run_cli(args, output, errors), 0);

    EXPECT_TRUE(output.str().starts_with("Usage: brazier-lint"));
    EXPECT_TRUE(errors.str().empty());
}

TEST(CliTest, RejectsUnknownOption) {
    std::ostringstream output;
    std::ostringstream errors;

    const char* args[] = { "--unknown" };

    EXPECT_EQ(brazier_lint::run_cli(args, output, errors), 2);

    EXPECT_NE(errors.str().find("--unknown"), std::string::npos);
    EXPECT_TRUE(output.str().empty());
}

TEST(CliTest, RejectsMissingArguments) {
    std::ostringstream output;
    std::ostringstream errors;

    EXPECT_EQ(brazier_lint::run_cli({}, output, errors), 2);

    EXPECT_TRUE(errors.str().starts_with("Usage: brazier-lint"));
    EXPECT_TRUE(output.str().empty());
}

TEST(CliTest, WarningsDoNotFailTheCheck) {
    std::ostringstream output;
    std::ostringstream errors;

    const char* args[] = { "--file", TEST_INPUT_DIR "/warning.cpp" };

    EXPECT_EQ(brazier_lint::run_cli(args, output, errors), 0);
    EXPECT_NE(output.str().find("warning [BL-LENGTH]"), std::string::npos);

    EXPECT_TRUE(errors.str().empty());
}

TEST(CliTest, ScansAllFilesAfterRuleError) {
    std::ostringstream output;
    std::ostringstream errors;

    const char* args[] = { "--files", TEST_INPUT_DIR "/error.hpp", TEST_INPUT_DIR "/warning.cpp" };

    EXPECT_EQ(brazier_lint::run_cli(args, output, errors), 1);
    EXPECT_NE(output.str().find("error [BL-PRAGMA]"), std::string::npos);

    EXPECT_NE(output.str().find("Files checked: 2, errors: 1, warnings: 1"), std::string::npos);
    EXPECT_TRUE(errors.str().empty());
}

TEST(CliTest, ReadFailureTakesPriorityAndDoesNotStopRemainingChecks) {
    std::ostringstream output;
    std::ostringstream errors;

    const char* args[] = { "--files", TEST_INPUT_DIR "/missing.cpp", TEST_INPUT_DIR "/error.hpp" };

    EXPECT_EQ(brazier_lint::run_cli(args, output, errors), 2);
    EXPECT_NE(errors.str().find("missing.cpp"), std::string::npos);

    EXPECT_NE(output.str().find("Files checked: 1, errors: 1"), std::string::npos);
}

TEST(CliTest, RequiresFileArguments) {
    std::ostringstream output;
    std::ostringstream errors;

    const char* args[] = { "--files" };

    EXPECT_EQ(brazier_lint::run_cli(args, output, errors), 2);
    EXPECT_FALSE(errors.str().empty());
}

TEST(CliTest, DiscoversBuildAndChecksOnlyProjectFiles) {
    std::ostringstream output;
    std::ostringstream errors;

    const char* args[] = { "--all", TEST_INPUT_DIR "/project" };

    EXPECT_EQ(brazier_lint::run_cli(args, output, errors), 0) << output.str() << errors.str();
    EXPECT_NE(output.str().find("Files checked: 3, errors: 0"), std::string::npos);

    EXPECT_NE(output.str().find("compile_commands.json"), std::string::npos);
}

TEST(CliTest, AcceptsDatabaseFileAndAppendsManualFlags) {
    std::ostringstream output;
    std::ostringstream errors;

    const char* db = TEST_INPUT_DIR "/project/build/compile_commands.json";

    const char* args[] = { "-p", db, "--file", TEST_INPUT_DIR "/project/Unit.hpp", "--", "-UVALUE" };

    EXPECT_EQ(brazier_lint::run_cli(args, output, errors), 1) << output.str();
    EXPECT_NE(output.str().find("wrong command"), std::string::npos);
}

TEST(CliTest, RejectsMissingExplicitDatabase) {
    std::ostringstream output;
    std::ostringstream errors;

    const char* args[] = { "--all", TEST_INPUT_DIR "/project", "-p", TEST_INPUT_DIR "/missing" };

    EXPECT_EQ(brazier_lint::run_cli(args, output, errors), 2);
    EXPECT_NE(errors.str().find("compile_commands.json"), std::string::npos);
}

namespace {

    std::string read_text(const char* path) {
        std::ifstream input(path, std::ios::binary);

        return { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
    }

    brazier_lint::Report example_report() {
        brazier_lint::Report report;
        const auto level = brazier_lint::Severity::Warning;

        report.add("a,b%|.cpp", { { "a,b%|.cpp", 17, 4, level, "BL-X", "50% \"quoted\"\\\r\n::error::\t" } });
        report.add("clean.hpp", {});

        return report;
    }

}

TEST(ReporterTest, EscapesGitHubCommands) {
    std::ostringstream stream;

    brazier_lint::GitHubReporter{}.write(example_report(), stream);

    EXPECT_EQ(stream.str(), "::warning file=a%2Cb%25|.cpp,line=17,col=4,title=BL-X::50%25 \"quoted\"\\%0D%0A::error::\t\n");
}

TEST(ReporterTest, EscapesJsonStrings) {
    std::ostringstream stream;

    brazier_lint::JsonReporter{}.write(example_report(), stream);

    EXPECT_NE(stream.str().find(R"(50% \"quoted\"\\\u000d\u000a::error::\u0009)"), std::string::npos);
    EXPECT_NE(stream.str().find("\"files_checked\": 2"), std::string::npos);

    EXPECT_NE(stream.str().find("\"warnings\": 1"), std::string::npos);
    EXPECT_NE(stream.str().find("\"column\": 4"), std::string::npos);
}

TEST(ReporterTest, MarkdownKeepsCleanFilesAndEscapesCells) {
    std::ostringstream stream;

    brazier_lint::MarkdownReporter{}.write(example_report(), stream);

    EXPECT_NE(stream.str().find("a,b%&#124;.cpp | 0 | 1 |"), std::string::npos);
    EXPECT_NE(stream.str().find("clean.hpp | 0 | 0 |"), std::string::npos);

    EXPECT_NE(stream.str().find("**Total** | **0** | **1**"), std::string::npos);
}

TEST(CliTest, JsonWithDatabaseContainsOnlyOneDocument) {
    std::ostringstream output;
    std::ostringstream errors;

    const char* args[] = { "--format", "json", "--all", TEST_INPUT_DIR "/project" };

    EXPECT_EQ(brazier_lint::run_cli(args, output, errors), 0);
    EXPECT_TRUE(output.str().starts_with("{\n"));

    EXPECT_TRUE(output.str().ends_with("}\n"));
    EXPECT_EQ(output.str().find("Compilation database:"), std::string::npos);

    EXPECT_NE(output.str().find("\"version\": \"" EXPECTED_VERSION "\""), std::string::npos);
    EXPECT_NE(output.str().find("\"files_checked\": 3"), std::string::npos);
}

TEST(CliTest, CombinesFileListOutputAndSummary) {
    std::ostringstream output;
    std::ostringstream errors;

    const auto list = TEST_INPUT_DIR "/changed files.txt";
    const auto json = TEST_INPUT_DIR "/report.json";

    const auto summary = TEST_INPUT_DIR "/report.md";
    const auto sample = TEST_INPUT_DIR "/with space.cpp";

    std::ofstream(sample, std::ios::binary) << read_text(TEST_INPUT_DIR "/warning.cpp");
    std::ofstream(list, std::ios::binary) << "\xEF\xBB\xBF" << sample << "\r\n\n" << sample << "\n" TEST_INPUT_DIR "/error.hpp";

    const char* args[] = { "--files-from", list, "--format", "json", "--output", json, "--summary", summary };

    ASSERT_EQ(brazier_lint::run_cli(args, output, errors), 1) << errors.str();

    EXPECT_TRUE(output.str().empty());
    EXPECT_TRUE(errors.str().empty());

    const auto result = read_text(json);

    EXPECT_NE(result.find("\"files_checked\": 2"), std::string::npos);
    EXPECT_NE(result.find("\"errors\": 1"), std::string::npos);

    EXPECT_NE(result.find("\"warnings\": 1"), std::string::npos);
    EXPECT_NE(result.find("with space.cpp"), std::string::npos);

    EXPECT_NE(read_text(summary).find("**Total** | **1** | **1**"), std::string::npos);
}

TEST(CliTest, EmitsEnglishGitHubAnnotations) {
    std::ostringstream output;
    std::ostringstream errors;

    const char* args[] = { "--files", TEST_INPUT_DIR "/error.hpp", TEST_INPUT_DIR "/warning.cpp", "--format", "github" };

    EXPECT_EQ(brazier_lint::run_cli(args, output, errors), 1);
    EXPECT_TRUE(output.str().starts_with("::error file="));

    EXPECT_NE(output.str().find("title=BL-PRAGMA::Start the header with #pragma once."), std::string::npos);
    EXPECT_NE(output.str().find("::warning file="), std::string::npos);

    EXPECT_NE(output.str().find("title=BL-LENGTH::Line length is "), std::string::npos);
}

TEST(CliTest, EmptyFileListSucceeds) {
    std::ostringstream output;
    std::ostringstream errors;

    const auto list = TEST_INPUT_DIR "/empty-list.txt";

    std::ofstream(list) << "\n";

    const char* args[] = { "--files-from", list, "--format", "json" };

    EXPECT_EQ(brazier_lint::run_cli(args, output, errors), 0);
    EXPECT_NE(output.str().find("\"files_checked\": 0"), std::string::npos);

    EXPECT_NE(output.str().find("\"diagnostics\": []"), std::string::npos);
}

TEST(CliTest, RejectsInvalidOutputAndInputModes) {
    std::ostringstream output;
    std::ostringstream errors;

    const char* bad[] = { "--file", TEST_INPUT_DIR "/warning.cpp", "--format", "csv" };
    const char* missing[] = { "--files-from", TEST_INPUT_DIR "/absent.txt" };

    const char* mixed[] = { "--all", "--files-from", "list.txt" };
    const char* repeated[] = { "--file", "x", "--output", "a", "--output", "b" };

    EXPECT_EQ(brazier_lint::run_cli(bad, output, errors), 2);
    EXPECT_EQ(brazier_lint::run_cli(missing, output, errors), 2);

    EXPECT_EQ(brazier_lint::run_cli(mixed, output, errors), 2);
    EXPECT_EQ(brazier_lint::run_cli(repeated, output, errors), 2);
}

TEST(CliTest, ProtectsInputsAndRejectsSharedDestinations) {
    std::ostringstream output;
    std::ostringstream errors;

    const auto path = TEST_INPUT_DIR "/warning.cpp";
    const auto original = read_text(path);

    const char* same[] = { "--file", path, "--output", TEST_INPUT_DIR "/./warning.cpp" };
    const char* shared[] = { "--file", path, "--output", "result.txt", "--summary", "./result.txt" };

    EXPECT_EQ(brazier_lint::run_cli(same, output, errors), 2);
    EXPECT_EQ(brazier_lint::run_cli(shared, output, errors), 2);

    EXPECT_EQ(read_text(path), original);
}

TEST(CliTest, ReportWriteFailureOverridesRuleError) {
    std::ostringstream output;
    std::ostringstream errors;

    const char* args[] = { "--file", TEST_INPUT_DIR "/error.hpp", "--summary", TEST_INPUT_DIR };

    EXPECT_EQ(brazier_lint::run_cli(args, output, errors), 2);
    EXPECT_NE(errors.str().find("Cannot open report"), std::string::npos);
}
