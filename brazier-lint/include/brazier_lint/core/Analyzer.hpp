/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "Rule.hpp"
#include "brazier_lint/rules/FlowRule.hpp"
#include "brazier_lint/rules/PreambleRule.hpp"
#include "brazier_lint/rules/WhitespaceRule.hpp"

namespace brazier_lint {

    /** @brief Coordinates checks and orders findings for one file at a time. */
    class Analyzer {
    private:
        /** @brief Checks installed in this analyzer. */
        std::vector<std::unique_ptr<Rule>> rules_;

    public:
        /** @brief Installs the built-in checks. */
        Analyzer();

        /**
         * @brief Installs checks with custom Clang arguments.
         *
         * @param flags Compiler arguments, excluding input paths.
         */
        explicit Analyzer(std::vector<std::string> flags);

        /**
         * @brief Registers an additional check.
         *
         * @param rule Owned rule instance.
         * @throws std::invalid_argument If the pointer is null.
         */
        void add_rule(std::unique_ptr<Rule> rule);

        /**
         * @brief Runs the checks on the complete source snapshot.
         *
         * @param source Source file under review.
         * @return Findings sorted by position and rule identifier.
         */
        [[nodiscard]] Diagnostics analyze(const SourceContext& source) const;
    };

}
