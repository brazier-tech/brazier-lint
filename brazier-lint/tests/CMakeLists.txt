find_package(GTest CONFIG REQUIRED)

add_executable(brazier_lint_tests CliTest.cpp)
target_link_libraries(brazier_lint_tests PRIVATE BrazierLint::Core GTest::gtest_main)
target_compile_definitions(brazier_lint_tests PRIVATE EXPECTED_VERSION="${PROJECT_VERSION}")

add_custom_target(check
    COMMAND $<TARGET_FILE:brazier_lint_tests>
    DEPENDS brazier_lint_tests
    COMMENT "Running BrazierLint tests"
    USES_TERMINAL
    VERBATIM
)
