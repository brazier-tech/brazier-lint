/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "brazier_lint/core/Analyzer.hpp"

#include <algorithm>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "brazier_lint/rules/FlowRule.hpp"
#include "brazier_lint/rules/PreambleRule.hpp"
#include "brazier_lint/rules/WhitespaceRule.hpp"

namespace brazier_lint {

    Analyzer::Analyzer() : Analyzer(std::vector<std::string>{}) {}

    Analyzer::Analyzer(std::vector<std::string> flags) {
        addRule(std::make_unique<FlowRule>(std::move(flags)));

        addRule(std::make_unique<WhitespaceRule>());
        addRule(std::make_unique<PreambleRule>());
    }

    void Analyzer::addRule(std::unique_ptr<Rule> rule) {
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
