#pragma once

#include <bloomtest/location.hpp>
#include <bloomtest/print.hpp>
#include <bloomtest/result.hpp>

#include <concepts>
#include <cmath>
#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeinfo>
#include <utility>

namespace bloom::test {

struct TestAborted {};

struct TestSkipped {
    std::string reason;
};

struct TestUnmet {
    std::string reason;
};

[[noreturn]] void skip(std::string reason, SourceLocation where = SourceLocation::current());

inline void skip_unless(bool condition, std::string_view reason,
                        SourceLocation where = SourceLocation::current()) {
    if (!condition) {
        skip(std::string(reason), where);
    }
}

[[noreturn]] void unmet(std::string reason, SourceLocation where = SourceLocation::current());

inline void unmet_unless(bool condition, std::string_view reason,
                         SourceLocation where = SourceLocation::current()) {
    if (!condition) {
        unmet(std::string(reason), where);
    }
}

namespace detail {

enum class Fatality : bool { Continue, Abort };

struct Captured {
    using Render = void (*)(std::string&, const void*);
    const void* left = nullptr;
    Render render_left = nullptr;
    const void* right = nullptr;
    Render render_right = nullptr;
    const void* result = nullptr;
    Render render_result = nullptr;
    const char* op = "";
    bool compared = false;

    std::string_view left_text;
    std::string_view right_text;
    bool text = false;

    bool staged_passed = false;
};

template <class T>
void render_value(std::string& out, const void* value) {
    bloom::test::print(out, *static_cast<const T*>(value));
}

template <class T>
constexpr Captured::Render renderer_for() noexcept {
    return &render_value<std::remove_cv_t<T>>;
}

class Decomposer {
public:
    Captured captured;
    std::uint64_t scratch = 0;  // storage for a bitwise sub-expression
};

class [[nodiscard]] Verdict {
public:
    constexpr Verdict(bool passed, Decomposer& decomposer) noexcept
        : passed_(passed), decomposer_(&decomposer) {}

    constexpr explicit operator bool() const noexcept {
        decomposer_->captured.staged_passed = passed_;
        return passed_;
    }
    constexpr bool passed() const noexcept { return passed_; }
    constexpr const Decomposer* decomposer() const noexcept { return decomposer_; }
    constexpr Verdict operator!() const noexcept { return Verdict{!passed_, *decomposer_}; }

private:
    bool passed_;
    Decomposer* decomposer_;
};

template <class T>
class [[nodiscard]] Operand {
public:
    using value_type = std::remove_cv_t<T>;

    constexpr Operand(Decomposer& decomposer, const value_type& value) noexcept
        : decomposer_(&decomposer), value_(&value) {}

    constexpr Decomposer& decomposer() const noexcept { return *decomposer_; }
    constexpr const value_type& value() const noexcept { return *value_; }
    constexpr explicit operator bool() const {
        stage_value();
        return static_cast<bool>(*value_);
    }
    constexpr Verdict operator!() const {
        stage_value();
        return Verdict{!static_cast<bool>(*value_), *decomposer_};
    }

private:

    constexpr void stage_value() const {
        auto& captured = decomposer_->captured;
        if (captured.left == nullptr) {
            captured.left = value_;
            captured.render_left = renderer_for<value_type>();
        } else {
            captured.result = value_;
            captured.render_result = renderer_for<value_type>();
        }
        captured.staged_passed = static_cast<bool>(*value_);
    }

