/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/reporters/JsonReporter.hpp"

#include <ostream>

#include "brazier_lint/core/Version.hpp"

namespace brazier_lint {

    static std::string quote(std::string_view text) {
        constexpr std::string_view HEX = "0123456789abcdef";
        std::string result = "\"";

        for (const unsigned char ch : text) {
            if (ch < 32) {
                result += "\\u00";
                result += HEX[ch >> 4];

                result += HEX[ch & 15];
            }
            else {
                if (ch == '"' || ch == '\\')
                    result += '\\';

                result += static_cast<char>(ch);
            }
        }

        return result + '"';
    }

    void JsonReporter::write(const Report& report, std::ostream& output) const {
        output << "{\n  \"version\": " << quote(version()) << ",\n  \"files_checked\": " << report.files.size()
               << ",\n  \"errors\": " << report.errors << ",\n  \"warnings\": " << report.warnings << ",\n  \"diagnostics\": [";

        bool first = true;

        for (const auto& file : report.files) {
            const auto path = quote(report_path(file.path));

            for (const auto& issue : file.findings) {
                const auto level = issue.severity == Severity::Error ? "error" : "warning";

                output << (first ? "\n" : ",\n") << "    {\"file\": " << path << ", \"line\": " << issue.line
                       << ", \"column\": " << issue.column << ", \"severity\": \"" << level << "\", \"code\": "
                       << quote(issue.code) << ", \"message\": " << quote(issue.message) << '}';

                first = false;
            }
        }

        output << (first ? "" : "\n  ") << "]\n}\n";
    }

}
