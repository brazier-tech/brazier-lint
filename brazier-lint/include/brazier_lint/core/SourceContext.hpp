/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace brazier_lint {

    /** @brief Immutable snapshot of a UTF-8 source file. */
    class SourceContext {
    private:
        /** @brief Logical path used for diagnostics. */
        std::filesystem::path path_;

        /** @brief Original bytes including any UTF-8 BOM. */
        std::string bytes_;

        /** @brief Byte offset of each physical line, excluding the BOM. */
        std::vector<std::size_t> starts_;

    public:
        /**
         * @brief Indexes a source snapshot without modifying its bytes.
         *
         * @param path Source file name.
         * @param bytes Contents read in binary mode.
         */
        SourceContext(std::filesystem::path path, std::string bytes);

        /**
         * @brief Returns the input path.
         *
         * @return Path of this snapshot.
         */
        [[nodiscard]] const std::filesystem::path& path() const noexcept;

        /**
         * @brief Provides the unmodified source for parsers.
         *
         * @return All original bytes.
         */
        [[nodiscard]] std::string_view bytes() const noexcept;

        /**
         * @brief Counts physical lines without a synthetic line at EOF.
         *
         * @return Number of indexed lines.
         */
        [[nodiscard]] std::size_t line_count() const noexcept;

        /**
         * @brief Retrieves a line without its LF or CRLF terminator.
         *
         * @param number One-based line number.
         * @return View valid for the lifetime of this snapshot.
         * @throws std::out_of_range If the line is not present.
         */
        [[nodiscard]] std::string_view line(std::size_t number) const;

        /**
         * @brief Measures a UTF-8 prefix with four-column tab stops.
         *
         * @param text Single-line text.
         * @return Number of columns occupied by the prefix.
         */
        [[nodiscard]] static std::size_t visual_width(std::string_view text) noexcept;
    };

}
