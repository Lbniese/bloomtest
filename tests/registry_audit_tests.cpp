#include "selftest.hpp"

#include <condition_variable>
#include <mutex>
#include <thread>

using namespace bloom::test;

BLOOMTEST("registry-audit", "overlapping init is rejected and init registration closes") {
    Registry registry;
    std::mutex mutex;
    std::condition_variable changed;
    bool entered = false;
    bool release = false;
    int calls = 0;
    bool reentrant_rejected = false;
    registry.add_init([&] {
        std::unique_lock lock(mutex);
        ++calls;
        entered = true;
        changed.notify_all();
        changed.wait(lock, [&] { return release; });
    });
    registry.add_init([&] {
        try {
            registry.run_init_hooks_once();
        } catch (const std::logic_error&) {
            reentrant_rejected = true;
        }
    });

    std::exception_ptr first_failure;
    std::thread initializing([&] {
        try {
            registry.run_init_hooks_once();
        } catch (...) {
            first_failure = std::current_exception();
        }
    });
    {
        std::unique_lock lock(mutex);
        changed.wait(lock, [&] { return entered; });
    }

    bool overlap_rejected = false;
    try {
        registry.run_init_hooks_once();
    } catch (const std::logic_error&) {
        overlap_rejected = true;
    }
    bool late_init_rejected = false;
    try {
        registry.add_init([] {});
    } catch (const std::logic_error&) {
        late_init_rejected = true;
    }
    {
        const std::scoped_lock lock(mutex);
        release = true;
    }
    changed.notify_all();
    initializing.join();

    BLOOMTEST_CHECK(overlap_rejected);
    BLOOMTEST_CHECK(reentrant_rejected);
    BLOOMTEST_CHECK(late_init_rejected);
    BLOOMTEST_CHECK(calls == 1);
    BLOOMTEST_CHECK(first_failure == nullptr);
    registry.run_init_hooks_once();
    BLOOMTEST_CHECK(calls == 1);
}

BLOOMTEST("registry-audit", "registration closes before test bodies run") {
    Registry registry;
    int rejected = 0;
    TestInfo info;
    info.suite = "mutate";
    info.name = "test";
    info.id = make_test_id(info.suite, info.name);
    registry.add(info, [&] {
        try {
            TestInfo late;
            late.id = "mutate/late";
            registry.add(late, [] {});
        } catch (const std::logic_error&) {
            ++rejected;
        }
        try {
            registry.add_init([] {});
        } catch (const std::logic_error&) {
            ++rejected;
        }
        try {
            registry.add_before_suite("late", [] {});
        } catch (const std::logic_error&) {
            ++rejected;
        }
        try {
            registry.add_after_suite("late", [] {});
        } catch (const std::logic_error&) {
            ++rejected;
        }
    });
    registry.run_init_hooks_once();
    registry.close_registration();
    bool late_init_rejected = false;
    try {
        registry.add_init([] {});
    } catch (const std::logic_error&) {
        late_init_rejected = true;
    }

    RunOptions options;
    options.handle_signals = false;
    const RunResult result = run(options, registry);
    BLOOMTEST_CHECK(result.exit_code == exit_code::success);
    BLOOMTEST_CHECK(rejected == 4);
    BLOOMTEST_CHECK(late_init_rejected);
}
