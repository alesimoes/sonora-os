// SPDX-License-Identifier: GPL-3.0-or-later
//
// The publisher thread's half of the loudness monitor tap (ADR-0354 §2-3,
// layout 14): each publish copies the pairs the audio thread added to the
// tap's ring since the last one into the state block's ScopeRing, moves the
// ring's generation when the tap's source changed, and stores the tap's
// readings. Off: readings say "none yet" and no pair is copied. Called
// from StatePublisher::publish_once() only; never waits for the audio
// thread, whose ring overwrites.
#pragma once

#include <cstdint>
#include <memory>

namespace sonora {

namespace api {
class StateWriter;
}
class MonitorTap;

class MonitorTapPublisher {
public:
    MonitorTapPublisher();
    ~MonitorTapPublisher();
    MonitorTapPublisher(const MonitorTapPublisher&) = delete;
    MonitorTapPublisher& operator=(const MonitorTapPublisher&) = delete;

    void publish(const MonitorTap& tap, api::StateWriter& writer);

private:
    std::unique_ptr<float[]> scratch_;   // the tap's whole ring, sized once
    uint64_t cursor_ = 0;                // the tap's next pair index to copy
    uint32_t generation_ = 0;            // the tap's, as last published
    uint64_t nonfinite_seen_ = 0;
    bool formatted_ = false;             // rate and decimation stored
};

}  // namespace sonora
