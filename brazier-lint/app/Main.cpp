/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/cli/Cli.hpp"

#include <iostream>

int main(int argc, char* argv[]) {
    setlocale(LC_ALL, ".ACP");

    return brazier_lint::run_cli({ argv + 1, argv + argc }, std::cout, std::cerr);
}
