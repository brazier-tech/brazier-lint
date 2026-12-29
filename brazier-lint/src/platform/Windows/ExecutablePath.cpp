/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/platform/ExecutablePath.hpp"

#include <windows.h>

namespace brazier_lint::platform {

    std::filesystem::path executable_path() {
        std::wstring buffer(32768, L'\0');
        const auto length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));

        if (!length || length >= buffer.size())
            return {};

        buffer.resize(length);

        std::error_code error;

        return std::filesystem::canonical(buffer, error);
    }

}
