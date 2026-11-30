#pragma once

#include <bloomtest/location.hpp>
#include <bloomtest/print.hpp>
#include <bloomtest/test_info.hpp>

#include <deque>
#include <exception>
#include <functional>
#include <iterator>
#include <stdexcept>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace bloom::test {

struct TestCase {
    TestInfo info;
    std::function<void()> invoke;
};

class Registry {
public:
    using Hook = std::function<void()>;

    static Registry& global();

    void add(TestInfo info, std::function<void()> invoke);

    void add_init(Hook hook);

    void run_init_hooks_once();

    void close_registration();

    void add_before_suite(std::string suite, Hook hook);
    void add_after_suite(std::string suite, Hook hook);

    const std::vector<TestCase>& cases() const;
    const std::vector<Hook>& init_hooks() const;

    // A deque keeps earlier elements at a stable address when a new hook is added.
    const TestInfo& hook_info(std::string_view suite, std::string_view label);
    const std::vector<Hook>& before_suite(std::string_view suite) const;
    const std::vector<Hook>& after_suite(std::string_view suite) const;

    std::vector<std::string> hooked_suites() const;

private:
    struct SuiteHooks {
        std::string suite;
        std::vector<Hook> before;
        std::vector<Hook> after;
    };
    SuiteHooks& hooks_for(std::string_view suite);
    const SuiteHooks* find(std::string_view suite) const;

    std::deque<TestInfo> hook_infos_;

    mutable std::mutex mutex_;
    bool init_started_ = false;
    bool initializing_ = false;
    bool initialized_ = false;
    bool registration_closed_ = false;
    std::exception_ptr init_failure_;
    std::vector<TestCase> cases_;
    std::vector<Hook> init_;
    std::vector<SuiteHooks> suites_;
};

namespace detail {

inline TestInfo make_info(std::string_view suite, std::string_view name, SourceLocation where) {
    TestInfo info;
    info.suite = suite;
    info.name = name;
    info.id = make_test_id(suite, name);
    info.where = where;
    return info;
}

class CaseRegistrar {
public:
    CaseRegistrar(std::string_view suite, std::string_view name, SourceLocation where, void (*body)()) {
        Registry::global().add(make_info(suite, name, where), [body] { body(); });
    }
};

}

template <class T>
struct NameOf {};

namespace detail {
template <class T>
std::optional<std::string> canonical_parameter_name(const T& element) {
    using U = bare_t<T>;
    if constexpr (std::is_arithmetic_v<U> || std::is_enum_v<U> || std::is_same_v<U, std::nullptr_t>) {
        return to_string(element);
    } else if constexpr (string_like<U>) {
        return to_string(element);
    } else {
        return std::nullopt;
    }
}

template <class T>
std::optional<std::string> explicit_parameter_name(const T& element) {
    if constexpr (requires { NameOf<bare_t<T>>::name(element); }) {
        return std::string(NameOf<bare_t<T>>::name(element));
    } else {
        return std::nullopt;
    }
}

template <class T>
std::vector<std::string> parameter_labels(const std::vector<T>& values) {
    std::set<std::string> explicit_names;
    std::vector<std::string> labels;
    labels.reserve(values.size());
    for (std::size_t index = 0; index < values.size(); ++index) {
        const T element = values[index];
        const auto explicit_name = explicit_parameter_name(element);
        if (explicit_name && !explicit_names.insert(*explicit_name).second) {
            throw std::invalid_argument("duplicate explicit parameter identity: " + *explicit_name);
        }
        const auto value_name = explicit_name ? explicit_name : canonical_parameter_name(element);
        labels.push_back(value_name ? "[" + *value_name + "]"
                                    : "[" + std::to_string(index) + "]");
    }
    return labels;
}
}

namespace detail {

template <class Range>
class ParamRegistrar {
public:
    using param_type = std::ranges::range_value_t<Range>;

    template <class Param>
    ParamRegistrar(std::string_view suite, std::string_view name, SourceLocation where,
                   const Range& range, void (*body)(Param)) {
        static_assert(std::is_invocable_v<decltype(body), const param_type&>,
                      "the body's parameter must accept const range_value_t<Range>&");
        using values_t = std::vector<param_type>;
        auto owner = std::make_shared<values_t>(std::begin(range), std::end(range));
        const std::vector<std::string> labels = parameter_labels(*owner);
        for (std::size_t index = 0; index < owner->size(); ++index) {
            Registry::global().add(make_info(suite, std::string(name) + labels[index], where),
                                   [owner, index, body] { body((*owner)[index]); });
        }
    }
};

class InitRegistrar {
public:
    explicit InitRegistrar(void (*hook)()) { Registry::global().add_init(hook); }
};

class BeforeSuiteRegistrar {
public:
    BeforeSuiteRegistrar(std::string_view suite, void (*hook)()) {
        Registry::global().add_before_suite(std::string(suite), hook);
    }
};

class AfterSuiteRegistrar {
public:
    AfterSuiteRegistrar(std::string_view suite, void (*hook)()) {
        Registry::global().add_after_suite(std::string(suite), hook);
    }
};

}
}
