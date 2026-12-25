/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <iosfwd>

#include "brazier_lint/core/Diagnostic.hpp"

namespace brazier_lint {

    /** @brief Prints compiler-style diagnostics and a summary for a single run. */
    class ConsoleReporter {
    private:
        /** @brief Destination supplied by the caller. */
        std::ostream& output_;

        /** @brief Number of blocking findings. */
        std::size_t errors_ = 0;

        /** @brief Number of advisory findings. */
        std::size_t warnings_ = 0;

    public:
        /**
         * @brief Starts a report.
         *
         * @param output Destination for diagnostics.
         */
        explicit ConsoleReporter(std::ostream& output);

        /**
         * @brief Prints the findings for one file.
         *
         * @param findings Ordered rule results.
         */
        void report(const Diagnostics& findings);

        /**
         * @brief Prints totals and indicates whether any checks failed.
         *
         * @param checked Number of files successfully read.
         * @return One for blocking findings or zero otherwise.
         */
        [[nodiscard]] int finish(std::size_t checked) const;
    };

}
