# BrazierLint

BrazierLint analyzes complete files, including unchanged lines. It never writes to the input.
This build combines file checks with libclang token and AST analysis. A successful run does not certify full compliance with the C++ style guide.

## Usage

BrazierLint requires libclang 22.0.0 or newer. CMake builds and runs a small probe
using the selected library before configuring the linter. The version of clang.exe
on PATH does not determine compatibility. Reconfigure with a fresh cache when
switching SDKs. Cross-compilation requires a working target emulator for the probe.

### Building from source

Install Ninja and set `VCPKG_ROOT` to your vcpkg installation. The presets use
vcpkg for GoogleTest. On Windows x64 and Linux x64, CMake downloads the official
LLVM 23.1.7 archive, verifies its SHA-256 checksum and extracts libclang and its
headers. On macOS ARM64, install LLVM with `brew install llvm`.

Run the following commands from the repository root on Linux or macOS.

~~~sh
cd brazier-lint
cmake --preset unix-release
cmake --build out/build/unix-release
cmake --build out/build/unix-release --target check
~~~

On Windows, start an x64 Visual Studio developer shell at the repository root.

~~~powershell
cd brazier-lint
cmake --preset x64-release
cmake --build out/build/x64-release
cmake --build out/build/x64-release --target check
$lint = ".\\out\\build\\x64-release\\brazier-lint.exe"
& $lint --all
& $lint --all ..\\another-project -p ..\\another-project\\build
& $lint --files src/core/Analyzer.cpp include/brazier_lint/core/Analyzer.hpp
~~~

`--all [ROOT]` defaults to the current directory and checks .cpp and .hpp files in sorted order.
It skips symlinks, hidden directories, CMake build trees, out, build, build-*, cmake-build-*,
CMakeFiles, vcpkg_installed, vendor, external, third_party, _deps and node_modules.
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
| 05–07 | All methods use snake_case, including public, protected, private and static methods. |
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
Generate compile_commands.json in the project being checked, for example with
`cmake -S . -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON`.
Discovery starts at ROOT or the first input file's directory. It checks ancestors up to the
repository root and looks in build, out/build, out and their immediate subdirectories
as well as cmake-build-* at the starting directory and project roots. The newest nested
database wins when several configurations are available. The selected path is printed.
Use `-p` or `--build-dir` to select a directory or the JSON file explicitly.

The first matching command supplies include paths, macros, language standard and selected
target options. Relative include paths use that command's working directory. Commands are
never executed. Compiler wrappers, PCH and arbitrary driver options are not reproduced.
Headers without an entry prefer a same-stem .cpp, then shared directory names.
For unlisted .cpp files, BrazierLint uses common include paths and directories that
uniquely resolve literal includes. It keeps the search order from a compatible
command, preferring a matching stem and then the nearest directory. If no command
contains all required paths, only common paths are used. Target-specific macros,
forced includes, architecture flags and language options are never copied into
an unlisted source. Pass explicit flags after `--` to resolve ambiguities.
Without a database or matching source command the default is C++20. Flags after -- come last.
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
| BL-BRACES, BL-BODY-LINE, BL-EMPTY-LOOP | Omit braces for a standalone `if` with one statement. In an `if` chain with an `else if` or `else`, braces are optional for each single-statement branch. Unbraced bodies start on the next line, indented by four columns. Loop brace rules still apply. |
| BL-CONDITION | Warn on multiline if/while conditions. |
| BL-CASE-INDENT, BL-CASE-BODY, BL-CASE-GAP | Check switch labels, bodies and gaps. |
| BL-DEFAULT, BL-FALLTHROUGH | Warn on missing default. Treat Clang implicit-fallthrough warnings as errors. |

A missing mandatory separator is a virtual group boundary. Independent findings remain visible.
An output pair requires a single variable without an explicit initializer followed by a resolved
call taking it via mutable lvalue reference or its address via mutable pointer, including nested
calls. This is a type-based approximation. It cannot prove the callee writes the argument.
Dependent templates, indirect calls and macros can obscure the source structure.

## Formatting, functions and lambdas

FormattingRule uses tokens from the shared Clang translation unit. It checks the original file
without reformatting it. Preprocessor directives, inactive branches and literal contents are not
treated as formatting tokens. File-level whitespace checks still apply to all physical lines.

| IDs | Checks |
| --- | --- |
| BL-INDENT | Four-column nesting, namespace contents and closing braces. Tabs use visual columns. |
| BL-NAMESPACE-START, BL-NAMESPACE-END | Blank lines inside namespace boundaries. |
| BL-OPEN-BRACE, BL-BRACE-SPACE | Opening braces stay on the declaration line with a preceding space. |
| BL-KEYWORD, BL-TEMPLATE, BL-COMMA | Control keyword, template and comma spacing. |
| BL-POINTER, BL-INIT | Pointer/reference declarators and empty or nonempty brace initializers. |
| BL-OPERATOR, BL-OPERATOR-BREAK, BL-ALIGN | Binary operators require spaces. Use one space before `=`. Padding is allowed only to align with the longest left-hand side in the group plus one space. Align continued `<<` and `>>` with the first operator. |
| BL-ASSIGN-ALIGN | Alignment is optional. Warn once when consecutive single-line assignments or initializations at the same indentation mix aligned padding and unaligned single spaces. A blank line ends the group. |
| BL-CHAIN-LENGTH | Keep a shift or stream chain on one line if the complete line fits in 150 columns, including indentation. |
| BL-ROUTE-LINE | Put each registration in a `brazier::Router` chain on a separate line, even for short chains. |
| BL-CALL-SPACE, BL-ARGUMENTS | Function and call parentheses, nested argument lists and lambda parameters. |
| BL-EMPTY-BODY, BL-BODY-LAYOUT, BL-BODY-SPACE | Empty bodies, multiline boundaries and compact body spacing. |
| BL-LAMBDA, BL-FUNCTION | Required body form based on statement count and the projected one-line width. |

