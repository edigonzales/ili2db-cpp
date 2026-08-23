#pragma once

// Minimal dependency-free test harness for ili2db-cpp unit tests.
//
// Deliberately not a third-party framework (00-scope-and-principles.md §7):
// each test is a small executable registered with add_test. A failing
// assertion prints file/line and continues so that one run reports all
// failures.

#include <cstdio>
#include <cstddef>
#include <exception>
#include <string>
#include <type_traits>

namespace ili2db {
namespace test {

struct TestContext final {
    int failures = 0;
    int checks = 0;
};

inline int exitCode(const TestContext& context) {
    if (context.failures == 0) {
        std::printf("PASS (%d checks)\n", context.checks);
        return 0;
    }
    std::fprintf(stderr, "FAILED: %d of %d checks\n", context.failures,
                 context.checks);
    return 1;
}

} // namespace test
} // namespace ili2db

#define TEST_CHECK(context, condition)                                        \
    do {                                                                      \
        ++(context).checks;                                                   \
        if (!(condition)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__,      \
                         #condition);                                         \
            ++(context).failures;                                             \
        }                                                                     \
    } while (0)

#define TEST_CHECK_EQ(context, actual, expected)                              \
    do {                                                                      \
        ++(context).checks;                                                   \
        if (!((actual) == (expected))) {                                      \
            std::fprintf(stderr,                                              \
                         "FAIL %s:%d: %s == %s\n  actual:   %s\n  "          \
                         "expected: %s\n",                                    \
                         __FILE__, __LINE__, #actual, #expected,              \
                         ::ili2db::test::detail::show(actual).c_str(),        \
                         ::ili2db::test::detail::show(expected).c_str());     \
            ++(context).failures;                                             \
        }                                                                     \
    } while (0)

#define TEST_CHECK_THROWS_AS(context, expression, exceptionType)              \
    do {                                                                      \
        ++(context).checks;                                                   \
        bool _ili2db_threw = false;                                           \
        try {                                                                 \
            (void)(expression);                                               \
        } catch (const exceptionType&) {                                      \
            _ili2db_threw = true;                                             \
        } catch (const std::exception& _ili2db_unexpected) {                  \
            std::fprintf(stderr,                                              \
                         "FAIL %s:%d: %s threw unexpected exception: %s\n",   \
                         __FILE__, __LINE__, #expression,                     \
                         _ili2db_unexpected.what());                          \
            ++(context).failures;                                             \
            _ili2db_threw = true;                                             \
        }                                                                     \
        if (!_ili2db_threw) {                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s did not throw %s\n",         \
                         __FILE__, __LINE__, #expression, #exceptionType);    \
            ++(context).failures;                                             \
        }                                                                     \
    } while (0)

namespace ili2db {
namespace test {
namespace detail {

inline std::string show(const std::string& value) { return value; }

inline std::string show(const char* value) {
    return value != nullptr ? std::string(value) : std::string("(null)");
}

inline std::string show(bool value) { return value ? "true" : "false"; }

template <typename T,
          typename std::enable_if<std::is_arithmetic<T>::value, int>::type = 0>
inline std::string show(T value) {
    return std::to_string(value);
}

inline std::string show(const void* value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%p", value);
    return std::string(buffer);
}

} // namespace detail
} // namespace test
} // namespace ili2db
