/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <utility>

#include "brazier_lint/rules/FlowRule.hpp"

namespace {

    using namespace brazier_lint;

    Diagnostics names(std::string text, const char* file = "Sample.cpp", std::vector<std::string> flags = {}) {
        Diagnostics results;

        FlowRule(std::move(flags)).check(SourceContext(file, std::move(text)), results);

        for (const auto& issue : results)
            EXPECT_NE(issue.code, "BL-CLANG") << issue.message;

        std::erase_if(results, [](const auto& issue) { return !issue.code.starts_with("BL-NAME-"); });

        return results;
    }

    void expect_one(const Diagnostics& results, std::string_view code) {
        ASSERT_EQ(results.size(), 1u);

        EXPECT_EQ(results[0].code, code);
        EXPECT_EQ(results[0].severity, Severity::Error);
    }

    TEST(NamingTest, Class) {
        EXPECT_TRUE(names("class Outer { class HttpServer {}; };").empty());

        expect_one(names("class Outer { class HTTPServer {}; };"), "BL-NAME-01");
    }

    TEST(NamingTest, Struct) {
        EXPECT_TRUE(names("struct ServerConfig {};").empty());

        expect_one(names("struct server_config {};"), "BL-NAME-02");
    }

    TEST(NamingTest, Enum) {
        EXPECT_TRUE(names("enum class ConnectionState {};").empty());

        expect_one(names("enum class connection_state {};"), "BL-NAME-03");
    }

    TEST(NamingTest, Enumerator) {
        EXPECT_TRUE(names("enum class State { Connected };").empty());

        expect_one(names("enum class State { CONNECTED };"), "BL-NAME-04");
    }

    TEST(NamingTest, PublicMethod) {
        EXPECT_TRUE(names("struct Server { static int get_port(); };").empty());

        EXPECT_TRUE(names("class Server { public: template<class T> void run_task(T); int get_port(); }; int Server::get_port() { return 1; }").empty());
        expect_one(names("class Server { public: template<class T> void runTask(T); };"), "BL-NAME-05");
        expect_one(names("struct Server { static int getPort(); };"), "BL-NAME-05");
    }

    TEST(NamingTest, PrivateMethod) {
        EXPECT_TRUE(names("class Server { static void open_listeners(); };").empty());

        expect_one(names("class Server { static void openListeners(); };"), "BL-NAME-06");
    }

    TEST(NamingTest, ProtectedMethod) {
        EXPECT_TRUE(names("class Server { protected: void prepare_protocol(); };").empty());

        expect_one(names("class Server { protected: void prepareProtocol(); };"), "BL-NAME-07");
    }

    TEST(NamingTest, FreeFunction) {
        EXPECT_TRUE(names("void create_server();").empty());

        expect_one(names("void createServer();"), "BL-NAME-08");
    }

    TEST(NamingTest, PrivateField) {
        EXPECT_TRUE(names("class Server { bool is_ready_; };").empty());

        expect_one(names("class Server { bool is_ready; };"), "BL-NAME-09");
    }

    TEST(NamingTest, ProtectedField) {
        EXPECT_TRUE(names("class Server { protected: int total_count_; };").empty());

        expect_one(names("class Server { protected: int total_count; };"), "BL-NAME-10");
    }

    TEST(NamingTest, PublicField) {
        EXPECT_TRUE(names("struct Server { int max_connections; };").empty());

        expect_one(names("struct Server { int max_connections_; };"), "BL-NAME-11");
    }

    TEST(NamingTest, Local) {
        EXPECT_TRUE(names("int run() { const int io_count = 1; return io_count; }").empty());

        expect_one(names("int run() { const int IO_COUNT = 1; return IO_COUNT; }"), "BL-NAME-12");
    }

    TEST(NamingTest, Parameter) {
        EXPECT_TRUE(names("void run(int max_connections);").empty());

        expect_one(names("void run(int maxConnections);"), "BL-NAME-13");
    }

    TEST(NamingTest, Constant) {
        EXPECT_TRUE(names("constexpr bool IS_READY = true;").empty());

        expect_one(names("constexpr bool is_ready = true;"), "BL-NAME-14");
    }

    TEST(NamingTest, Macro) {
        EXPECT_TRUE(names("#define BRAZIER_VERSION(x) x").empty());

        expect_one(names("#define Brazier_Version(x) x"), "BL-NAME-15");
    }

