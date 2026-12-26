/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>

#include <sstream>
#include <string>

#include "brazier_lint/cli/Cli.hpp"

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
