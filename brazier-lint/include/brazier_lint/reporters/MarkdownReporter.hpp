/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <ostream>

#include "Reporter.hpp"

namespace brazier_lint {

    /** @brief Writes a Markdown table including clean files. */
    class MarkdownReporter final : public Reporter {
    public:
        /**
         * @brief Renders a Markdown table including clean files.
         * @param report File results and totals.
         * @param output Destination stream.
         */
        void write(const Report& report, std::ostream& output) const override;
    };

}