    TEST(NamingTest, Namespace) {
        EXPECT_TRUE(names("namespace brazier::http_server {}").empty());

        expect_one(names("namespace brazier::httpServer {}"), "BL-NAME-16");
    }

    TEST(NamingTest, Alias) {
        EXPECT_TRUE(names("using RequestHandler = int;").empty());

        expect_one(names("using request_handler = int;"), "BL-NAME-17");
    }

    TEST(NamingTest, TypeParameter) {
        EXPECT_TRUE(names("template<class AsyncOp> class Job {};").empty());

        expect_one(names("template<class async_op> class Job {};"), "BL-NAME-18");
    }

    TEST(NamingTest, ClassFile) {
        EXPECT_TRUE(names("class Server {};").empty());

        expect_one(names("class Server {};", "http_server.hpp"), "BL-NAME-19");
    }

    TEST(NamingTest, Boolean) {
        EXPECT_TRUE(names("void f() { bool ready = true; }").empty());

        expect_one(names("void f() { bool isReady = true; }"), "BL-NAME-20");
    }

    TEST(NamingTest, HandlesAcronymsDigitsAndSingleLetters) {
        EXPECT_TRUE(names("struct HttpServer { int get_http_version(); int get_x(); };").empty());
        EXPECT_TRUE(names("template<class T> struct JsonParser2 {};").empty());

        expect_one(names("struct Server { int getHTTPVersion(); };"), "BL-NAME-05");
        expect_one(names("struct TCPConnection {};"), "BL-NAME-02");
    }

    TEST(NamingTest, RejectsExtraSeparators) {
        expect_one(names("class Server { int value__; };"), "BL-NAME-09");
        expect_one(names("void open__socket();"), "BL-NAME-08");

        expect_one(names("constexpr int MAX__VALUE = 1;"), "BL-NAME-14");
    }

    TEST(NamingTest, RetainsExternalNamesOnly) {
        const std::string text = "#include <External.hpp>\nusing tcp = net::ip::tcp;\n";
        const std::vector<std::string> flags{ "-isystem", TEST_INPUT_DIR };

        EXPECT_TRUE(names(text, "Aliases.hpp", flags).empty());

        expect_one(names(text + "using socket_type = net::ip::tcp;\n", "Aliases.hpp", flags), "BL-NAME-17");
        expect_one(names("namespace local { struct Tcp {}; } using tcp = local::Tcp;"), "BL-NAME-17");
    }

    TEST(NamingTest, PreservesConstantPrecedence) {
        expect_one(names("const int max_size = 3;"), "BL-NAME-14");
        expect_one(names("void f() { constexpr int size = 1; }"), "BL-NAME-14");

        expect_one(names("class Server { static constexpr bool active_ = false; };"), "BL-NAME-14");
        expect_one(names("template<class T> constexpr int badName = 1;"), "BL-NAME-14");

        EXPECT_TRUE(names("void f() { const bool is_ready = true; }").empty());
    }

    TEST(NamingTest, ChecksStructuredBindingsAndLambdaArguments) {
        expect_one(names("void f() { int data[2]{}; auto [badName, b] = data; }"), "BL-NAME-12");
        expect_one(names("void f() { auto callback = [](int wrongName) {}; }"), "BL-NAME-13");
    }

    TEST(NamingTest, ChecksStaticFieldsAndMethodsOutsideClass) {
        expect_one(names("class Server { static int count; };"), "BL-NAME-09");

        EXPECT_TRUE(names("class Server { static void run_task(); }; void Server::run_task() {}").empty());

        expect_one(names("class Server { protected: template<class T> static void runTask(T); };"), "BL-NAME-07");
    }

    TEST(NamingTest, SkipsGeneratedNamesConstructorsAndOperators) {
        const auto results = names("struct Value { Value(); ~Value(); bool operator==(const Value&) const; operator bool() const; };");

        EXPECT_TRUE(results.empty());
        EXPECT_TRUE(names("void f();", "plain_file.cpp").empty());

        EXPECT_TRUE(names("namespace { void f(int); }").empty());
    }

    TEST(NamingTest, ReportsAtVisualColumn) {
        const auto results = names("\tvoid badName();\n");

        ASSERT_EQ(results.size(), 1u);

        EXPECT_EQ(results[0].line, 1u);
        EXPECT_EQ(results[0].column, 10u);
    }

}
