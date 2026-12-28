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
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "brazier_lint/core/Analyzer.hpp"
#include "brazier_lint/core/Version.hpp"
#include "brazier_lint/reporters/ConsoleReporter.hpp"
#include "brazier_lint/reporters/GitHubReporter.hpp"
#include "brazier_lint/reporters/JsonReporter.hpp"
#include "brazier_lint/reporters/MarkdownReporter.hpp"

namespace brazier_lint {

    namespace fs = std::filesystem;

    static constexpr std::string_view USAGE =
        "Usage: brazier-lint (--file PATH | --files PATH... | --all [ROOT] | --files-from LIST)\n"
        "                    [-p BUILD_DIR] [--format console|github|json] [--output FILE] [--summary FILE] [-- CLANG_FLAGS...]\n";

    struct Options {
        std::vector<fs::path> files;
        CompileFlags extra;

        fs::path directory;
        fs::path list;
        fs::path output;
        fs::path summary;

        std::string_view format;
    };

    static void read_list(Options& options) {
        std::ifstream input(options.list, std::ios::binary);

        if (!input)
            throw std::runtime_error("Cannot open file list: " + report_path(options.list));

        std::set<fs::path> seen;
        bool first = true;

        for (std::string line; std::getline(input, line);) {
            if (first && line.starts_with("\xEF\xBB\xBF"))
                line.erase(0, 3);

            first = false;

            if (line.ends_with('\r'))
                line.pop_back();

            if (line.find_first_not_of(" \t") == line.npos)
                continue;

            if (line.find('\0') != line.npos)
                throw std::invalid_argument("File lists must contain UTF-8 paths, one per line.");

            const fs::path path(std::u8string(line.begin(), line.end()));

            if (seen.insert(fs::absolute(path).lexically_normal()).second)
                options.files.push_back(path);
        }

        if (input.bad() || !input.eof())
            throw std::runtime_error("Cannot read file list: " + report_path(options.list));
    }

    static Options parse(std::span<const char* const> arguments) {
        Options options;
        std::string_view mode;

        for (auto it = arguments.begin(); it != arguments.end(); ++it) {
            const std::string_view arg = *it;

            if (arg == "--") {
                options.extra.assign(it + 1, arguments.end());

                break;
            }

            const auto value = [&](bool duplicate) -> const char* {
                if (duplicate || ++it == arguments.end() || !**it || std::string_view(*it).starts_with("-"))
                    throw std::invalid_argument("Expected one value for " + std::string(arg));

                return *it;
            };

            if (arg == "-p" || arg == "--build-dir") {
                options.directory = value(!options.directory.empty());
            }
            else if (arg == "--format") {
                options.format = value(!options.format.empty());
            }
            else if (arg == "--output") {
                options.output = value(!options.output.empty());
            }
            else if (arg == "--summary") {
                options.summary = value(!options.summary.empty());
            }
            else if (arg == "--file" || arg == "--files" || arg == "--all" || arg == "--files-from") {
                if (!mode.empty())
                    throw std::invalid_argument("Select exactly one input mode.");

                mode = arg;

                if (mode == "--files-from")
                    options.list = value(false);
            }
            else if (mode.empty() || mode == "--files-from" || arg.starts_with("-") || arg.empty()) {
                throw std::invalid_argument("Unsupported argument: " + std::string(arg));
            }
            else {
                options.files.emplace_back(arg);
            }
        }

        if (options.format.empty())
            options.format = "console";

        if (options.format != "console" && options.format != "github" && options.format != "json")
            throw std::invalid_argument("Unsupported report format: " + std::string(options.format));

        auto& files = options.files;

        if (mode == "--files-from") {
            read_list(options);
        }
        else if (mode == "--all" && files.size() <= 1) {
            const auto root = files.empty() ? fs::current_path() : files.front();

            if (options.directory.empty())
                options.directory = find_database(root);

            files = project_files(root);

            if (files.empty())
                throw std::invalid_argument("No .cpp or .hpp files found.");
        }
        else if (files.empty() || (mode != "--files" && (mode != "--file" || files.size() != 1))) {
            throw std::invalid_argument("Invalid number of arguments.");
        }

        if (options.directory.empty() && !files.empty())
            options.directory = find_database(fs::absolute(files.front()).parent_path());

        if (options.directory.filename() == "compile_commands.json")
            options.directory = fs::absolute(options.directory).parent_path();

        return options;
    }

