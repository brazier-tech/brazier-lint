/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include "Diagnostic.hpp"
#include "SourceContext.hpp"

namespace brazier_lint {

    /** @brief Stateless check applied to an entire source snapshot. */
    class Rule {
    public:
        /** @brief Releases the rule through its base interface. */
        virtual ~Rule() = default;

        /**
         * @brief Appends findings without modifying the input.
         *
         * @param source Snapshot under analysis.
         * @param findings Destination for rule diagnostics.
         */
        virtual void check(const SourceContext& source, Diagnostics& findings) const = 0;
    };

}
