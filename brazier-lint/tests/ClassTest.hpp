/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <utility>

#include "brazier_lint/rules/FlowRule.hpp"

namespace class_tests {

    /**
     * @brief Analyzes an in-memory source for class layout.
     * @param text Source contents.
     * @param name Main file name.
     * @return Class layout and related spacing diagnostics.
     */
    brazier_lint::Diagnostics analyze(std::string text, const char* name = "Sample.cpp");

    /**
     * @brief Counts diagnostics for a single rule.
     * @param results Findings from one run.
     * @param code Diagnostic identifier.
     * @return Number of matches.
     */
    int hits(const brazier_lint::Diagnostics& results, std::string_view code);

}
