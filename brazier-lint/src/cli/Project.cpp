/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/cli/Project.hpp"

#include <algorithm>
#include <memory>
#include <regex>
#include <set>
#include <stdexcept>
#include <string_view>

#include <clang-c/CXCompilationDatabase.h>

namespace brazier_lint {

    namespace fs = std::filesystem;

    static bool excluded(const fs::path& path) {
        const auto name = path.filename().string();

        if (name == "vendor" && path.parent_path().parent_path().filename() == "include")
            return false;

        return name.starts_with(".") || name.starts_with("cmake-build-") || name.starts_with("build-")
               || name == "out" || name == "build" || name == "CMakeFiles" || name == "vcpkg_installed"
               || name == "vendor" || name == "third_party" || name == "external" || name == "_deps" || name == "node_modules"
               || fs::exists(path / "CMakeCache.txt");
    }

    std::vector<fs::path> project_files(const fs::path& root) {
        std::vector<fs::path> files;

        for (fs::recursive_directory_iterator it(root), end; it != end; ++it) {
            const auto& path = it->path();

            if (it->is_symlink() || (it->is_directory() && excluded(path))) {
                it.disable_recursion_pending();

                continue;
            }

            if ((path.extension() == ".cpp" || path.extension() == ".hpp") && it->is_regular_file())
                files.push_back(path);
        }

        std::sort(files.begin(), files.end());

        return files;
    }

    static bool has_database(const fs::path& directory) {
        return fs::is_regular_file(directory / "compile_commands.json");
    }

    fs::path find_database(fs::path directory) {
        directory = fs::absolute(directory).lexically_normal();

        const auto start = directory;

        while (true) {
            if (has_database(directory))
                return directory;

            if (fs::exists(directory / "CMakeLists.txt") || fs::exists(directory / ".git") || directory == start) {
                fs::path best;

                for (const auto& base : { directory / "out/build", directory / "build", directory / "out", directory }) {
                    if (!fs::is_directory(base))
                        continue;

                    if (has_database(base))
                        return base;

                    for (const auto& item : fs::directory_iterator(base)) {
                        const auto& path = item.path();

                        if (base == directory && !path.filename().string().starts_with("cmake-build-"))
                            continue;

                        if (!item.is_directory() || !has_database(path))
                            continue;

                        const auto time = fs::last_write_time(path / "compile_commands.json");

                        if (best.empty() || time > fs::last_write_time(best / "compile_commands.json"))
                            best = path;
                    }
                }

                if (!best.empty() || fs::exists(directory / ".git"))
                    return best;
            }

            if (directory == directory.root_path())
                return {};

            directory = directory.parent_path();
        }
    }

    static std::string take_string(CXString value) {
        const auto* data = clang_getCString(value);
        std::string result(data ? data : "");

        clang_disposeString(value);

        return result;
    }

    static CompileFlags parse_flags(CXCompileCommand command, const fs::path& directory) {
        CompileFlags flags;
        const auto count = clang_CompileCommand_getNumArgs(command);

        for (unsigned i = 1; i < count; ++i) {
            const auto arg = take_string(clang_CompileCommand_getArg(command, i));

            if (arg == "-o" || arg == "-MF" || arg == "-MT" || arg == "-MQ" || arg == "-Xclang") {
                ++i;

                continue;
            }

            if (arg.starts_with("-std=") || arg.starts_with("/std:") || arg.starts_with("-std:")) {
                auto standard = arg.substr(5);

                if (standard == "c++latest")
                    standard = "c++23";

                flags.push_back("-std=" + standard);

                continue;
            }

            if (arg.starts_with("--target=") || arg.starts_with("-stdlib=") || arg == "-pthread" || arg == "-m32" || arg == "-m64") {
                flags.push_back(arg);

                continue;
            }

            static constexpr std::pair<std::string_view, std::string_view> OPTIONS[] = {
                { "-I", "-I" }, { "/I", "-I" }, { "-external:I", "-isystem" }, { "/external:I", "-isystem" },
                { "-isystem", "-isystem" }, { "-iquote", "-iquote" }, { "/FI", "-include" }, { "-include", "-include" },
                { "/D", "-D" }, { "-D", "-D" }, { "/U", "-U" }, { "-U", "-U" }, { "--sysroot=", "--sysroot" },
                { "-isysroot", "-isysroot" }, { "-resource-dir=", "-resource-dir" }
            };

            for (const auto& [prefix, option] : OPTIONS) {
                if (!arg.starts_with(prefix) || arg.starts_with("-include-pch"))
                    continue;

                auto value = arg.substr(prefix.size());

                if (value.empty() && i + 1 < count)
                    value = take_string(clang_CompileCommand_getArg(command, ++i));

                if (option != "-D" && option != "-U")
                    value = (directory / value).lexically_normal().string();

                flags.emplace_back(option);
                flags.push_back(std::move(value));

                break;
            }
        }

        return flags;
    }

