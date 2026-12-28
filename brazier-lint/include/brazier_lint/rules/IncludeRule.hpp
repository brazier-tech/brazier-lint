/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <algorithm>
#include <span>
#include <string_view>

#include "brazier_lint/rules/FormattingRule.hpp"

namespace brazier_lint {

    /** @brief Tracks active includes during the shared AST walk. */
    class IncludeRule {
    private:
        /** @brief Direct inclusion directives in source order. */
        std::vector<CXCursor> directives_;

    public:
        /**
         * @brief Records a direct inclusion directive in the main file.
         * @param node Main-file cursor.
         */
        void collect(CXCursor node);

        /**
         * @brief Checks project ownership, layout and duplicate includes.
         * @param unit Live translation unit for the current snapshot.
         * @param source Source file under review.
         * @param tokens Main-file tokens without comments.
         * @param out Destination for diagnostics.
         * @param valid Whether parsing completed without compiler errors.
         */
        void check(CXTranslationUnit unit, const SourceContext& source, std::span<const Token> tokens, Diagnostics& out, bool valid = true) const;
    };

}
