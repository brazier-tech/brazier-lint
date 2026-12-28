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
#include <cctype>
#include <memory>
#include <set>
#include <utility>

#include "brazier_lint/rules/ClassRule.hpp"
#include "brazier_lint/rules/DocumentationRule.hpp"
#include "brazier_lint/rules/FormattingRule.hpp"
#include "brazier_lint/rules/HeaderRule.hpp"
#include "brazier_lint/rules/IncludeRule.hpp"
#include "brazier_lint/rules/NamingRule.hpp"
#include "brazier_lint/rules/FlowRule.hpp"

namespace brazier_lint {

    /** @brief Checks sharing one traversal of the current translation unit. */
    struct FlowChecks {
        /** @brief Doxygen blocks and declaration matching. */
        DocumentationRule documentation;

        /** @brief Placement of definitions in headers. */
        HeaderRule header;

        /** @brief Direct inclusion directives. */
        IncludeRule includes;

        /** @brief Naming conventions for declarations. */
        NamingRule naming;

        /** @brief Token and AST layout. */
        FormattingRule formatting;
    };

}
