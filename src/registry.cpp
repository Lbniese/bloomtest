#include <bloomtest/registry.hpp>

#include <algorithm>

namespace bloom::test {

Registry& Registry::global() {
    static Registry registry;
    return registry;
}

void Registry::add(TestInfo info, std::function<void()> invoke) {
    const std::scoped_lock lock(mutex_);
    if (registration_closed_) {
        throw std::logic_error("test registration is closed");
    }
    cases_.push_back(TestCase{std::move(info), std::move(invoke)});
}

void Registry::add_init(Hook hook) {
    const std::scoped_lock lock(mutex_);
    if (init_started_) {
        throw std::logic_error("init hook registration has already started");
    }
    init_.push_back(std::move(hook));
}

void Registry::add_before_suite(std::string suite, Hook hook) {
    const std::scoped_lock lock(mutex_);
    if (registration_closed_) {
        throw std::logic_error("suite hook registration is closed");
    }
    hooks_for(suite).before.push_back(std::move(hook));
}

void Registry::add_after_suite(std::string suite, Hook hook) {
    const std::scoped_lock lock(mutex_);
    if (registration_closed_) {
        throw std::logic_error("suite hook registration is closed");
    }
    hooks_for(suite).after.push_back(std::move(hook));
}

const std::vector<TestCase>& Registry::cases() const {
    const std::scoped_lock lock(mutex_);
    return cases_;
}

const TestInfo& Registry::hook_info(std::string_view suite, std::string_view label) {
    const std::scoped_lock lock(mutex_);
    for (const TestInfo& info : hook_infos_) {
        if (info.suite == suite && info.name == label) {
            return info;
        }
    }
    TestInfo info;
    info.suite = std::string(suite);
    info.name = std::string(label);
    info.id = make_test_id(suite, label);
    hook_infos_.push_back(std::move(info));
    return hook_infos_.back();
}

void Registry::run_init_hooks_once() {
    const std::vector<Hook>* pending = nullptr;
    {
        const std::scoped_lock lock(mutex_);
        if (initializing_) {
            throw std::logic_error("init hooks are already running");
        }
        if (initialized_) {
            if (init_failure_) {
                std::rethrow_exception(init_failure_);
            }
            return;
        }
        init_started_ = true;
        initializing_ = true;
        pending = &init_;
    }
    try {
        for (const Hook& hook : *pending) {
            hook();
        }
    } catch (...) {
        const std::exception_ptr failure = std::current_exception();
        {
            const std::scoped_lock lock(mutex_);
            init_failure_ = failure;
            initializing_ = false;
            initialized_ = true;
        }
        std::rethrow_exception(failure);
    }
    {
        const std::scoped_lock lock(mutex_);
        initializing_ = false;
        initialized_ = true;
    }
}

void Registry::close_registration() {
    const std::scoped_lock lock(mutex_);
    if (!initialized_ || init_failure_) {
        throw std::logic_error("registration can close only after successful init hooks");
    }
    registration_closed_ = true;
}

const std::vector<Registry::Hook>& Registry::init_hooks() const {
    const std::scoped_lock lock(mutex_);
    return init_;
}

const std::vector<Registry::Hook>& Registry::before_suite(std::string_view suite) const {
    const std::scoped_lock lock(mutex_);
    static const std::vector<Hook> none;
    const SuiteHooks* hooks = find(suite);
    return hooks != nullptr ? hooks->before : none;
}

const std::vector<Registry::Hook>& Registry::after_suite(std::string_view suite) const {
    const std::scoped_lock lock(mutex_);
    static const std::vector<Hook> none;
    const SuiteHooks* hooks = find(suite);
    return hooks != nullptr ? hooks->after : none;
}

std::vector<std::string> Registry::hooked_suites() const {
    const std::scoped_lock lock(mutex_);
    std::vector<std::string> suites;
    for (const SuiteHooks& hooks : suites_) {
        suites.push_back(hooks.suite);
    }
    return suites;
}

Registry::SuiteHooks& Registry::hooks_for(std::string_view suite) {
    for (SuiteHooks& hooks : suites_) {
        if (hooks.suite == suite) {
            return hooks;
        }
    }
    suites_.push_back(SuiteHooks{std::string(suite), {}, {}});
    return suites_.back();
}

const Registry::SuiteHooks* Registry::find(std::string_view suite) const {
    const auto found = std::find_if(suites_.begin(), suites_.end(),
                                    [suite](const SuiteHooks& hooks) { return hooks.suite == suite; });
    return found != suites_.end() ? &*found : nullptr;
}

}
