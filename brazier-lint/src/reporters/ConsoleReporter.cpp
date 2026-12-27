/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/reporters/ConsoleReporter.hpp"

#include <ostream>

namespace brazier_lint {

    void ConsoleReporter::write(const Report& report, std::ostream& output) const {
        for (const auto& file : report.files)
            for (const auto& issue : file.findings) {
                const auto level = issue.severity == Severity::Error ? "error" : "warning";

                output << report_path(file.path) << ':' << issue.line << ':' << issue.column << ": "
                       << level << " [" << issue.code << "] " << issue.message << '\n';
            }

        output << "Files checked: " << report.files.size() << ", errors: " << report.errors << ", warnings: " << report.warnings << '\n';
    }

}
