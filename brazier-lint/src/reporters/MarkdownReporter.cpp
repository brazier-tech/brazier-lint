/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/reporters/MarkdownReporter.hpp"

#include <ostream>

namespace brazier_lint {

    static std::string cell(std::string_view path) {
        std::string result;

        for (char ch : path) {
            if (ch == '\n' || ch == '\r') {
                result += ' ';
            }
            else if (std::string_view("\\|*_[]<>!&~\x60").find(ch) != std::string_view::npos) {
                result += "&#" + std::to_string(static_cast<unsigned char>(ch)) + ";";
            }
            else {
                result += ch;
            }
        }

        return result;
    }

    void MarkdownReporter::write(const Report& report, std::ostream& output) const {
        output << "## BrazierLint Report\n\n| File | Errors | Warnings |\n| --- | ---: | ---: |\n";

        for (const auto& file : report.files)
            output << "| " << cell(report_path(file.path)) << " | " << file.errors << " | " << file.findings.size() - file.errors << " |\n";

        output << "| **Total** | **" << report.errors << "** | **" << report.warnings << "** |\n\n"
               << "Files checked: " << report.files.size() << '\n';
    }

}