    Decomposer* decomposer_;
    const value_type* value_;
};

template <class T>
constexpr Operand<std::remove_reference_t<T>> operator<=(Decomposer& decomposer, T&& value) noexcept {
    return Operand<std::remove_reference_t<T>>(decomposer, value);
}

template <class T>
constexpr std::string_view as_text(const T& value) {
    if constexpr (std::is_pointer_v<bare_t<T>>) {
        return bloom::test::detail::c_string_text(value);
    } else {
        return std::string_view(value);
    }
}

template <class L, class R>
constexpr bool compare_equal(const L& left, const R& right) {
    if constexpr (string_like<L> && string_like<R>) {
        return as_text(left) == as_text(right);
    } else if constexpr (std::is_arithmetic_v<L> && std::is_arithmetic_v<R>) {
        using common_t = std::common_type_t<L, R>;
        return static_cast<common_t>(left) == static_cast<common_t>(right);
    } else {
        return static_cast<bool>(left == right);
    }
}

template <class L, class R>
constexpr bool compare_less(const L& left, const R& right) {
    if constexpr (string_like<L> && string_like<R>) {
        return as_text(left) < as_text(right);
    } else if constexpr (std::is_arithmetic_v<L> && std::is_arithmetic_v<R>) {
        using common_t = std::common_type_t<L, R>;
        return static_cast<common_t>(left) < static_cast<common_t>(right);
    } else {
        return static_cast<bool>(left < right);
    }
}

template <class L, class R>
concept equality_comparable = requires(const L& left, const R& right) {
    { compare_equal(left, right) } -> std::convertible_to<bool>;
};

template <class L, class R>
concept less_comparable = requires(const L& left, const R& right) {
    { compare_less(left, right) } -> std::convertible_to<bool>;
};

template <class L, class R>
concept bitwise_comparable = std::is_integral_v<L> && std::is_integral_v<bare_t<R>>;

template <class L, class R>
constexpr Captured comparison_of(const Operand<L>& left, const R& right, const char* op) {
    Captured captured;
    captured.left = &left.value();
    captured.render_left = renderer_for<L>();
    captured.right = &right;
    captured.render_right = renderer_for<R>();
    captured.op = op;
    captured.compared = true;
    if constexpr (string_like<L> && string_like<R>) {
        captured.text = true;
        captured.left_text = as_text(left.value());
        captured.right_text = as_text(right);
    }
    return captured;
}

template <class L, class R>
constexpr Verdict stage(const Operand<L>& left, const R& right, const char* op, bool passed) {
    left.decomposer().captured = comparison_of(left, right, op);
    return Verdict{passed, left.decomposer()};
}

template <class L, class R>
Operand<std::common_type_t<L, bare_t<R>>> stage_bitwise(const Operand<L>& left, const R& right,
                                                        const char* op, char operation) {
    using value_t = std::common_type_t<L, bare_t<R>>;
    const value_t a = static_cast<value_t>(left.value());
    const value_t b = static_cast<value_t>(right);
    value_t value = 0;
    switch (operation) {
        case '&':
            value = a & b;
            break;
        case '|':
            value = a | b;
            break;
        default:
            value = a ^ b;
            break;
    }
    auto& decomposer = left.decomposer();
    auto* slot = std::construct_at(reinterpret_cast<value_t*>(&decomposer.scratch), value);
    decomposer.captured = comparison_of(left, right, op);
    decomposer.captured.result = slot;
    decomposer.captured.render_result = &render_value<value_t>;
    return Operand<value_t>(decomposer, *slot);
}

template <class L, class R>
    requires equality_comparable<L, R>
[[nodiscard]] constexpr Verdict operator==(Operand<L>&& left, const R& right) {
    return stage(left, right, "==", compare_equal(left.value(), right));
}

template <class L, class R>
    requires equality_comparable<L, R>
[[nodiscard]] constexpr Verdict operator!=(Operand<L>&& left, const R& right) {
    return stage(left, right, "!=", !compare_equal(left.value(), right));
}

template <class L, class R>
    requires less_comparable<L, R>
[[nodiscard]] constexpr Verdict operator<(Operand<L>&& left, const R& right) {
    return stage(left, right, "<", compare_less(left.value(), right));
}

template <class L, class R>
    requires less_comparable<L, R>
[[nodiscard]] constexpr Verdict operator>=(Operand<L>&& left, const R& right) {
    return stage(left, right, ">=", !compare_less(left.value(), right));
}

template <class L, class R>
    requires less_comparable<R, L>
[[nodiscard]] constexpr Verdict operator>(Operand<L>&& left, const R& right) {
    return stage(left, right, ">", compare_less(right, left.value()));
}

template <class L, class R>
    requires less_comparable<R, L>
[[nodiscard]] constexpr Verdict operator<=(Operand<L>&& left, const R& right) {
    return stage(left, right, "<=", !compare_less(right, left.value()));
}

template <class L, class R>
    requires bitwise_comparable<L, R>
[[nodiscard]] Operand<std::common_type_t<L, bare_t<R>>> operator&(Operand<L>&& left, const R& right) {
    return stage_bitwise(left, right, "&", '&');
}

template <class L, class R>
    requires bitwise_comparable<L, R>
[[nodiscard]] Operand<std::common_type_t<L, bare_t<R>>> operator|(Operand<L>&& left, const R& right) {
    return stage_bitwise(left, right, "|", '|');
}

template <class L, class R>
    requires bitwise_comparable<L, R>
[[nodiscard]] Operand<std::common_type_t<L, bare_t<R>>> operator^(Operand<L>&& left, const R& right) {
    return stage_bitwise(left, right, "^", '^');
}

void assert_verdict(bool passed, const Decomposer& staged, const char* expression, const char* macro_name,
                    const SourceLocation& where, Fatality fatality);

void assert_contains(std::string_view text, std::string_view part, bool expected_present,
                     const char* expression, const char* macro_name, const SourceLocation& where,
                     Fatality fatality);

void assert_matches(std::string_view text, std::string_view pattern, bool expected_match,
                    const char* expression, const char* macro_name, const SourceLocation& where,
                    Fatality fatality);

void record_near(double left, double right, double tolerance, const char* left_text,
                 const char* right_text, const char* tolerance_text, const char* macro_name,
                 const SourceLocation& where, Fatality fatality);

template <class A, class B, class E>
void assert_near(const A& left, const B& right, const E& tolerance, const char* left_text,
                 const char* right_text, const char* tolerance_text, const char* macro_name,
                 const SourceLocation& where, Fatality fatality) {
    static_assert(std::is_arithmetic_v<A> && std::is_arithmetic_v<B> && std::is_arithmetic_v<E>,
                  "BLOOMTEST_*_NEAR takes numbers");
    record_near(static_cast<double>(left), static_cast<double>(right), static_cast<double>(tolerance),
                left_text, right_text, tolerance_text, macro_name, where, fatality);
}

struct Thrown {
    bool threw = false;
    const std::type_info* type = nullptr;
    std::string what;
    std::exception_ptr pending;
};

template <class Body>
Thrown observe_throws(Body&& body) {
    Thrown thrown;
    try {
        body();
    } catch (const TestAborted&) {
        throw;
    } catch (const TestSkipped&) {
        throw;
    } catch (const TestUnmet&) {
        throw;
    } catch (const std::exception& error) {
        thrown.threw = true;
        thrown.type = &typeid(error);
        thrown.what = error.what();
        thrown.pending = std::current_exception();
    } catch (...) {
        thrown.threw = true;
        thrown.pending = std::current_exception();
    }
    return thrown;
}

template <class Exception>
bool is_a(const std::exception_ptr& pending) {
    if (!pending) {
        return false;
    }
    try {
        std::rethrow_exception(pending);
    } catch (const Exception&) {
        return true;
    } catch (...) {
        return false;
    }
}

void record_throws(const Thrown& thrown, bool passed, std::string_view expectation,
                   const char* expression, const char* macro_name, const SourceLocation& where,
                   Fatality fatality);

template <class Body>
void assert_throws(Body&& body, const char* expression, const char* macro_name,
                   const SourceLocation& where, Fatality fatality) {
    const Thrown thrown = observe_throws(body);
    record_throws(thrown, thrown.threw, "an exception", expression, macro_name, where, fatality);
}

template <class Exception, class Body>
void assert_throws_as(Body&& body, const char* expression, const char* macro_name,
                      const SourceLocation& where, Fatality fatality) {
    const Thrown thrown = observe_throws(body);
    record_throws(thrown, is_a<Exception>(thrown.pending), "an exception of type " + type_name(typeid(Exception)),
                  expression, macro_name, where, fatality);
}

template <class Body>
void assert_throws_with(Body&& body, std::string_view expected, const char* expression,
                        const char* macro_name, const SourceLocation& where, Fatality fatality) {
    const Thrown thrown = observe_throws(body);
    record_throws(thrown, thrown.threw && thrown.what == expected,
                  "what() equal to " + to_string(expected), expression, macro_name, where, fatality);
}

void assert_throws_matches(const Thrown& thrown, bool of_type, std::string expected_type,
                           std::string_view pattern, const char* expression, const char* macro_name,
                           const SourceLocation& where, Fatality fatality);

template <class Exception, class Body>
void assert_throws_matches(Body&& body, std::string_view pattern, const char* expression,
                           const char* macro_name, const SourceLocation& where, Fatality fatality) {
    const Thrown thrown = observe_throws(body);
    assert_throws_matches(thrown, is_a<Exception>(thrown.pending), type_name(typeid(Exception)), pattern,
                          expression, macro_name, where, fatality);
}

template <class Body>
void assert_no_throw(Body&& body, const char* expression, const char* macro_name,
                     const SourceLocation& where, Fatality fatality) {
    const Thrown thrown = observe_throws(body);
    record_throws(thrown, !thrown.threw, "no exception", expression, macro_name, where, fatality);
}

}
}

