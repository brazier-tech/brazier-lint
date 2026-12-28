/**
 * Copyright (c) 2026 Kirill Sergeev, Nikolay Sugonyako, Andrey Agarkov, Hlib Safiannikov.
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This source code is licensed under the LGPL license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "ClassTest.hpp"

namespace class_tests {

    using namespace brazier_lint;

    Diagnostics analyze(std::string text, const char* name) {
        Diagnostics results;

        FlowRule().check(SourceContext(name, std::move(text)), results);

        for (const auto& issue : results)
            EXPECT_NE(issue.code, "BL-CLANG") << issue.message;

        std::erase_if(results, [](const auto& item) {
            const auto& code = item.code;

            return !code.starts_with("BL-CLASS-") && code != "BL-INDENT" && code != "BL-DOC-GAP";
        });

        return results;
    }

    int hits(const Diagnostics& results, std::string_view code) {
        return static_cast<int>(std::count_if(results.begin(), results.end(), [&](const auto& issue) { return issue.code == code; }));
    }

    TEST(ClassTest, ImplicitPrivateRequiresLabel) {
        const auto issues = analyze(R"cpp(class Sample {
    int n_;
    int m_;
};)cpp");

        EXPECT_EQ(hits(issues, "BL-CLASS-ACCESS"), 1);
        EXPECT_EQ(issues.size(), 1u);
    }

    TEST(ClassTest, InitialPublicOptional) {
        const auto issues = analyze(R"cpp(struct Sample {
    int n;
};
struct Other {
public:
    int m;
};)cpp");

        EXPECT_EQ(issues.size(), 0u);
    }

    TEST(ClassTest, StructReturnsToPublic) {
        const auto issues = analyze(R"cpp(struct Sample {
    int n;

private:
    int m_;

public:
    void run();
};)cpp");

        EXPECT_EQ(issues.size(), 0u);
    }

    TEST(ClassTest, AllowsOmittedProtected) {
        const auto issues = analyze(R"cpp(class Sample {
private:
    int n_;

public:
    void run();
};)cpp");

        EXPECT_EQ(issues.size(), 0u);
    }

    TEST(ClassTest, WarnsOnReversedOrder) {
        const auto issues = analyze(R"cpp(class Sample {
public:
    void run();

protected:
    int n_;
};)cpp");

        EXPECT_EQ(hits(issues, "BL-CLASS-ORDER"), 1);
        EXPECT_EQ(issues.size(), 1u);
    }

    TEST(ClassTest, AccessAndMemberIndent) {
        const auto issues = analyze(R"cpp(class Sample {
    public:
  int n;
};)cpp");

        EXPECT_EQ(hits(issues, "BL-INDENT"), 2);
        EXPECT_EQ(issues.size(), 2u);
    }

    TEST(ClassTest, TabsUseVisualColumns) {
        const auto issues = analyze(R"cpp(struct Sample {
	int n;
};)cpp");

        EXPECT_EQ(issues.size(), 0u);
    }

    TEST(ClassTest, SectionSpacing) {
        const auto issues = analyze(R"cpp(class Sample {
private:

    int n_;
public:
    void run();
};)cpp");

        EXPECT_EQ(hits(issues, "BL-CLASS-START"), 1);
        EXPECT_EQ(hits(issues, "BL-CLASS-GAP"), 1);

        EXPECT_EQ(issues.size(), 2u);
    }

    TEST(ClassTest, ImplicitStructSectionSpacing) {
        const auto issues = analyze(R"cpp(struct Sample {
    int n;
private:
    int m_;
};)cpp");

        EXPECT_EQ(hits(issues, "BL-CLASS-GAP"), 1);
        EXPECT_EQ(issues.size(), 1u);
    }

    TEST(ClassTest, EmptyAndFinalSections) {
        const auto issues = analyze(R"cpp(class Sample {
private:
public:
};)cpp");

        EXPECT_EQ(hits(issues, "BL-CLASS-EMPTY"), 2);
        EXPECT_EQ(hits(issues, "BL-CLASS-GAP"), 1);

        EXPECT_EQ(issues.size(), 3u);
    }

    TEST(ClassTest, NoMembersOrForwardDeclarations) {
        const auto issues = analyze(R"cpp(class Sample;
class Sample {};
struct Other {};)cpp");

        EXPECT_EQ(issues.size(), 0u);
    }

    TEST(ClassTest, RepeatedLabels) {
        const auto issues = analyze(R"cpp(class Sample {
private:
    int a_;

private:
    int b_;

public:
    int c;

public:
    int d;
};)cpp");

        EXPECT_EQ(hits(issues, "BL-CLASS-REPEAT"), 2);
        EXPECT_EQ(issues.size(), 2u);
    }

    TEST(ClassTest, FieldAfterMethod) {
        const auto issues = analyze(R"cpp(struct Sample {
    void run();
    int n;
    static int m;
};)cpp");

        EXPECT_EQ(hits(issues, "BL-CLASS-FIELD"), 2);
        EXPECT_EQ(issues.size(), 2u);
    }

    TEST(ClassTest, MemberOrderResets) {
        const auto issues = analyze(R"cpp(class Sample {
private:
    void run();

public:
    int n;
};)cpp");

        EXPECT_EQ(issues.size(), 0u);
    }

    TEST(ClassTest, NestedRecordsAreIndependent) {
        const auto issues = analyze(R"cpp(class Sample {
private:
    class Inner {
    private:
        int a_;

    public:
        void run();
    };

public:
    int b;
};)cpp");

        EXPECT_EQ(issues.size(), 0u);
    }

    TEST(ClassTest, NestedMissingAccess) {
        const auto issues = analyze(R"cpp(struct Sample {
    class Nested {
        void run();
    };
};)cpp");

        EXPECT_EQ(hits(issues, "BL-CLASS-ACCESS"), 1);
        EXPECT_EQ(issues.size(), 1u);
    }

    TEST(ClassTest, TemplateAndInheritance) {
        const auto issues = analyze(R"cpp(struct Base {};
template<class T>
class Sample : public Base {
    T value_;
};
template<class T>
struct Other {
    T value;
};)cpp");

        EXPECT_EQ(hits(issues, "BL-CLASS-ACCESS"), 1);
        EXPECT_EQ(issues.size(), 1u);
    }

    TEST(ClassTest, AliasesAndFriendsPopulateSections) {
        const auto issues = analyze(R"cpp(class Sample {
private:
    using Value = int;

public:
    friend void run();
};)cpp");

        EXPECT_EQ(issues.size(), 0u);
    }

    TEST(ClassTest, DocumentedFields) {
        const auto issues = analyze(R"cpp(struct Sample {
    /** @brief First. */
    int a;
    /** @brief Second. */
    int b;
};)cpp", "Sample.hpp");

        EXPECT_EQ(hits(issues, "BL-CLASS-MEMBER-GAP"), 1);
        EXPECT_EQ(issues.size(), 1u);
    }

    TEST(ClassTest, DocumentedMethods) {
        const auto issues = analyze(R"cpp(class Sample {
public:
    /** @brief Runs. */
    void run();
    /**
     * @brief Reads.
     * @return Value.
     */
    int read();
};)cpp", "Sample.hpp");

        EXPECT_EQ(hits(issues, "BL-CLASS-MEMBER-GAP"), 1);
        EXPECT_EQ(issues.size(), 1u);
    }

    TEST(ClassTest, DocumentationGapReportedOnce) {
        const auto issues = analyze(R"cpp(struct Sample {
    /** @brief First. */

    int a;

    /** @brief Next. */
    int b;
};)cpp", "Sample.hpp");

        EXPECT_EQ(hits(issues, "BL-DOC-GAP"), 1);
        EXPECT_EQ(issues.size(), 1u);
    }

    TEST(ClassTest, TemplateMethodBeforeField) {
        const auto issues = analyze(R"cpp(struct Sample {
    template<class T> void run(T value);
    int n;
};)cpp");

        EXPECT_EQ(hits(issues, "BL-CLASS-FIELD"), 1);
        EXPECT_EQ(issues.size(), 1u);
    }

    TEST(ClassTest, UnnamedUnionNotAnAccessSection) {
        const auto issues = analyze(R"cpp(union Value {
    int n;
    double d;
};)cpp");

        EXPECT_EQ(issues.size(), 0u);
    }

    TEST(ClassTest, IgnoresGeneratedTestClasses) {
        const auto issues = analyze(R"cpp(#define MAKE_TEST(name) class name { public: void run(); int n; private: int m_; };
MAKE_TEST(Example))cpp");

        EXPECT_EQ(issues.size(), 0u);
    }

    TEST(ClassTest, ExplicitPublicStruct) {
        const auto issues = analyze(R"cpp(struct Sample {
public:
    int n;

private:
    int m_;
};)cpp");

        EXPECT_EQ(hits(issues, "BL-CLASS-ORDER"), 1);
        EXPECT_EQ(issues.size(), 1u);
    }

    TEST(ClassTest, EveryRepeatedLabel) {
        const auto issues = analyze(R"cpp(struct Sample {
public:
    int a;

public:
    int b;

public:
    int c;
};)cpp");

        EXPECT_EQ(hits(issues, "BL-CLASS-REPEAT"), 2);
        EXPECT_EQ(issues.size(), 2u);
    }

    TEST(ClassTest, NestedSectionIsolation) {
        const auto issues = analyze(R"cpp(class Sample {
public:
    class Inner {
    private:
        int a_;

    private:
        int b_;
    };
};)cpp");

        EXPECT_EQ(hits(issues, "BL-CLASS-REPEAT"), 1);
        EXPECT_EQ(issues.size(), 1u);
    }

    TEST(ClassTest, AdvisoryChecksStayWarnings) {
        const auto issues = analyze(R"cpp(class Sample {
public:
    void run();
    int n;

private:
    int m_;

public:
    void reset();
};)cpp");

        ASSERT_EQ(issues.size(), 3u);

        for (const auto& issue : issues)
            EXPECT_EQ(issue.severity, Severity::Warning);
    }

    TEST(ClassTest, SectionLayoutViolationsStayErrors) {
        const auto issues = analyze(R"cpp(class Sample {
    int a_;
public:

    void run();

private:
};)cpp");

        EXPECT_EQ(hits(issues, "BL-CLASS-ACCESS"), 1);
        EXPECT_EQ(hits(issues, "BL-CLASS-GAP"), 1);

        EXPECT_EQ(hits(issues, "BL-CLASS-START"), 1);
        EXPECT_EQ(hits(issues, "BL-CLASS-EMPTY"), 1);

        for (const auto& issue : issues) {
            if (issue.code == "BL-CLASS-ORDER")
                continue;

            EXPECT_EQ(issue.severity, Severity::Error);
        }
    }

}
