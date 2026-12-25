/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace brazier_lint {

    /** @brief Impact of a single rule violation. */
    enum class Severity {
        /** @brief Advisory finding. */
        Warning,

        /** @brief Finding that prevents a successful check. */
        Error
    };

    /** @brief A finding with an owned message and one-based source coordinates. */
    struct Diagnostic {
        /** @brief Source file as supplied by the caller. */
        std::filesystem::path file;

        /** @brief Physical line number. */
        std::size_t line;

        /** @brief Visual column with expanded tabs. */
        std::size_t column;

        /** @brief Impact on the exit status. */
        Severity severity;

        /** @brief Stable identifier for tooling and tests. */
        std::string code;

        /** @brief Human-readable explanation. */
        std::string message;
    };

    /** @brief Findings in source order. */
    using Diagnostics = std::vector<Diagnostic>;

}