#define BLOOMTEST_STRINGIFY(...) #__VA_ARGS__

// The assertion chain is a comparison inside a comparison; GCC warns on exactly that.
#if defined(__GNUC__)
#define BLOOMTEST_IGNORE_COMPARISON_WARNINGS \
    _Pragma("GCC diagnostic push") \
    _Pragma("GCC diagnostic ignored \"-Wparentheses\"")
#define BLOOMTEST_RESTORE_DIAGNOSTICS _Pragma("GCC diagnostic pop")
#else
#define BLOOMTEST_IGNORE_COMPARISON_WARNINGS
#define BLOOMTEST_RESTORE_DIAGNOSTICS
#endif

#define BLOOMTEST_CHECK(...)  \
    [&] {  \
        BLOOMTEST_IGNORE_COMPARISON_WARNINGS  \
        ::bloom::test::detail::Decomposer bloomtest_decomposer_;  \
        ::bloom::test::detail::assert_verdict(  \
            static_cast<bool>((bloomtest_decomposer_ <= __VA_ARGS__)), bloomtest_decomposer_,  \
            BLOOMTEST_STRINGIFY(__VA_ARGS__), "BLOOMTEST_CHECK",  \
            ::bloom::test::SourceLocation::current(),  \
            ::bloom::test::detail::Fatality::Continue);  \
        BLOOMTEST_RESTORE_DIAGNOSTICS  \
    }()

