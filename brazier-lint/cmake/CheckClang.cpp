/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <clang-c/Index.h>

#include <cstdio>

int main() {
    const auto version = clang_getClangVersion();
    const auto* text = clang_getCString(version);

    if (text)
        std::puts(text);

    clang_disposeString(version);

    return 0;
}
