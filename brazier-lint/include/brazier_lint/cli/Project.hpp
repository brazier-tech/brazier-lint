/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <clang-c/CXCompilationDatabase.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <memory>
#include <regex>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace brazier_lint {

    using CompileFlags = std::vector<std::string>;
    using CompilationDatabase = std::map<std::filesystem::path, CompileFlags>;

    /**
     * @brief Collect project sources and headers in stable order.
     *
     * @param root Project directory to scan.
     * @return Sorted source and header paths.
     * @throws std::filesystem::filesystem_error If traversal fails.
     */
    std::vector<std::filesystem::path> project_files(const std::filesystem::path& root);

    /**
     * @brief Locate a compilation database near the given directory.
     *
     * @param directory Starting directory for discovery.
     * @return Directory containing the database, or an empty path if none was found.
     * @throws std::filesystem::filesystem_error If a directory cannot be inspected.
     */
    std::filesystem::path find_database(std::filesystem::path directory);

    /**
     * @brief Load compile commands and normalize paths relative to each command.
     *
     * @param directory Directory containing compile_commands.json.
     * @return Normalized compiler flags keyed by source file.
     * @throws std::runtime_error If the specified database is missing or invalid.
     */
    CompilationDatabase read_database(const std::filesystem::path& directory);

    /**
     * @brief Resolve a source command or a related translation unit for a header.
     *
     * @param database Commands indexed by absolute source path.
     * @param file Source or header to analyze.
     * @param bytes Source text for resolving includes in unlisted translation units.
     * @return Matching flags, or an empty list when no command applies.
     */
    CompileFlags file_flags(const CompilationDatabase& database, const std::filesystem::path& file, std::string_view bytes = {});

}
