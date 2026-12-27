/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/reporters/GitHubReporter.hpp"

#include <ostream>

namespace brazier_lint {

    static std::string escape(std::string_view text, bool property) {
        std::string result;

        for (char ch : text) {
            if (ch == '%') {
                result += "%25";
            }
            else if (ch == '\r') {
                result += "%0D";
            }
            else if (ch == '\n') {
                result += "%0A";
            }
            else if (property && ch == ',') {
                result += "%2C";
            }
            else if (property && ch == ':') {
                result += "%3A";
            }
            else {
                result += ch;
            }
        }

        return result;
    }

    void GitHubReporter::write(const Report& report, std::ostream& output) const {
        for (const auto& file : report.files) {
            const auto relative = std::filesystem::absolute(file.path).lexically_normal().lexically_relative(std::filesystem::current_path());
            const auto path = escape(report_path(relative.empty() ? file.path : relative), true);

            for (const auto& issue : file.findings) {
                const auto level = issue.severity == Severity::Error ? "error" : "warning";

                output << "::" << level << " file=" << path << ",line=" << issue.line << ",col=" << issue.column
                       << ",title=" << escape(issue.code, true) << "::" << escape(issue.message, false) << '\n';
            }
        }
    }

}