#define BLOOMTEST_REQUIRE(...)  \
    [&] {  \
        BLOOMTEST_IGNORE_COMPARISON_WARNINGS  \
        ::bloom::test::detail::Decomposer bloomtest_decomposer_;  \
        ::bloom::test::detail::assert_verdict(  \
            static_cast<bool>((bloomtest_decomposer_ <= __VA_ARGS__)), bloomtest_decomposer_,  \
            BLOOMTEST_STRINGIFY(__VA_ARGS__), "BLOOMTEST_REQUIRE",  \
            ::bloom::test::SourceLocation::current(),  \
            ::bloom::test::detail::Fatality::Abort);  \
        BLOOMTEST_RESTORE_DIAGNOSTICS  \
    }()

#define BLOOMTEST_CHECK_FALSE(...)  \
    [&] {  \
        BLOOMTEST_IGNORE_COMPARISON_WARNINGS  \
        ::bloom::test::detail::Decomposer bloomtest_decomposer_;  \
        ::bloom::test::detail::assert_verdict(  \
            static_cast<bool>(!(bloomtest_decomposer_ <= __VA_ARGS__)), bloomtest_decomposer_,  \
            BLOOMTEST_STRINGIFY(__VA_ARGS__), "BLOOMTEST_CHECK_FALSE",  \
            ::bloom::test::SourceLocation::current(),  \
            ::bloom::test::detail::Fatality::Continue);  \
        BLOOMTEST_RESTORE_DIAGNOSTICS  \
    }()

