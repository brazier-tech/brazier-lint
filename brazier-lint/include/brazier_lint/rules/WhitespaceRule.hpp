/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include "brazier_lint/core/Rule.hpp"

namespace brazier_lint {

    /** @brief Checks line endings, visual width and whitespace. */
    class WhitespaceRule final : public Rule {
    public:
        /**
         * @brief Examines the source snapshot.
         *
         * @param source Complete input file.
         * @param findings Destination for rule diagnostics.
         */
        void check(const SourceContext& source, Diagnostics& findings) const override;
    };

}
