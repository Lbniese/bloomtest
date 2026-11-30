#pragma once

#include <bloomtest/assertions.hpp>
#include <bloomtest/registry.hpp>
#include <bloomtest/reporter.hpp>
#include <bloomtest/result.hpp>

#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace bloom::test::detail {

class Hub : public Reporter {
public:
    void add(Reporter* reporter) { reporters_.push_back(reporter); }

    void run_started(const RunStarted& started) override {
        dispatch([&](Reporter& reporter) { reporter.run_started(started); });
    }
    void test_started(const TestInfo& info) override {
        dispatch([&](Reporter& reporter) { reporter.test_started(info); });
    }
    void message(const Message& message) override {
        dispatch([&](Reporter& reporter) { reporter.message(message); });
    }
    void test_ended(const TestResult& result) override {
        dispatch([&](Reporter& reporter) { reporter.test_ended(result); });
    }
    void run_ended(const RunStarted& started, const Summary& summary,
                   const std::vector<TestResult>& results) override {
        dispatch([&](Reporter& reporter) { reporter.run_ended(started, summary, results); });
    }
    void rethrow_failure() const {
        const std::scoped_lock lock(mutex_);
        if (failure_) {
            std::rethrow_exception(failure_);
        }
    }

private:
    template <class Callback>
    void dispatch(Callback callback) {
        const std::scoped_lock lock(mutex_);
        if (failure_) {
            return;
        }
        try {
            for (Reporter* reporter : reporters_) {
                callback(*reporter);
            }
        } catch (...) {
            failure_ = std::current_exception();
        }
    }
    mutable std::recursive_mutex mutex_;
    std::exception_ptr failure_;
    std::vector<Reporter*> reporters_;
};

class Recorder {
public:

    void begin(TestResult& result, Hub& hub, bool keep_temp);
    void end();

    bool active() const noexcept { return result_ != nullptr; }
    const TestInfo* test() const noexcept;

    void record(Assertion record, Fatality fatality);
    void message(Message message);

private:
    struct Session {
        TestResult* result = nullptr;
        Hub* hub = nullptr;
    };

    mutable std::mutex mutex_;
    std::vector<Session> outer_;
    TestResult* result_ = nullptr;
    Hub* hub_ = nullptr;
};

Recorder& recorder();

}
