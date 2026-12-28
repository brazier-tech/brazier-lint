/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <algorithm>
#include <set>

#include "brazier_lint/rules/FormattingRule.hpp"

namespace brazier_lint {

    /** @brief Reviews the placement of non-template function definitions in headers. */
    class HeaderRule {
    private:
        /** @brief Body offsets already diagnosed during this translation unit's traversal. */
        std::set<unsigned> reported_;

    public:
        /**
         * @brief Examines a declaration without changing its formatting diagnostics.
         * @param node Main-file cursor from the shared traversal.
         * @param source Current header snapshot.
         * @param tokens Main-file tokens without comments.
         * @param findings Destination for placement warnings.
         */
        void check(CXCursor node, const SourceContext& source, const std::vector<Token>& tokens, Diagnostics& findings);
    };

}
