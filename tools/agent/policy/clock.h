// SPDX-License-Identifier: GPL-3.0-or-later
//
// Monotonic time for the rate and wall-time budgets, injected so the tests
// step it instead of sleeping.
#pragma once

#include <chrono>
#include <cstdint>

namespace sonora::agent::policy {

class Clock {
public:
    virtual ~Clock() = default;
    virtual std::int64_t now_ms() const = 0;
};

class SteadyClock final : public Clock {
public:
    std::int64_t now_ms() const override {
        using namespace std::chrono;
        return duration_cast<milliseconds>(steady_clock::now().time_since_epoch())
            .count();
    }
};

}  // namespace sonora::agent::policy
