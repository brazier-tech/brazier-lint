/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <string_view>

namespace brazier_lint {

    /**
     * @brief Gets the version configured by CMake.
     *
     * @return The version string for this build.
     */
    [[nodiscard]] std::string_view version() noexcept;

}
