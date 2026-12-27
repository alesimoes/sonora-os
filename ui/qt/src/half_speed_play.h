// SPDX-License-Identifier: GPL-3.0-or-later
//
// Play at half speed (Shift+Space): playback at varispeed 0.5, an octave
// down, and the speed the operator had is back when it stops. Only for that
// one pass, so a later Play never runs slow without anyone having asked.
#pragma once

#include <functional>
#include <string>

#include "engine_adapter.h"

namespace sonora::ui {

class HalfSpeedPlay {
public:
    using Send = std::function<void(const char* command, const std::string& argument)>;
    using Speed = std::function<double()>;   // the varispeed ratio last sent
    HalfSpeedPlay(Send send, Speed speed) : send_(std::move(send)), speed_(std::move(speed)) {}

    // Rolling, it stops, as Space does. False, with the reason and nothing
    // started, when the speed cannot be changed.
    bool press(TransportMode now, std::string& why);
    // The transport as each tick reads it.
    void on_transport(TransportMode now);
    bool active() const { return active_; }

private:
    // Ticks a Play may take to roll before it counts as refused (2 s at 60 Hz).
    static constexpr int kStartTicks = 120;
    void finish();

    Send send_;
    Speed speed_;
    double before_ = 1.0;
    bool active_ = false;
    bool rolled_ = false;
    int waiting_ = 0;
};

}  // namespace sonora::ui
