#pragma once

#if defined(UNIFIERRAM_HAS_GTEST)
#include <gtest/gtest.h>
#else

#include <cmath>
#include <exception>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace unifierram::test {

struct TestAbortException final : std::exception {
    const char* what() const noexcept override { return "ASSERT_* failed"; }
};

struct TestCase {
    std::string suite;
    std::string name;
    void (*fn)();
};

inline std::vector<TestCase>& Registry() {
    static std::vector<TestCase> tests;
    return tests;
}

inline int& CurrentFailureCount() {
    static int failures = 0;
    return failures;
}

struct Registrar {
    Registrar(const char* suite, const char* name, void (*fn)()) {
        Registry().push_back(TestCase{suite, name, fn});
    }
};

template <typename T>
inline std::string ToPrintable(const T& value) {
    if constexpr (requires(std::ostringstream& os, const T& v) { os << v; }) {
        std::ostringstream oss;
        oss << value;
        return oss.str();
    } else {
        return "<unprintable>";
    }
}

inline void RecordFailure(
    const char* file,
    int line,
    const std::string& expr,
    const std::string& detail,
    bool fatal) {
    ++CurrentFailureCount();
    std::cerr << file << "(" << line << "): failure: " << expr;
    if (!detail.empty()) {
        std::cerr << " (" << detail << ")";
    }
    std::cerr << "\n";
    if (fatal) {
        throw TestAbortException{};
    }
}

inline int RunAllTests() {
    int passed = 0;
    int failed = 0;
    const auto& tests = Registry();
    std::cout << "[==========] Running " << tests.size() << " tests.\n";
    for (const auto& tc : tests) {
        std::cout << "[ RUN      ] " << tc.suite << "." << tc.name << "\n";
        CurrentFailureCount() = 0;
        try {
            tc.fn();
        } catch (const TestAbortException&) {
        } catch (const std::exception& ex) {
            RecordFailure(__FILE__, __LINE__, "Unhandled std::exception", ex.what(), false);
        } catch (...) {
            RecordFailure(__FILE__, __LINE__, "Unhandled unknown exception", "", false);
        }

        if (CurrentFailureCount() == 0) {
            ++passed;
            std::cout << "[       OK ] " << tc.suite << "." << tc.name << "\n";
        } else {
            ++failed;
            std::cout << "[  FAILED  ] " << tc.suite << "." << tc.name << "\n";
        }
    }
    std::cout << "[==========] " << tests.size() << " tests ran. "
              << passed << " passed, " << failed << " failed.\n";
    return failed == 0 ? 0 : 1;
}

}  // namespace unifierram::test

#define UNIFIERRAM_TEST_IMPL(suite, name)                                                     \
    static void unifierram_test_##suite##_##name();                                           \
    static ::unifierram::test::Registrar unifierram_reg_##suite##_##name(                     \
        #suite, #name, &unifierram_test_##suite##_##name);                                    \
    static void unifierram_test_##suite##_##name()

#define TEST(suite, name) UNIFIERRAM_TEST_IMPL(suite, name)

#define UNIFIERRAM_CHECK_BOOL(cond, expected, fatal)                                          \
    do {                                                                                      \
        if (static_cast<bool>(cond) != (expected)) {                                          \
            ::unifierram::test::RecordFailure(                                                \
                __FILE__, __LINE__, #cond,                                                    \
                std::string("expected ") + ((expected) ? "true" : "false"), (fatal));         \
        }                                                                                     \
    } while (false)

#define UNIFIERRAM_CHECK_CMP(lhs, rhs, op, fatal)                                             \
    do {                                                                                      \
        const auto& lval = (lhs);                                                             \
        const auto& rval = (rhs);                                                             \
        if (!(lval op rval)) {                                                                \
            ::unifierram::test::RecordFailure(                                                \
                __FILE__, __LINE__, #lhs " " #op " " #rhs,                                    \
                ::unifierram::test::ToPrintable(lval) + " vs " +                              \
                    ::unifierram::test::ToPrintable(rval),                                    \
                (fatal));                                                                     \
        }                                                                                     \
    } while (false)

#define EXPECT_TRUE(cond) UNIFIERRAM_CHECK_BOOL((cond), true, false)
#define EXPECT_FALSE(cond) UNIFIERRAM_CHECK_BOOL((cond), false, false)
#define ASSERT_TRUE(cond) UNIFIERRAM_CHECK_BOOL((cond), true, true)
#define ASSERT_FALSE(cond) UNIFIERRAM_CHECK_BOOL((cond), false, true)

#define EXPECT_EQ(lhs, rhs) UNIFIERRAM_CHECK_CMP((lhs), (rhs), ==, false)
#define EXPECT_NE(lhs, rhs) UNIFIERRAM_CHECK_CMP((lhs), (rhs), !=, false)
#define EXPECT_LT(lhs, rhs) UNIFIERRAM_CHECK_CMP((lhs), (rhs), <, false)
#define EXPECT_LE(lhs, rhs) UNIFIERRAM_CHECK_CMP((lhs), (rhs), <=, false)
#define EXPECT_GT(lhs, rhs) UNIFIERRAM_CHECK_CMP((lhs), (rhs), >, false)
#define EXPECT_GE(lhs, rhs) UNIFIERRAM_CHECK_CMP((lhs), (rhs), >=, false)

#define ASSERT_EQ(lhs, rhs) UNIFIERRAM_CHECK_CMP((lhs), (rhs), ==, true)
#define ASSERT_NE(lhs, rhs) UNIFIERRAM_CHECK_CMP((lhs), (rhs), !=, true)
#define ASSERT_LT(lhs, rhs) UNIFIERRAM_CHECK_CMP((lhs), (rhs), <, true)
#define ASSERT_LE(lhs, rhs) UNIFIERRAM_CHECK_CMP((lhs), (rhs), <=, true)
#define ASSERT_GT(lhs, rhs) UNIFIERRAM_CHECK_CMP((lhs), (rhs), >, true)
#define ASSERT_GE(lhs, rhs) UNIFIERRAM_CHECK_CMP((lhs), (rhs), >=, true)

#define EXPECT_NEAR(lhs, rhs, absErr)                                                         \
    do {                                                                                      \
        const double lval = static_cast<double>(lhs);                                         \
        const double rval = static_cast<double>(rhs);                                         \
        const double diff = std::abs(lval - rval);                                            \
        if (diff > static_cast<double>(absErr)) {                                             \
            ::unifierram::test::RecordFailure(                                                \
                __FILE__, __LINE__, #lhs " ~= " #rhs,                                         \
                "diff=" + std::to_string(diff), false);                                       \
        }                                                                                     \
    } while (false)

#define UNIFIERRAM_DEFINE_TEST_MAIN()                                                         \
    int main() { return ::unifierram::test::RunAllTests(); }

#endif
