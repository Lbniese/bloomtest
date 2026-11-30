#include <bloomtest/support/time.hpp>

#include <thread>

namespace bloom::test {

Clock::time_point now() noexcept {
    return Clock::now();
}

void sleep_for(std::chrono::milliseconds duration) {
    std::this_thread::sleep_for(duration);
}

bool poll_until(const std::function<bool()>& condition, std::chrono::milliseconds timeout,
                std::chrono::milliseconds interval) {
    const Clock::time_point deadline = Clock::now() + timeout;
    for (;;) {
        if (condition()) {
            return true;
        }
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now());
        if (remaining <= std::chrono::milliseconds::zero()) {
            return false;
        }
        sleep_for(interval < remaining ? interval : remaining);
    }
}

}
