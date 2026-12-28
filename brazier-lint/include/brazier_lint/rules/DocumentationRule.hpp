/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <algorithm>
#include <map>
#include <regex>
#include <set>

#include "brazier_lint/rules/FormattingRule.hpp"

namespace brazier_lint {

    /** @brief Matches Doxygen blocks to main-file declarations in a header. */
    class DocumentationRule {
    private:
        /** @brief Documentation indexed by starting byte, excluding the license. */
        std::map<unsigned, Token> comments_;

    public:
        /**
         * @brief Records a documentation token and joins consecutive line comments.
         * @param token Documentation token.
         * @param source Current header.
         */
        void collect(Token token, const SourceContext& source);

        /**
         * @brief Checks a declaration and consumes its documentation.
         * @param node Main-file cursor.
         * @param source Current header.
         * @param findings Destination for diagnostics.
         */
        void check(CXCursor node, const SourceContext& source, Diagnostics& findings);

        /**
         * @brief Checks unassociated documentation for general formatting violations.
         * @param source Current header.
         * @param findings Destination for diagnostics.
         */
        void finish(const SourceContext& source, Diagnostics& findings) const;
    };

}
