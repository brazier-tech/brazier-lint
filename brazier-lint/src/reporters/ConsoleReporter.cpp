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

    ConsoleReporter::ConsoleReporter(std::ostream& output) : output_(output) {}

    void ConsoleReporter::report(const Diagnostics& findings) {
        for (const auto& finding : findings) {
            const bool error = finding.severity == Severity::Error;

            if (error) {
                ++errors_;
            }
            else {
                ++warnings_;
            }

            output_ << finding.file.string() << ':' << finding.line << ':' << finding.column
                    << (error ? ": error [" : ": warning [") << finding.code << "] " << finding.message << '\n';
        }
    }

    int ConsoleReporter::finish(std::size_t checked) const {
        output_ << "Files checked: " << checked << ", errors: " << errors_ << ", warnings: " << warnings_ << '\n';

        return errors_ ? 1 : 0;
    }

}
