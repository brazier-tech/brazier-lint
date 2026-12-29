/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <filesystem>

namespace brazier_lint::platform {

    /**
     * @brief Locates the running executable independently of the working directory.
     *
     * @return The canonical executable path or an empty path if unavailable.
     */
    [[nodiscard]] std::filesystem::path executable_path();

}
