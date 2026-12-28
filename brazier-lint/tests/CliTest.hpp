/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <gtest/gtest.h>

#include <fstream>
#include <sstream>
#include <string>

#include "brazier_lint/cli/Cli.hpp"
#include "brazier_lint/cli/Project.hpp"
#include "brazier_lint/reporters/GitHubReporter.hpp"
#include "brazier_lint/reporters/JsonReporter.hpp"
#include "brazier_lint/reporters/MarkdownReporter.hpp"
