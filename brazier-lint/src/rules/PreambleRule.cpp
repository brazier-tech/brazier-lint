/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/rules/PreambleRule.hpp"

#include <array>
#include <regex>

namespace brazier_lint {

    static std::string_view trim(std::string_view text) {
        const auto start = text.find_first_not_of(" \t");

        if (start == std::string_view::npos)
            return {};

        return text.substr(start, text.find_last_not_of(" \t") - start + 1);
    }

    static constexpr std::array<std::string_view, 7> LICENSE = {
        "/**",
        " * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.",
        " * SPDX-License-Identifier: LGPL-3.0-or-later",
        " *",
        " * This source code is licensed under the LGPL license found in the",
        " * LICENSE file in the root directory of this source tree.",
        " */"
    };

    static std::size_t check_license(const SourceContext& source, Diagnostics& findings) {
        for (std::size_t i = 0; i < LICENSE.size(); ++i) {
            if (i < source.lineCount() && source.line(i + 1) == LICENSE[i])
                continue;

            const auto message = "Лицензионный блок не совпадает с образцом. Ожидается: " + std::string(LICENSE[i]);

            findings.push_back({ source.path(), i + 1, 1, Severity::Error, "BL-LICENSE", message });

            return 0;
        }

        return LICENSE.size();
    }

    void PreambleRule::check(const SourceContext& source, Diagnostics& findings) const {
        const auto extension = source.path().extension();

        if (extension != ".cpp" && extension != ".hpp") {
            findings.push_back({ source.path(), 1, 1, Severity::Error, "BL-EXT", "Ожидается расширение .cpp или .hpp." });

            return;
        }

        const auto end = check_license(source, findings);

        const auto blank_after = [&](std::size_t number) {
            return number < source.lineCount() && trim(source.line(number + 1)).empty();
        };

        if (end && end < source.lineCount() && !blank_after(end))
            findings.push_back({ source.path(), end + 1, 1, Severity::Error, "BL-LICENSE-GAP", "После лицензии нужна пустая строка." });

        if (extension != ".hpp")
            return;

        static const std::regex pragma(R"(#[ \t]*pragma[ \t]+once[ \t]*(?://.*|/\*.*\*/[ \t]*)?)");

        bool in_comment = false;

        for (auto number = end + 1; number <= source.lineCount(); ++number) {
            const auto text = trim(source.line(number));

            if (in_comment || text.starts_with("/*")) {
                in_comment = text.find("*/") == text.npos;

                continue;
            }

            if (text.empty() || text.starts_with("//"))
                continue;

            if (std::regex_match(text.begin(), text.end(), pragma)) {
                if (number < source.lineCount() && !blank_after(number))
                    findings.push_back({ source.path(), number + 1, 1, Severity::Error, "BL-PRAGMA-GAP", "После #pragma once нужна пустая строка." });

                return;
            }

            break;
        }

        findings.push_back({ source.path(), 1, 1, Severity::Error, "BL-PRAGMA", "В начале заголовочного файла нужен #pragma once." });
    }

}
