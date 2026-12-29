/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <clang-c/Index.h>

#include <string>

#include "brazier_lint/platform/ExecutablePath.hpp"

namespace brazier_lint {

    /**
     * @brief Locates the builtin headers bundled with the running version of Clang.
     *
     * @return The resource directory argument or an empty string to use Clang defaults.
     */
    [[nodiscard]] std::string resource_flag();

}
