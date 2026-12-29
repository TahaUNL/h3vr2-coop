// Tiny test framework. Every folder under tests/ becomes one executable; tests/main.cpp is linked
// into each of them.
//   TEST(name) { ... }                        registers a test
//   TEST_CASE(fn, "label", args...)           registers fn(args...) under "label"
//   CHECK(cond) / CHECK_MSG(cond, fmt, ...)   records a failure and goes on
//   REQUIRE(cond) / REQUIRE_MSG(...)          records a failure and ends the test (throws)
//   CHECK_THROWS(statement, Type)             the statement must throw a Type
//   CHECK_EQ(a, b)                            like CHECK(a == b), prints both when they are numbers
// An exception that leaves a test is a failure of that test. Command line: --filter <substring>,
// --list, and any --name value a suite wants to read with testing::option("name").
#pragma once

#include <string>
#include <type_traits>
#include <vector>

namespace testing {

struct TestCase {
    const char* name;
    void (*fn)();
};

/// Thrown by REQUIRE after the failure was recorded.
struct Stop {};

std::vector<TestCase>& registry();
void report_failure(const char* file, int line, const char* expr, const std::string& message);
std::string format(const char* fmt, ...);
/// Value given on the command line as "--name value", or `fallback`.
const char* option(const char* name, const char* fallback = nullptr);
int failures();

struct Registrar {
    Registrar(const char* name, void (*fn)()) { registry().push_back({name, fn}); }
};

template <class T>
std::string show(const T& v) {
    if constexpr (std::is_enum_v<T>) return show(static_cast<std::underlying_type_t<T>>(v));
    else if constexpr (std::is_same_v<T, bool>) return v ? "true" : "false";
    else if constexpr (std::is_floating_point_v<T>) return format("%.9g", double(v));
    else if constexpr (std::is_integral_v<T> && std::is_signed_v<T>) return format("%lld", static_cast<long long>(v));
    else if constexpr (std::is_integral_v<T>) return format("%llu", static_cast<unsigned long long>(v));
    else if constexpr (std::is_pointer_v<T>) return format("%p", static_cast<const void*>(v));
    else if constexpr (std::is_convertible_v<T, std::string>) return "\"" + std::string(v) + "\"";
    else return "?";
}

template <class A, class B>
void check_eq(const A& a, const B& b, const char* file, int line, const char* expr) {
    if (!(a == b)) report_failure(file, line, expr, show(a) + " vs " + show(b));
}

}  // namespace testing

#define TESTING_CAT2(a, b) a##b
#define TESTING_CAT(a, b) TESTING_CAT2(a, b)

#define TEST(name)                                                         \
    static void name();                                                    \
    static ::testing::Registrar TESTING_CAT(test_reg_, name)(#name, name); \
    static void name()

#define TEST_CASE(fn, label, ...) \
    static ::testing::Registrar TESTING_CAT(test_case_, __COUNTER__)(label, [] { fn(__VA_ARGS__); })

#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) ::testing::report_failure(__FILE__, __LINE__, #cond, std::string()); \
    } while (0)

#define CHECK_MSG(cond, ...)                                                                               \
    do {                                                                                                   \
        if (!(cond)) ::testing::report_failure(__FILE__, __LINE__, #cond, ::testing::format(__VA_ARGS__)); \
    } while (0)

#define CHECK_EQ(a, b) ::testing::check_eq((a), (b), __FILE__, __LINE__, #a " == " #b)

#define REQUIRE(cond)                                                            \
    do {                                                                         \
        if (!(cond)) {                                                           \
            ::testing::report_failure(__FILE__, __LINE__, #cond, std::string()); \
            throw ::testing::Stop{};                                             \
        }                                                                        \
    } while (0)

#define REQUIRE_MSG(cond, ...)                                                                    \
    do {                                                                                          \
        if (!(cond)) {                                                                            \
            ::testing::report_failure(__FILE__, __LINE__, #cond, ::testing::format(__VA_ARGS__)); \
            throw ::testing::Stop{};                                                              \
        }                                                                                         \
    } while (0)

#define CHECK_THROWS(statement, Type)                                                                        \
    do {                                                                                                     \
        bool testing_thrown = false;                                                                         \
        try {                                                                                                \
            statement;                                                                                       \
        } catch (const Type&) {                                                                              \
            testing_thrown = true;                                                                           \
        }                                                                                                    \
        if (!testing_thrown) ::testing::report_failure(__FILE__, __LINE__, #statement, "did not throw " #Type); \
    } while (0)

#define CHECK_IN_RANGE(value, lo, hi)                                                                             \
    CHECK_MSG((value) >= (lo) && (value) <= (hi), "%s = %g not in [%g, %g]", #value, double(value), double(lo), \
              double(hi))
