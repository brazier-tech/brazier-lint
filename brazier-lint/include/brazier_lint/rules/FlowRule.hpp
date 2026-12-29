/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include "brazier_lint/core/ClangResources.hpp"
#include "brazier_lint/core/Rule.hpp"
#include "brazier_lint/rules/FlowChecks.hpp"

namespace brazier_lint {

    /** @brief Checks statement layout using a Clang translation unit. */
    class FlowRule final : public Rule {
    private:
        /** @brief Arguments added to the default C++20 invocation. */
        std::vector<std::string> flags_;

    public:
        /**
         * @brief Configures parsing without reading any files.
         *
         * @param flags Additional include paths, definitions and compiler flags.
         */
        explicit FlowRule(std::vector<std::string> flags = {});

        /**
         * @brief Checks the main file and reports incomplete parses.
         *
         * @param source Source snapshot including original line endings.
         * @param findings Destination for rule results.
         */
        void check(const SourceContext& source, Diagnostics& findings) const override;
    };

}
