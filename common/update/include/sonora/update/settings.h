// SPDX-License-Identifier: GPL-3.0-or-later
//
// The user's update choices and the clock they are judged on (ADR-0344
// section 4). Off by default: before the user answers, nothing goes on the
// network.
//
// Neutral (ADR-0008). Never on the audio thread.
#pragma once

#include <cstdint>
#include <string>

namespace sonora::update {

enum class UpdateLevel : uint32_t {
    Off = 0,       // no connection, unless the user presses "Check now"
    Notify = 1,    // check, and say so when there is a newer version
    Download = 2,  // and fetch it in the background; installing still asks
};

class UpdateSettings {
public:
    virtual ~UpdateSettings() = default;
    virtual UpdateLevel level() const = 0;
    virtual void set_level(UpdateLevel level) = 0;
    // Whether the first-run question was answered; until then level() is Off.
    virtual bool asked() const = 0;
    // The base URL: the build's SONORA_UPDATE_BASE_URL, then the user's,
    // then /etc/sonora/update.conf (an empty one there disables the check
    // for good). Empty: the check is not configured.
    virtual std::string base_url() const = 0;
    // Unix seconds of the last check that reached the server; 0: never.
    virtual uint64_t last_check() const = 0;
    virtual void set_last_check(uint64_t unix_s) = 0;
};

// Wall-clock time, injected so no test reads the real clock.
class Clock {
public:
    virtual ~Clock() = default;
    virtual uint64_t unix_seconds() const = 0;
};

}  // namespace sonora::update