All these diagnostics are errors. An actual line over 150 columns still produces BL-LENGTH
as a warning. A long parameter list alone does not permit a break after a comma. Expressions
inside an argument may wrap before an aligned binary operator. Nested calls and lambda bodies
are checked separately.

The 150-column threshold includes the indentation, surrounding expression and trailing syntax.
A single statement must fit on one line when possible for lambdas and header definitions.
A condition or loop requiring its own body line takes priority over folding. Comments and
multiline literals that cannot be folded safely suppress the short-body suggestion. A short
function definition in a .cpp file may remain multiline. Empty bodies use {} in both file types.

## Header documentation

BL-DOC-MISSING requires documentation for named classes, structs, fields (including static
members), functions, constructors, destructors, methods, enums and enumerators in active
header code. Private members follow the same rules. BL-DOC-GAP rejects a blank line
between a comment and its declaration. The license is excluded.

BL-DOC-FORMAT flags a header comment starting with `/*` that contains `@brief` or `\brief`.
Use `/**` to open it. This replaces the ordinary comment warning and missing documentation error.

BL-DOC-BRIEF requires a nonempty brief. BL-DOC-LAYOUT requires a single-line
`/** @brief ... */` when no other tag is present. BL-DOC-LANGUAGE detects Cyrillic
text as a heuristic for the English requirement. It cannot certify English prose.
BL-DOC-PARAM and BL-DOC-TPARAM compare names and require one description per
parameter. BL-DOC-RETURN requires a result description for non-void functions.
BL-DOC-THROWS is a warning for explicit throws visible in the header or a literal
`noexcept(false)`. It does not infer exceptions from calls, separate definitions,
nested lambdas or try blocks. Other documentation findings are errors.

## Header definitions

BL-HEADER is a review warning for non-template function and method bodies in .hpp
files, including getters, setters, empty ordinary methods, operators, constructors
and destructors. Explicit inline definitions receive advice to reconsider inline
when moving the implementation. Implicit inline status does not suppress the warning.

Declarations, type definitions, field initializers, aliases, concepts, = default,
= delete and pure declarations without bodies are allowed. Function templates,
members of class templates, constexpr and consteval definitions, and empty virtual
methods (including overrides) are exempt. A destructor with a written body still
counts as a destructor. BL-FUNCTION checks layout independently, including for
definitions exempt from BL-HEADER. No source is rewritten.

## Include directives

IncludeRule examines active direct includes in the main file. It compares resolved
file identities, so different spellings of the same file count as duplicates.

| Code | Severity | Meaning |
| --- | --- | --- |
| BL-INCLUDE-DUPLICATE | Error | The file was already included. |
| BL-INCLUDE-STYLE | Error | Project headers require quotes. External and standard headers require angle brackets. |
| BL-INCLUDE-OWN | Error | A matching .hpp is missing or is not the first include in its .cpp. |
| BL-INCLUDE-ORDER | Error | After the matching header, group angle-bracket includes by external then standard, followed by quoted includes. Resolved paths still determine ownership and delimiter checks. |
| BL-INCLUDE-GAP | Error | Separate groups with a blank line. Also separate different external libraries by the first path component, e.g. `<brazier/Core>` and `<boost/asio.hpp>`. |
| BL-INCLUDE-PROJECT | Error | A .cpp includes another project header. |
| BL-INCLUDE-EXTRA | Warning | A .cpp includes a standard or external header. |

There is no alphabetical sorting requirement. Category, layout and duplication
are independent. A .cpp can include its own header without a category diagnostic.
A header with the same stem inside the project is treated as its own. Missing-header
discovery checks siblings, include/ and mirrored src/ paths with an optional prefix
inside include/. CMake and Git markers identify project roots. System paths and
vendor, external, third_party, vcpkg_installed and _deps are dependencies.

Macro includes have no literal delimiters to check. On a
compiler error, resolved includes still receive layout, category and duplicate checks,
but missing-header diagnostics are suppressed.

## Class and struct layout

ClassRule examines direct members in active class and struct definitions in both .cpp
and .hpp files. Nested types have independent section state. Template parameters and
base specifiers are not members. Forward declarations, unions and definitions generated
by macros (including Google Test test classes) are skipped.

| Code | Severity | Check |
| --- | --- | --- |
| BL-CLASS-ACCESS | Error | A nonempty class needs an explicit access label before its first member. |
| BL-CLASS-ORDER | Warning | Explicit labels follow private, protected, public. Sections may be omitted. |
| BL-CLASS-REPEAT | Warning | Each repeated explicit label is reported separately. |
| BL-CLASS-GAP | Error | Each subsequent section needs a preceding blank line. |
| BL-CLASS-START | Error | No blank line immediately after a label. |
| BL-CLASS-EMPTY | Error | Every explicit section needs at least one declaration. |
| BL-CLASS-FIELD | Warning | Fields, including static fields, precede methods in each section. |
| BL-CLASS-MEMBER-GAP | Error | Separate consecutive documented field and method blocks with a blank line. |

A struct may start with implicit public access. It does not count as an explicit
label for order or repetition. A subsequent section still needs a blank line.
BL-INDENT aligns access labels with the enclosing declaration and members four
visual columns deeper. BL-DOC-GAP keeps header documentation attached to its declaration.

Pending: GitHub integration and PR file selection.