#define BLOOMTEST_REQUIRE_FALSE(...)  \
    [&] {  \
        BLOOMTEST_IGNORE_COMPARISON_WARNINGS  \
        ::bloom::test::detail::Decomposer bloomtest_decomposer_;  \
        ::bloom::test::detail::assert_verdict(  \
            static_cast<bool>(!(bloomtest_decomposer_ <= __VA_ARGS__)), bloomtest_decomposer_,  \
            BLOOMTEST_STRINGIFY(__VA_ARGS__), "BLOOMTEST_REQUIRE_FALSE",  \
            ::bloom::test::SourceLocation::current(),  \
            ::bloom::test::detail::Fatality::Abort);  \
        BLOOMTEST_RESTORE_DIAGNOSTICS  \
    }()

#define BLOOMTEST_CHECK_NEAR(left, right, tolerance)                                           \
    ::bloom::test::detail::assert_near(                                                        \
        (left), (right), (tolerance), #left, #right, #tolerance, "BLOOMTEST_CHECK_NEAR",       \
        ::bloom::test::SourceLocation::current(), ::bloom::test::detail::Fatality::Continue)

#define BLOOMTEST_REQUIRE_NEAR(left, right, tolerance)                                         \
    ::bloom::test::detail::assert_near(                                                        \
        (left), (right), (tolerance), #left, #right, #tolerance, "BLOOMTEST_REQUIRE_NEAR",     \
        ::bloom::test::SourceLocation::current(), ::bloom::test::detail::Fatality::Abort)

#define BLOOMTEST_CHECK_CONTAINS(text, part)                                                   \
    ::bloom::test::detail::assert_contains(                                                    \
        (text), (part), true, BLOOMTEST_STRINGIFY(text) " contains " BLOOMTEST_STRINGIFY(part), \
        "BLOOMTEST_CHECK_CONTAINS", ::bloom::test::SourceLocation::current(),                  \
        ::bloom::test::detail::Fatality::Continue)

#define BLOOMTEST_REQUIRE_CONTAINS(text, part)                                                 \
    ::bloom::test::detail::assert_contains(                                                    \
        (text), (part), true, BLOOMTEST_STRINGIFY(text) " contains " BLOOMTEST_STRINGIFY(part), \
        "BLOOMTEST_REQUIRE_CONTAINS", ::bloom::test::SourceLocation::current(),                \
        ::bloom::test::detail::Fatality::Abort)

#define BLOOMTEST_CHECK_EXCLUDES(text, part)                                                   \
    ::bloom::test::detail::assert_contains(                                                    \
        (text), (part), false, BLOOMTEST_STRINGIFY(text) " excludes " BLOOMTEST_STRINGIFY(part), \
        "BLOOMTEST_CHECK_EXCLUDES", ::bloom::test::SourceLocation::current(),                  \
        ::bloom::test::detail::Fatality::Continue)

#define BLOOMTEST_REQUIRE_EXCLUDES(text, part)                                                 \
    ::bloom::test::detail::assert_contains(                                                    \
        (text), (part), false, BLOOMTEST_STRINGIFY(text) " excludes " BLOOMTEST_STRINGIFY(part), \
        "BLOOMTEST_REQUIRE_EXCLUDES", ::bloom::test::SourceLocation::current(),                \
        ::bloom::test::detail::Fatality::Abort)

#define BLOOMTEST_CHECK_MATCHES(text, pattern)                                                 \
    ::bloom::test::detail::assert_matches(                                                     \
        (text), (pattern), true, BLOOMTEST_STRINGIFY(text) " matches " BLOOMTEST_STRINGIFY(pattern), \
        "BLOOMTEST_CHECK_MATCHES", ::bloom::test::SourceLocation::current(),                   \
        ::bloom::test::detail::Fatality::Continue)

#define BLOOMTEST_REQUIRE_MATCHES(text, pattern)                                               \
    ::bloom::test::detail::assert_matches(                                                     \
        (text), (pattern), true, BLOOMTEST_STRINGIFY(text) " matches " BLOOMTEST_STRINGIFY(pattern), \
        "BLOOMTEST_REQUIRE_MATCHES", ::bloom::test::SourceLocation::current(),                 \
        ::bloom::test::detail::Fatality::Abort)

