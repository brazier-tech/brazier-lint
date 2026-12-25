/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/core/SourceContext.hpp"

#include <utility>

namespace brazier_lint {

    SourceContext::SourceContext(std::filesystem::path path, std::string bytes) : path_(std::move(path)), bytes_(std::move(bytes)) {
        std::size_t offset = bytes_.starts_with("\xEF\xBB\xBF") ? 3 : 0;

        while (offset < bytes_.size()) {
            starts_.push_back(offset);

            const auto end = bytes_.find('\n', offset);

            if (end == std::string::npos)
                break;

            offset = end + 1;
        }
    }

    const std::filesystem::path& SourceContext::path() const noexcept {
        return path_;
    }

    std::string_view SourceContext::bytes() const noexcept {
        return bytes_;
    }

    std::size_t SourceContext::lineCount() const noexcept {
        return starts_.size();
    }

    std::string_view SourceContext::line(std::size_t number) const {
        const auto start = starts_.at(number - 1);
        const auto end = number < starts_.size() ? starts_[number] : bytes_.size();

        auto text = bytes().substr(start, end - start);

        if (text.ends_with('\n')) {
            text.remove_suffix(1);

            if (text.ends_with('\r'))
                text.remove_suffix(1);
        }

        return text;
    }

    std::size_t SourceContext::visualWidth(std::string_view text) noexcept {
        std::size_t width = 0;

        for (const unsigned char byte : text)
            if (byte == '\t') {
                width += 4 - width % 4;
            }
            else if ((byte & 0xC0) != 0x80) {
                ++width;
            }

        return width;
    }

}
