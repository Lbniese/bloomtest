#pragma once

#include <chrono>
#include <functional>

namespace bloom::test {

using Clock = std::chrono::steady_clock;

Clock::time_point now() noexcept;

void sleep_for(std::chrono::milliseconds duration);

bool poll_until(const std::function<bool()>& condition, std::chrono::milliseconds timeout,
                std::chrono::milliseconds interval = std::chrono::milliseconds(10));

}