#define BLOOMTEST_CHECK_THROWS(...)                                                            \
    ::bloom::test::detail::assert_throws(                                                      \
        [&] { static_cast<void>(__VA_ARGS__); }, BLOOMTEST_STRINGIFY(__VA_ARGS__),             \
        "BLOOMTEST_CHECK_THROWS", ::bloom::test::SourceLocation::current(),                    \
        ::bloom::test::detail::Fatality::Continue)

#define BLOOMTEST_REQUIRE_THROWS(...)                                                          \
    ::bloom::test::detail::assert_throws(                                                      \
        [&] { static_cast<void>(__VA_ARGS__); }, BLOOMTEST_STRINGIFY(__VA_ARGS__),             \
        "BLOOMTEST_REQUIRE_THROWS", ::bloom::test::SourceLocation::current(),                  \
        ::bloom::test::detail::Fatality::Abort)

#define BLOOMTEST_CHECK_THROWS_AS(expression, ExceptionType)                                   \
    ::bloom::test::detail::assert_throws_as<ExceptionType>(                                    \
        [&] { static_cast<void>((expression)); }, #expression, "BLOOMTEST_CHECK_THROWS_AS",     \
        ::bloom::test::SourceLocation::current(), ::bloom::test::detail::Fatality::Continue)

#define BLOOMTEST_REQUIRE_THROWS_AS(expression, ExceptionType)                                 \
    ::bloom::test::detail::assert_throws_as<ExceptionType>(                                    \
        [&] { static_cast<void>((expression)); }, #expression, "BLOOMTEST_REQUIRE_THROWS_AS",   \
        ::bloom::test::SourceLocation::current(), ::bloom::test::detail::Fatality::Abort)

#define BLOOMTEST_CHECK_THROWS_WITH(expression, message)                                       \
    ::bloom::test::detail::assert_throws_with(                                                 \
        [&] { static_cast<void>((expression)); }, (message), #expression,                      \
        "BLOOMTEST_CHECK_THROWS_WITH", ::bloom::test::SourceLocation::current(),               \
        ::bloom::test::detail::Fatality::Continue)

#define BLOOMTEST_REQUIRE_THROWS_WITH(expression, message)                                     \
    ::bloom::test::detail::assert_throws_with(                                                 \
        [&] { static_cast<void>((expression)); }, (message), #expression,                      \
        "BLOOMTEST_REQUIRE_THROWS_WITH", ::bloom::test::SourceLocation::current(),             \
        ::bloom::test::detail::Fatality::Abort)

#define BLOOMTEST_CHECK_THROWS_MATCHES(expression, ExceptionType, pattern)                     \
    ::bloom::test::detail::assert_throws_matches<ExceptionType>(                               \
        [&] { static_cast<void>((expression)); }, (pattern), #expression,                      \
        "BLOOMTEST_CHECK_THROWS_MATCHES", ::bloom::test::SourceLocation::current(),            \
        ::bloom::test::detail::Fatality::Continue)

#define BLOOMTEST_REQUIRE_THROWS_MATCHES(expression, ExceptionType, pattern)                   \
    ::bloom::test::detail::assert_throws_matches<ExceptionType>(                               \
        [&] { static_cast<void>((expression)); }, (pattern), #expression,                      \
        "BLOOMTEST_REQUIRE_THROWS_MATCHES", ::bloom::test::SourceLocation::current(),          \
        ::bloom::test::detail::Fatality::Abort)

#define BLOOMTEST_CHECK_NOTHROW(...)                                                           \
    ::bloom::test::detail::assert_no_throw(                                                    \
        [&] { static_cast<void>(__VA_ARGS__); }, BLOOMTEST_STRINGIFY(__VA_ARGS__),             \
        "BLOOMTEST_CHECK_NOTHROW", ::bloom::test::SourceLocation::current(),                   \
        ::bloom::test::detail::Fatality::Continue)

#define BLOOMTEST_REQUIRE_NOTHROW(...)                                                         \
    ::bloom::test::detail::assert_no_throw(                                                    \
        [&] { static_cast<void>(__VA_ARGS__); }, BLOOMTEST_STRINGIFY(__VA_ARGS__),             \
        "BLOOMTEST_REQUIRE_NOTHROW", ::bloom::test::SourceLocation::current(),                 \
        ::bloom::test::detail::Fatality::Abort)
