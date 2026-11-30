#pragma once

#include <bloomtest/registry.hpp>

#define BLOOMTEST_CONCAT(a, b) a##b
#define BLOOMTEST_CONCAT_INDIRECT(a, b) BLOOMTEST_CONCAT(a, b)
#define BLOOMTEST_UNIQUE(base) BLOOMTEST_CONCAT_INDIRECT(base, __LINE__)

#define BLOOMTEST(suite, name)                                                                   \
    static void BLOOMTEST_UNIQUE(bloomtest_case_)();                                             \
    [[maybe_unused]] static const ::bloom::test::detail::CaseRegistrar BLOOMTEST_UNIQUE(          \
        bloomtest_registrar_){suite, name, ::bloom::test::SourceLocation::current(),              \
                              &BLOOMTEST_UNIQUE(bloomtest_case_)};                               \
    static void BLOOMTEST_UNIQUE(bloomtest_case_)()

#define BLOOMTEST_P(suite, name, values, parameter)                                              \
    static void BLOOMTEST_UNIQUE(bloomtest_case_)(parameter);                                    \
    [[maybe_unused]] static const ::bloom::test::detail::ParamRegistrar BLOOMTEST_UNIQUE(          \
        bloomtest_registrar_){suite, name, ::bloom::test::SourceLocation::current(), (values),     \
                              &BLOOMTEST_UNIQUE(bloomtest_case_)};                               \
    static void BLOOMTEST_UNIQUE(bloomtest_case_)(parameter)

#define BLOOMTEST_INIT()                                                                        \
    static void BLOOMTEST_UNIQUE(bloomtest_hook_)();                                             \
    [[maybe_unused]] static const ::bloom::test::detail::InitRegistrar BLOOMTEST_UNIQUE(          \
        bloomtest_registrar_){&BLOOMTEST_UNIQUE(bloomtest_hook_)};                               \
    static void BLOOMTEST_UNIQUE(bloomtest_hook_)()

#define BLOOMTEST_BEFORE_SUITE(suite)                                                            \
    static void BLOOMTEST_UNIQUE(bloomtest_hook_)();                                             \
    [[maybe_unused]] static const ::bloom::test::detail::BeforeSuiteRegistrar BLOOMTEST_UNIQUE(   \
        bloomtest_registrar_){suite, &BLOOMTEST_UNIQUE(bloomtest_hook_)};                        \
    static void BLOOMTEST_UNIQUE(bloomtest_hook_)()

#define BLOOMTEST_AFTER_SUITE(suite)                                                             \
    static void BLOOMTEST_UNIQUE(bloomtest_hook_)();                                             \
    [[maybe_unused]] static const ::bloom::test::detail::AfterSuiteRegistrar BLOOMTEST_UNIQUE(    \
        bloomtest_registrar_){suite, &BLOOMTEST_UNIQUE(bloomtest_hook_)};                        \
    static void BLOOMTEST_UNIQUE(bloomtest_hook_)()
