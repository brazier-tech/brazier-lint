/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/core/Analyzer.hpp"

namespace brazier_lint {

    Analyzer::Analyzer() : Analyzer(std::vector<std::string>{}) {}

    Analyzer::Analyzer(std::vector<std::string> flags) {
        add_rule(std::make_unique<FlowRule>(std::move(flags)));

        add_rule(std::make_unique<WhitespaceRule>());
        add_rule(std::make_unique<PreambleRule>());
    }

    void Analyzer::add_rule(std::unique_ptr<Rule> rule) {
        if (!rule)
            throw std::invalid_argument("A rule cannot be null");

        rules_.push_back(std::move(rule));
    }

    Diagnostics Analyzer::analyze(const SourceContext& source) const {
        Diagnostics findings;

        for (const auto& rule : rules_)
            rule->check(source, findings);

        std::stable_sort(findings.begin(), findings.end(), [](const Diagnostic& left, const Diagnostic& right) {
            return std::tie(left.line, left.column, left.code) < std::tie(right.line, right.column, right.code);
        });

        return findings;
    }

}
