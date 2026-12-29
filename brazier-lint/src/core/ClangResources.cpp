/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/core/ClangResources.hpp"

namespace brazier_lint {

    std::string resource_flag() {
        const auto executable = platform::executable_path();

        const auto description = clang_getClangVersion();
        const auto* text = clang_getCString(description);

        const std::string version = text ? text : "";

        clang_disposeString(description);

        const auto first = version.find_first_of("0123456789");

        if (executable.empty() || first == std::string::npos)
            return {};

        const auto major = version.substr(first, version.find_first_not_of("0123456789", first) - first);
        const auto bin = executable.parent_path();

        for (const auto& root : { bin, bin.parent_path() }) {
            const auto directory = root / "lib" / "clang" / major;
            std::error_code error;

            if (!std::filesystem::is_regular_file(directory / "include" / "stddef.h", error))
                continue;

            const auto bytes = directory.generic_u8string();

            return "-resource-dir=" + std::string(bytes.begin(), bytes.end());
        }

        return {};
    }

}
