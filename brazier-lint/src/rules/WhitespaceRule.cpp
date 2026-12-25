/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/rules/WhitespaceRule.hpp"

namespace brazier_lint {

    void WhitespaceRule::check(const SourceContext& source, Diagnostics& findings) const {
        constexpr std::size_t LINE_LIMIT = 150;
        std::size_t blank_count = 0;

        for (std::size_t number = 1; number <= source.lineCount(); ++number) {
            const auto text = source.line(number);
            const auto width = SourceContext::visualWidth(text);

            if (width > LINE_LIMIT) {
                const auto message = "Длина строки " + std::to_string(width) + " колонок при рекомендуемом максимуме 150.";

                findings.push_back({ source.path(), number, 151, Severity::Warning, "BL-LENGTH", message });
            }

            const auto last = text.find_last_not_of(" \t");
            const auto length = last == std::string_view::npos ? 0 : last + 1;

            if (length < text.size()) {
                const auto column = SourceContext::visualWidth(text.substr(0, length)) + 1;

                findings.push_back({ source.path(), number, column, Severity::Error, "BL-TRAILING", "Удалите пробелы и табы в конце строки." });
            }

            blank_count = length == 0 ? blank_count + 1 : 0;

            if (blank_count == 2)
                findings.push_back({ source.path(), number, 1, Severity::Error, "BL-BLANK", "Оставьте не более одной пустой строки подряд." });
        }

        if (!source.bytes().ends_with('\n') || blank_count > 0) {
            const auto number = source.lineCount() == 0 ? 1 : source.lineCount();
            const auto column = source.lineCount() == 0 ? 1 : SourceContext::visualWidth(source.line(number)) + 1;

            findings.push_back({ source.path(), number, column, Severity::Error, "BL-EOF", "В конце файла нужен один LF или CRLF." });
        }
    }

}
