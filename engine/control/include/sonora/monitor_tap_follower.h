// SPDX-License-Identifier: GPL-3.0-or-later
//
// The control thread's half of the loudness monitor tap (ADR-0354 §1, §4):
// turns loudness.monitor.source into a selection of engine strips, remembers
// which document strip it names, and on every shown document follows that
// strip through a reorder, or switches the tap off when the strip is removed
// or another session opened. It runs before the document's plan is built, so
// the tap is off before a removed strip's buffers can go.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/api/loudness_monitor.h"
#include "sonora/model/model.h"

namespace sonora {

class MonitorTap;

class MonitorTapFollower {
public:
    // `engine_tracks` and `engine_buses`: the session's capacities.
    MonitorTapFollower(MonitorTap& tap, uint32_t engine_tracks, uint32_t engine_buses);

    // The command, against the document now. False, selecting nothing, with
    // `why` for a strip the document or the engine does not have.
    bool select(const api::SetLoudnessMonitorSource& source, const model::Snapshot& doc,
                std::string& why);
    void reset();
    // Each document the engine shows.
    void follow(const model::Snapshot& doc);

private:
    void turn_off();

    MonitorTap& tap_;
    const uint32_t engine_tracks_;
    const uint32_t engine_buses_;
    model::Id strip_ = 0;          // the document track or bus selected; 0 otherwise
    std::string session_id_;       // the session the selection was made in
};

}  // namespace sonora
