# BrazierLint core

BrazierLint analyzes complete files, including unchanged lines. It never writes to the input.
This build combines file checks with libclang token and AST analysis. A successful run does not certify full compliance with the C++ style guide.

## Usage

Use an LLVM SDK with clang-c/Index.h, its libclang import library and its runtime DLL.
On Windows use the same architecture as the executable. Prefer a version compatible with
the target standard library (MSVC 14.52 requires Clang 22 or later). CMake also searches
LLVM_ROOT and the vcpkg tools cache. Use a fresh build directory when changing SDKs.

From a Visual Studio developer shell with VCPKG_ROOT set:

~~~powershell
cmake --preset x64-debug -DCLANG_ROOT=C:/path/to/llvm
cmake --build out/build/x64-debug
cmake --build out/build/x64-debug --target check
out/build/x64-debug/brazier-lint.exe --files src/core/Analyzer.cpp include/brazier_lint/core/Analyzer.hpp -- -Iinclude -std=c++20
~~~

Use --file PATH for a single file. Findings go to stdout in file:line:column order within each file.
Input errors go to stderr. Exit status 0 includes warnings only or a clean run, 1 means rule errors,
and 2 means invalid arguments or an unreadable input. Input errors take priority over rule errors.

## Enabled checks

| ID | Severity | Check |
| --- | --- | --- |
| BL-LENGTH | Warning | More than 150 visual columns, including indentation |
| BL-TRAILING | Error | Trailing spaces or tabs, including whitespace-only lines |
| BL-BLANK | Error | Two or more adjacent blank lines, once per run |
| BL-EOF | Error | Missing final newline or blank line at EOF |
| BL-EXT | Error | Input extension other than .cpp or .hpp |
| BL-LICENSE | Error | First difference from the exact seven-line license in tests/License.txt |
| BL-LICENSE-GAP | Error | Missing blank line between the license and subsequent content |
| BL-PRAGMA | Error | Missing leading #pragma once in a header |
| BL-PRAGMA-GAP | Error | Missing blank line between #pragma once and subsequent content |

Input is expected to be UTF-8. A leading BOM is excluded from column counts. Each Unicode code point
counts as one column, and tabs advance to the next multiple of four. Coordinates start at one.
The license must start on line one and match every character of the reference including spaces,
the year, the four names, the SPDX expression and both lines of the notice. LF and CRLF are
equivalent and a leading UTF-8 BOM is accepted. A short copyright/SPDX pair is insufficient.
It expects the pragma before other directives or declarations. It does not evaluate the preprocessor.

## Naming

NamingRule uses the same translation unit as the statement checks. It reports errors against
spelled identifiers in the main file. The two-digit suffix matches section 14 of the style guide.

| IDs | Convention |
| --- | --- |
| 01–04 | Classes, structs, enums and enumerators use PascalCase. |
| 05–07 | Public methods use camelCase. Private and protected methods use snake_case, including static methods. |
| 08 | Free functions use snake_case. |
| 09–11 | Private and protected fields require snake_case_ with one suffix. Public fields use snake_case. |
| 12–13 | Locals, including local const variables, and parameters use snake_case. |
| 14 | constexpr variables and global constants use UPPER_CASE. |
| 15 | Macro names use UPPER_CASE. |
| 16 | Namespaces and their aliases use snake_case. |
| 17 | Type aliases use PascalCase unless retaining the original name of an external type. |
| 18 | Template type parameters use PascalCase. |
| 19 | Class file stems use PascalCase. Plain free-function files are exempt. |
| 20 | Boolean variables use snake_case. No mandatory prefix. Field and constant rules take priority. |

Acronyms follow normal word casing, e.g. HttpServer and getHttpVersion. Constructors, destructors,
overloaded operators and generated identifiers are not separately checked. The file check looks for
a record definition or a member definition rather than requiring identical file and class names.
Use -isystem for external headers. The alias exception also recognizes header paths containing
vcpkg_installed, third_party, vendor or _deps. The exception requires an unchanged underlying name.
Inactive preprocessor branches are outside the current analysis.

## Extending the analyzer

Implement Rule::check and register the rule in Analyzer. Keep per-file state local to the check.
SourceContext retains original bytes and exposes physical lines without LF or CRLF.
Diagnostics own their paths and messages. Test positive and negative cases using Google Test.

## Clang analysis

FlowRule parses each snapshot as C++20 with the libclang C API. Supply trusted compiler flags
after --, for example -- -Iinclude -DMY_FEATURE=1 -std=c++23. Use -std=c++2b for Clang 15.
Use -resource-dir=PATH if Clang cannot locate its builtin headers. Flags apply to all inputs.
No compile_commands.json auto-discovery is performed yet. Run from the project directory.
Headers are checked as standalone inputs. Only active code in the main file is analyzed.
The first compiler error produces BL-CLANG and stops flow checks for that input. File checks still run.

| IDs | Behavior |
| --- | --- |
| BL-GROUP | Warn once per run of at least three sibling statements. Nested blocks have independent counters. |
| BL-COMMENT, BL-DOC-CPP | Warn on ordinary comments, reject documentation in .cpp, exempt leading license markers. |
| BL-BLOCK-START, BL-BLOCK-END, BL-SAME-LINE | Check block edges and separate statements. |
| BL-CONTROL-GAP, BL-LINK-GAP, BL-LINK-LINE | Separate control statements, keep related branches together. |
| BL-EXIT-GAP | Separate return, co_return, throw, continue and break from preceding code. |
| BL-CALL-GAP, BL-OUTPUT-GAP | Separate declarations from calls and isolate output pairs. |
| BL-LOG-GAP, BL-LOG-GROUP | Separate logging from other code. Consecutive logs get one specific warning. |
| BL-TEST-GAP | Separate EXPECT_* and ASSERT_* groups without suppressing their count warning. |
| BL-BRACES, BL-BODY-LINE, BL-EMPTY-LOOP | Check braces, single-body layout, and empty loops. |
| BL-CONDITION | Warn on multiline if/while conditions. |
| BL-CASE-INDENT, BL-CASE-BODY, BL-CASE-GAP | Check switch labels, bodies and gaps. |
| BL-DEFAULT, BL-FALLTHROUGH | Warn on missing default. Treat Clang implicit-fallthrough warnings as errors. |

A missing mandatory separator is a virtual group boundary. Independent findings remain visible.
An output pair requires a single variable without an explicit initializer followed by a resolved
call taking it via mutable lvalue reference or its address via mutable pointer, including nested
calls. This is a type-based approximation. It cannot prove the callee writes the argument.
Dependent templates, indirect calls and macros can obscure the source structure.

Pending: full alignment, signatures, lambda layout, Doxygen completeness, class layout,
header implementation and include checks, GitHub integration and PR file selection.
