/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/reporters/Reporter.hpp"

#include <algorithm>
#include <utility>

namespace brazier_lint {

    void Report::add(const std::filesystem::path& path, Diagnostics findings) {
        const auto count = std::count_if(findings.begin(), findings.end(), [](const auto& issue) { return issue.severity == Severity::Error; });
        const auto blocking = static_cast<std::size_t>(count);

        errors += blocking;
        warnings += findings.size() - blocking;

        files.push_back({ path, std::move(findings), blocking });
    }

    std::string report_path(const std::filesystem::path& path) {
        const auto bytes = path.generic_u8string();

        return { reinterpret_cast<const char*>(bytes.data()), bytes.size() };
    }

}
