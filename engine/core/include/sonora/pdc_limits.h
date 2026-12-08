// SPDX-License-Identifier: GPL-3.0-or-later
//
// How much plugin delay compensation a running engine is sized for
// (ADR-0012 §7.3, amendment 2026-12-08). The session's own defaults
// (SessionLimits) stay small so a test session costs little; the engine and
// the offline bounce size theirs here, for the mix the operator really has.
#pragma once

#include <cstdint>

namespace sonora {

struct PdcLimits {
    uint32_t max_delay_frames = 0;
    uint32_t max_delayed_edges = 0;
};

// 65536 frames is 1.37 s at 48 kHz, four times the old 16384 and about
// thirty times the longest chain the native plug-ins build (the Master's
// Finisher in High, about 1300 plus its guard). It scales with the rate so
// 96 kHz keeps the time.
constexpr uint32_t kPdcFramesAt48k = 65536;
// Lines for the sends beyond one per strip's own path. A send left without
// a line plays early and is counted; the mix itself never is.
constexpr uint32_t kPdcSendLines = 64;

// Every track and every bus return gets a line for its own path, whatever
// the track count: a pool of 128 left every track edge past the 128th
// undelayed, and the whole of its need was reported as "short" (owner's
// session, 2026-12-08). Memory: lines x 2 x (frames + 1) floats, locked;
// 352 lines at 48 kHz for 256 tracks and 32 buses is about 176 MiB.
inline PdcLimits pdc_limits(uint32_t sample_rate, uint32_t tracks, uint32_t buses) {
    const uint32_t scale = sample_rate > 48000 ? (sample_rate + 47999) / 48000 : 1;
    PdcLimits l;
    l.max_delay_frames = kPdcFramesAt48k * scale;
    l.max_delayed_edges = tracks + buses + kPdcSendLines;
    return l;
}

}  // namespace sonora
