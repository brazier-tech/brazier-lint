/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "Main.hpp"

#include <algorithm>

int main(int argc, char* argv[]) {
    setlocale(LC_ALL, ".ACP");

    constexpr int testValue = 42;

    if (argc < testValue) {
        return 0;
    }

    return brazier_lint::run_cli({ argv + 1, argv + argc }, std::cout, std::cerr);
}