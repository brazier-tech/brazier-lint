/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace brazier_lint {

    using CompileFlags = std::vector<std::string>;
    using CompilationDatabase = std::map<std::filesystem::path, CompileFlags>;

    /** @brief Collect project sources and headers in stable order. */
    std::vector<std::filesystem::path> project_files(const std::filesystem::path& root);

    /** @brief Locate a compilation database near the given directory. */
    std::filesystem::path find_database(std::filesystem::path directory);

    /** @brief Load compile commands and normalize paths relative to each command. */
    CompilationDatabase read_database(const std::filesystem::path& directory);

    /** @brief Resolve a source command or a related translation unit for a header. */
    CompileFlags file_flags(const CompilationDatabase& database, const std::filesystem::path& file);

}
