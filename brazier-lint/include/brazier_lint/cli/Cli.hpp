/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <algorithm>
#include <fstream>
#include <iosfwd>
#include <ostream>
#include <set>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "brazier_lint/cli/Project.hpp"
#include "brazier_lint/core/Analyzer.hpp"
#include "brazier_lint/core/Version.hpp"
#include "brazier_lint/reporters/ConsoleReporter.hpp"
#include "brazier_lint/reporters/GitHubReporter.hpp"
#include "brazier_lint/reporters/JsonReporter.hpp"
#include "brazier_lint/reporters/MarkdownReporter.hpp"

namespace brazier_lint {

    /**
     * @brief Runs the command line interface.
     *
     * @param arguments Arguments excluding the executable name.
     * @param output Standard output stream.
     * @param errors Diagnostic stream.
     * @return Zero for success, one for rule errors or two for invalid input or read failures.
     */
    int run_cli(std::span<const char* const> arguments, std::ostream& output, std::ostream& errors);

}
