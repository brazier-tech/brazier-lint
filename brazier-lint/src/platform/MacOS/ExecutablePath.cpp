/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/platform/ExecutablePath.hpp"

#include <mach-o/dyld.h>

#include <vector>

namespace brazier_lint::platform {

    std::filesystem::path executable_path() {
        uint32_t size = 0;

        _NSGetExecutablePath(nullptr, &size);

        if (!size)
            return {};

        std::vector<char> buffer(size);

        if (_NSGetExecutablePath(buffer.data(), &size) != 0)
            return {};

        std::error_code error;

        return std::filesystem::canonical(buffer.data(), error);
    }

}
