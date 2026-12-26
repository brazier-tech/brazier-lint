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
#include <vector>

#include "brazier_lint/core/Rule.hpp"

namespace brazier_lint {

    /** @brief Checks access sections and member layout in one class or struct at a time. */
    class ClassRule {
    public:
        /**
         * @brief Examines direct members of a main-file record definition.
         * @param node Cursor from the shared traversal.
         * @param source Current source snapshot.
         * @param findings Destination for class layout diagnostics.
         */
        static void check(CXCursor node, const SourceContext& source, Diagnostics& findings);
    };

}
