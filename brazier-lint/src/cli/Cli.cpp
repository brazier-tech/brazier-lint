/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/cli/Cli.hpp"

#include "brazier_lint/cli/Project.hpp"

#include <algorithm>
#include <fstream>
#include <ostream>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "brazier_lint/core/Analyzer.hpp"
#include "brazier_lint/core/Version.hpp"
#include "brazier_lint/reporters/ConsoleReporter.hpp"

namespace brazier_lint {

    namespace fs = std::filesystem;

    static int check(std::span<const fs::path> files, fs::path directory, const CompileFlags& extra, std::ostream& output, std::ostream& errors) {
        if (files.empty()) {
            errors << "No .cpp or .hpp files found.\n";

            return 2;
        }

        if (directory.empty())
            directory = find_database(fs::absolute(files.front()).parent_path());

        if (directory.filename() == "compile_commands.json")
            directory = directory.parent_path().empty() ? "." : directory.parent_path();

        const auto database = read_database(directory);

        if (!directory.empty())
            output << "Compilation database: " << (directory / "compile_commands.json").string() << '\n';

        ConsoleReporter reporter(output);

        std::size_t checked = 0;

        for (const auto& path : files) {
            std::error_code status;

            if (!std::filesystem::is_regular_file(path, status)) {
                errors << "Cannot read file: " << path << '\n';

                continue;
            }

            std::ifstream input(path, std::ios::binary);

            std::string bytes;
            char buffer[8192];

            while (input.read(buffer, sizeof(buffer)))
                bytes.append(buffer, static_cast<std::size_t>(input.gcount()));

            bytes.append(buffer, static_cast<std::size_t>(input.gcount()));

            if (input.bad() || !input.eof()) {
                errors << "Cannot read file: " << path << '\n';

                continue;
            }

            auto flags = file_flags(database, path);

            flags.insert(flags.end(), extra.begin(), extra.end());

            const Analyzer analyzer(std::move(flags));
            const SourceContext source(path, std::move(bytes));

            reporter.report(analyzer.analyze(source));
            ++checked;
        }

        const int result = reporter.finish(checked);

        return checked == files.size() ? result : 2;
    }

    static int scan(std::span<const char* const> arguments, std::ostream& output, std::ostream& errors) {
        const auto delimiter = std::find_if(arguments.begin(), arguments.end(), [](std::string_view item) { return item == "--"; });
        CompileFlags extra;

        if (delimiter != arguments.end())
            extra.assign(delimiter + 1, arguments.end());

        std::vector<fs::path> files;
        fs::path directory;

        std::string_view mode;

        for (auto it = arguments.begin(); it != delimiter; ++it) {
            const std::string_view arg = *it;

            if (arg == "-p" || arg == "--build-dir") {
                if (!directory.empty() || ++it == delimiter)
                    throw std::invalid_argument("Expected one build directory after -p");

                directory = *it;
            }
            else if (mode.empty() && (arg == "--file" || arg == "--files" || arg == "--all")) {
                mode = arg;
            }
            else if (mode.empty() || arg.starts_with("-")) {
                throw std::invalid_argument("Unsupported argument: " + std::string(arg));
            }
            else {
                files.emplace_back(arg);
            }
        }

        if (mode == "--all" && files.size() <= 1) {
            const auto root = files.empty() ? fs::current_path() : files.front();

            if (directory.empty())
                directory = find_database(root);

            files = project_files(root);
        }
        else if (mode.empty() || files.empty() || (mode != "--files" && files.size() != 1)) {
            throw std::invalid_argument("Invalid number of arguments");
        }

        return check(files, directory, extra, output, errors);
    }

    int run_cli(std::span<const char* const> arguments, std::ostream& output, std::ostream& errors) {
        constexpr std::string_view USAGE = "Usage: brazier-lint (--file PATH | --files PATH... | --all [ROOT]) [-p BUILD_DIR] [-- CLANG_FLAGS...]\n";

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
            << "  --all      Recursively check project .cpp and .hpp files\n  -p         Select a compile_commands.json directory or file\n"
            << "Checks: file layout, license, names, flow, functions, lambdas and formatting. Pass -I, -D or -std after --.\n";

            return 0;
        }

        try {
            return scan(arguments, output, errors);
        }
        catch (const std::exception& exception) {
            errors << exception.what() << '\n' << USAGE;

            return 2;
        }
    }

}
