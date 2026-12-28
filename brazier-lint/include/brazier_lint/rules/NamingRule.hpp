/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <clang-c/Index.h>

#include <algorithm>
#include <set>
#include <string_view>

#include "brazier_lint/core/Rule.hpp"

namespace brazier_lint {

    /** @brief Checks declarations in the main file during the shared AST traversal. */
    class NamingRule {
    private:
        /** @brief Source snapshot used for spelling and visual columns. */
        const SourceContext& source_;

        /** @brief Destination shared by all checks in this translation unit. */
        Diagnostics& findings_;

        /** @brief Byte offsets already reported for redeclarations exposed twice by Clang. */
        std::set<unsigned> reported_;

        /** @brief Whether an explicit class declaration or implementation was found. */
        bool checked_filename_ = false;

    public:
        /**
         * @brief Starts a naming pass.
         *
         * @param source Current source snapshot.
         * @param findings Destination for errors.
         */
        NamingRule(const SourceContext& source, Diagnostics& findings);

        /**
         * @brief Examines a declaration or macro in the main file.
         *
         * @param node Cursor owned by the active translation unit.
         */
        void check(CXCursor node);
    };

}