    CompilationDatabase read_database(const fs::path& directory) {
        if (directory.empty())
            return {};

        if (!has_database(directory))
            throw std::runtime_error("Missing compile_commands.json in " + directory.string());

        CXCompilationDatabase_Error error;
        const auto raw = clang_CompilationDatabase_fromDirectory(directory.string().c_str(), &error);

        const std::unique_ptr<void, decltype(&clang_CompilationDatabase_dispose)> db(raw, clang_CompilationDatabase_dispose);

        if (!db || error != CXCompilationDatabase_NoError)
            throw std::runtime_error("Cannot load compile_commands.json in " + directory.string());

        const auto list = clang_CompilationDatabase_getAllCompileCommands(db.get());
        const std::unique_ptr<void, decltype(&clang_CompileCommands_dispose)> commands(list, clang_CompileCommands_dispose);

        CompilationDatabase database;

        for (unsigned i = 0; i < clang_CompileCommands_getSize(commands.get()); ++i) {
            const auto command = clang_CompileCommands_getCommand(commands.get(), i);
            const auto base = fs::absolute(directory / take_string(clang_CompileCommand_getDirectory(command)));

            const auto file = base / take_string(clang_CompileCommand_getFilename(command));

            database.try_emplace(file.lexically_normal(), parse_flags(command, base));
        }

        return database;
    }

    using IncludeDir = std::pair<std::string, std::string>;

    static std::vector<IncludeDir> include_dirs(const CompileFlags& flags) {
        std::vector<IncludeDir> result;

        for (std::size_t i = 0; i + 1 < flags.size(); ++i) {
            const auto& option = flags[i];

            if (option == "-I" || option == "-isystem" || option == "-iquote")
                result.emplace_back(option, flags[++i]);
            else if (option == "-D" || option == "-U" || option == "-include" || option == "-isysroot"
                     || option == "--sysroot" || option == "-resource-dir")
                ++i;
        }

        return result;
    }

    static CompileFlags source_includes(const CompilationDatabase& database, const fs::path& path, std::string_view bytes) {
        using SearchPath = std::vector<IncludeDir>;
        std::map<SearchPath, std::pair<bool, int>> candidates;
        std::set<IncludeDir> available;

        for (const auto& [source, flags] : database) {
            if (source.extension() != ".cpp")
                continue;

            const auto dirs = include_dirs(flags);
            const auto relative = source.parent_path().lexically_relative(path.parent_path());
            const int distance = static_cast<int>(std::distance(relative.begin(), relative.end()));
            const auto rank = std::pair{ source.stem() == path.stem(), -distance };

            auto [it, inserted] = candidates.try_emplace(dirs, rank);

            if (!inserted)
                it->second = std::max(it->second, rank);

            available.insert(dirs.begin(), dirs.end());
        }

        if (candidates.empty())
            return {};

        std::set<IncludeDir> required;
        static const std::regex directive(R"re((?:^|\n)[ \t]*#[ \t]*include[ \t]*(?:<([^>\r\n]+)>|"([^"\r\n]+)"))re");

        for (std::regex_iterator<std::string_view::const_iterator> it(bytes.begin(), bytes.end(), directive), end; it != end; ++it) {
            const bool quoted = (*it)[2].matched;
            const fs::path name = (*it)[quoted ? 2 : 1].str();
            std::error_code ec;

            if (name.has_root_path() || (quoted && fs::is_regular_file(path.parent_path() / name, ec)))
                continue;

            const IncludeDir* match = nullptr;

            for (const auto& dir : available) {
                if ((!quoted && dir.first == "-iquote") || !fs::is_regular_file(fs::path(dir.second) / name, ec))
                    continue;

                if (match) {
                    match = nullptr;
                    break;
                }

                match = &dir;
            }

            if (match)
                required.insert(*match);
        }

        const auto contains = [](const SearchPath& dirs, const IncludeDir& dir) {
            return std::find(dirs.begin(), dirs.end(), dir) != dirs.end();
        };

        const SearchPath* best = nullptr;
        std::pair<bool, int> score;

        for (const auto& [dirs, rank] : candidates) {
            if (!std::all_of(required.begin(), required.end(), [&](const auto& dir) { return contains(dirs, dir); }))
                continue;

            if (!best || rank > score) {
                best = &dirs;
                score = rank;
            }
        }

        if (!best) {
            required.clear();
            best = &candidates.begin()->first;
        }

        CompileFlags result;

        for (const auto& dir : *best) {
            const bool common = std::all_of(candidates.begin(), candidates.end(), [&](const auto& entry) {
                return contains(entry.first, dir);
            });

            if (common || required.contains(dir)) {
                result.push_back(dir.first);
                result.push_back(dir.second);
            }
        }

        return result;
    }

    CompileFlags file_flags(const CompilationDatabase& database, const fs::path& file, std::string_view bytes) {
        const auto path = fs::absolute(file).lexically_normal();
        const auto exact = database.find(path);

        if (exact != database.end())
            return exact->second;

        if (file.extension() == ".cpp")
            return source_includes(database, path, bytes);

        if (file.extension() != ".hpp")
            return {};

        const CompileFlags* best = nullptr;
        int score = -1;

        for (const auto& [source, flags] : database) {
            if (source.extension() != ".cpp")
                continue;

            const bool same_directory = source.parent_path() == path.parent_path();

            int rank = source.stem() == path.stem() ? 1000 : 0;

            if (same_directory)
                rank += 100;

            for (const auto& part : source.parent_path()) {
                const auto parent = path.parent_path();

                if (std::find(parent.begin(), parent.end(), part) != parent.end())
                    ++rank;
            }

            if (rank > score) {
                score = rank;
                best = &flags;
            }
        }

        return best ? *best : CompileFlags{};
    }

}
