/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <algorithm>
#include <iosfwd>
#include <string_view>
#include <utility>

#include "brazier_lint/core/Diagnostic.hpp"

namespace brazier_lint {

    /** @brief Results for a single successfully analyzed file. */
    struct FileReport {
        /** @brief Input path, retained even for clean files. */
        std::filesystem::path path;

        /** @brief Ordered findings. */
        Diagnostics findings;

        /** @brief Blocking findings in this file. */
        std::size_t errors;
    };

    /** @brief Shared results for all output formats. */
    struct Report {
        /** @brief Successful checks in input order. */
        std::vector<FileReport> files;

        /** @brief Total blocking findings. */
        std::size_t errors{};

        /** @brief Total advisory findings. */
        std::size_t warnings{};

        /**
         * @brief Records one analyzed file and updates totals.
         * @param path Input path.
         * @param findings Diagnostics from the analyzer.
         */
        void add(const std::filesystem::path& path, Diagnostics findings);
    };

    /** @brief Renders an immutable report into a caller-owned stream. */
    class Reporter {
    public:
        /** @brief Releases a reporter through the shared interface. */
        virtual ~Reporter() = default;

        /**
         * @brief Renders one complete report.
         * @param report File results and totals.
         * @param output Destination stream.
         */
        virtual void write(const Report& report, std::ostream& output) const = 0;
    };

    /**
     * @brief Converts a path to UTF-8 with portable separators.
     * @param path Input path.
     * @return Display path.
     */
    std::string report_path(const std::filesystem::path& path);

}
