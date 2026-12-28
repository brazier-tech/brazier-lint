/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <clang-c/Index.h>

#include <algorithm>
#include <map>
#include <set>
#include <utility>

#include "brazier_lint/core/Rule.hpp"

namespace brazier_lint {

    /** @brief Coordinates in the original UTF-8 snapshot. */
    struct Position {
        /** @brief One-based line number. */
        unsigned line{};

        /** @brief One-based byte column. */
        unsigned column{};

        /** @brief Zero-based byte offset. */
        unsigned offset{};
    };

    /** @brief Spelled token from the main file. */
    struct Token {
        /** @brief Start in the original source. */
        Position pos;

        /** @brief Unchanged token text, including literal contents. */
        std::string_view text;
    };

    /** @brief Main-file AST nodes and spelled tokens for a single formatting pass. */
    class FormattingRule {
    private:
        /** @brief Non-owning cursors valid until the translation unit is released. */
        std::vector<CXCursor> nodes_;

    public:
        /**
         * @brief Records a cursor from the shared AST walk.
         *
         * @param node Main-file cursor.
         */
        void collect(CXCursor node);

        /**
         * @brief Checks formatting without rewriting source text.
         *
         * @param source Source file snapshot.
         * @param tokens Ordered tokens excluding comments.
         * @param findings Destination for rule violations.
         */
        void check(const SourceContext& source, const std::vector<Token>& tokens, Diagnostics& findings) const;
    };

}