    static bool same_file(const fs::path& left, const fs::path& right) {
        if (left.empty() || right.empty())
            return false;

        std::error_code error;

        return fs::weakly_canonical(fs::absolute(left)) == fs::weakly_canonical(fs::absolute(right)) || fs::equivalent(left, right, error);
    }

    static void validate(const Options& options) {
        if (same_file(options.output, options.summary))
            throw std::invalid_argument("Use different files for the report and summary.");

        for (const auto& dest : { options.output, options.summary }) {
            if (dest.empty())
                continue;

            const auto matches = [&](const fs::path& input) { return same_file(dest, input); };

            if (matches(options.list) || matches(options.directory / "compile_commands.json") || std::any_of(options.files.begin(), options.files.end(), matches))
                throw std::invalid_argument("Refusing to overwrite an input: " + report_path(dest));
        }
    }

    static void render(const Reporter& reporter, const Report& report, const fs::path& dest, std::ostream& output) {
        if (dest.empty()) {
            reporter.write(report, output);
            output.flush();

            if (!output)
                throw std::runtime_error("Cannot write to standard output.");

            return;
        }

        std::ofstream file(dest, std::ios::binary);

        if (!file)
            throw std::runtime_error("Cannot open report: " + report_path(dest));

        reporter.write(report, file);
        file.close();

        if (!file)
            throw std::runtime_error("Cannot write report: " + report_path(dest));
    }

    static int check(const Options& options, std::ostream& output, std::ostream& errors) {
        validate(options);

        const auto database = read_database(options.directory);
        Report report;

        for (const auto& path : options.files) {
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

            auto flags = file_flags(database, path, bytes);

            flags.insert(flags.end(), options.extra.begin(), options.extra.end());

            const Analyzer analyzer(std::move(flags));
            const SourceContext source(path, std::move(bytes));

            report.add(path, analyzer.analyze(source));
        }

        if (options.format == "json") {
            render(JsonReporter{}, report, options.output, output);
        }
        else if (options.format == "github") {
            render(GitHubReporter{}, report, options.output, output);
        }
        else {
            if (options.output.empty() && !options.directory.empty())
                output << "Compilation database: " << report_path(options.directory / "compile_commands.json") << '\n';

            render(ConsoleReporter{}, report, options.output, output);
        }

        if (!options.summary.empty())
            render(MarkdownReporter{}, report, options.summary, output);

        if (report.files.size() != options.files.size())
            return 2;

        return report.errors ? 1 : 0;
    }

    int run_cli(std::span<const char* const> arguments, std::ostream& output, std::ostream& errors) {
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
            output << USAGE << "  --help, --version  Print usage or version\n"
                   << "  --file, --files    Check one or more files\n"
                   << "  --all [ROOT]       Check project .cpp and .hpp files recursively\n"
                   << "  --files-from LIST  Read UTF-8 paths, one per line, relative to the working directory\n"
                   << "  -p, --build-dir    Select a compilation database directory or file\n"
                   << "  --format FORMAT    console (default), github or json\n"
                   << "  --output FILE      Write the main report to a file instead of stdout\n"
                   << "  --summary FILE     Also write a Markdown summary\n"
                   << "  -- FLAGS...        Append Clang flags to every command\n";

            return 0;
        }

        try {
            return check(parse(arguments), output, errors);
        }
        catch (const std::exception& exception) {
            errors << exception.what() << '\n' << USAGE;

            return 2;
        }
    }

}
