/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/cli/Cli.hpp"

#include <algorithm>
#include <fstream>
#include <ostream>
#include <string_view>
#include <utility>

#include "brazier_lint/core/Analyzer.hpp"
#include "brazier_lint/core/Version.hpp"
#include "brazier_lint/reporters/ConsoleReporter.hpp"

namespace brazier_lint {

    static int check_files(std::span<const char* const> files, std::ostream& output, std::ostream& errors) {
        const auto delimiter = std::find_if(files.begin(), files.end(), [](std::string_view item) { return item == "--"; });
        std::vector<std::string> flags;

        if (delimiter != files.end()) {
            flags.assign(delimiter + 1, files.end());
            files = files.first(delimiter - files.begin());
        }

        if (files.empty())
            return 2;

        const Analyzer analyzer(std::move(flags));
        ConsoleReporter reporter(output);

        std::size_t checked = 0;

        for (const auto file : files) {
            const std::filesystem::path path(file);
            std::error_code status;

            if (!std::filesystem::is_regular_file(path, status)) {
                errors << "Cannot read file: " << file << '\n';

                continue;
            }

            std::ifstream input(path, std::ios::binary);

            std::string bytes;
            char buffer[8192];

            while (input.read(buffer, sizeof(buffer)))
                bytes.append(buffer, static_cast<std::size_t>(input.gcount()));

            bytes.append(buffer, static_cast<std::size_t>(input.gcount()));

            if (input.bad() || !input.eof()) {
                errors << "Cannot read file: " << file << '\n';

                continue;
            }

            const SourceContext source(path, std::move(bytes));

            reporter.report(analyzer.analyze(source));
            ++checked;
        }

        const int result = reporter.finish(checked);

        return checked == files.size() ? result : 2;
    }

    int run_cli(std::span<const char* const> arguments, std::ostream& output, std::ostream& errors) {
        constexpr std::string_view USAGE = "Usage: brazier-lint --help | --version | --file PATH | --files PATH... [-- CLANG_FLAGS...]\n";

        if (arguments.empty()) {
            errors << USAGE;

            return 2;
        }

        const std::string_view option = arguments.front();

        if (option == "--version" && arguments.size() == 1) {
            output << "BrazierLint " << version() << '\n';

            return 0;
        }

        if (option == "--help" && arguments.size() == 1) {
            output << USAGE << "  --help     Show this help message\n  --version  Print the build version\n"
                   << "  --file     Check one source file\n  --files    Check multiple source files\n"
                   << "Checks: file layout, license, names and control flow. Pass -I, -D or -std after --.\n";

            return 0;
        }

        const bool single = arguments.size() == 2 || (arguments.size() > 2 && std::string_view(arguments[2]) == "--");

        if ((option == "--file" && single) || (option == "--files" && arguments.size() >= 2))
            return check_files(arguments.subspan(1), output, errors);

        if (option == "--file" || option == "--files" || option == "--version" || option == "--help") {
            errors << "Invalid number of arguments for " << option << '\n' << USAGE;

            return 2;
        }

        errors << "Unsupported argument: " << option << '\n' << USAGE;

        return 2;
    }

}
