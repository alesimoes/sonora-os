// SPDX-License-Identifier: GPL-3.0-or-later
//
// The lanes a plan carries for the strips that are not tracks, and for
// sends (ADR-0027 §10): an aux return's Volume, Pan and Mute, the Master's
// Volume, and a send's level and pan. Their points are in
// PlaybackPlan::auto_points with the tracks', in the plan's one
// allocation. Kept apart so playback_plan.h, which everything includes,
// stays light.
#pragma once

#include <cstdint>

namespace sonora {

// A strip lane's parameter, in PlanStrip::first and count. Volume is an
// offset in dB on the strip's fader (ADR-0373), Pan -1 to +1, Mute 0 or 1.
enum PlanStripParam : uint32_t { kStripVolume = 0, kStripPan = 1, kStripMute = 2, kStripParams = 3 };

// Engine strip s: aux bus s for s below the plan's bus capacity, the
// Master at PlaybackPlan::strip_count - 1. `key` is the document's strip
// key, the bus id or 0 (model::kMasterOutput) for the Master, which a
// written ride is filed under. Count 0: no lane.
struct PlanStrip {
    uint64_t key = 0;
    uint32_t first[kStripParams] = {0, 0, 0};
    uint32_t count[kStripParams] = {0, 0, 0};
};

// A send's lane: `strip` numbers the send's strip as Session::set_send()
// does (an engine track, or engine_tracks + bus), `slot` its send slot.
// Level is the send's absolute level in dB (ADR-0027 §9), pan -1 to +1.
enum PlanSendParam : uint32_t { kSendLaneLevel = 0, kSendLanePan = 1 };
struct PlanSendLane {
    uint32_t strip = 0;
    uint32_t slot = 0;
    uint32_t param = kSendLaneLevel;
    uint32_t first = 0;
    uint32_t count = 0;
};

// A strip write on the ride ring (AutomationWrite::param): `track` is the
// engine strip, `track_id` its key. The low bits are the PlanStripParam.
inline constexpr uint8_t kWriteStripFlag = 0x80;

}  // namespace sonora
