// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Preferences AutoMatch field (ADR-0233): the time the cap glide takes
// back to the written value. Self-contained; the engine's half is injected.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/api/automatch.h"

namespace sonora::ui {

class AutomatchSender {
public:
    virtual ~AutomatchSender() = default;
    // False with the reason when the engine refused the message.
    virtual bool send(const std::string& bytes, std::string& error) = 0;
};

class AutomatchPreference {
public:
    explicit AutomatchPreference(AutomatchSender& sender) : sender_(sender) {}

    // True when accepted. A refusal (range or engine) keeps the old value and
    // leaves the reason in last_error() for a held notice.
    bool set_ms(uint32_t ms);
    // Re-sends the shown value when the engine says hello, so both agree.
    bool hello();

    uint32_t ms() const { return ms_; }
    // What the cap glide reads: always the value the engine holds.
    uint32_t glide_ms() const { return ms_; }
    const std::string& last_error() const { return error_; }

private:
    bool push(uint32_t ms);

    AutomatchSender& sender_;
    uint32_t ms_ = api::kAutomatchDefaultMs;
    std::string error_;
};

}  // namespace sonora::ui
