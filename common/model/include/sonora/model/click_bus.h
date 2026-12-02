// SPDX-License-Identifier: GPL-3.0-or-later
//
// The click's strip (ADR-0354, session format 33): its fader, its mute and
// where it plays. Its own header so model.h only grows by one member of
// SessionSettings, and no Operation is added: SetSettings carries it, outside
// edit undo like every fader (ADR-0022 §3).
#pragma once

#include <cstdint>
#include <string>

namespace sonora::model {

// The click fader's travel: a track fader's top, and kClickSilentDb or below
// is -inf (the sound is not mixed at all).
inline constexpr float kClickMaxGainDb = 6.0f;
inline constexpr float kClickSilentDb = -144.0f;

// 0xFFFF, model.h's kNoHardwareOut, repeated so this header needs no model.h.
inline constexpr std::uint16_t kClickOnMaster = 0xFFFF;

struct ClickBus {
    // On top of ADR-0020 §2's sounds (accent -6 dBFS, beat -10 dBFS): 0 dB
    // is the level every session had before the strip.
    float gain_db = 0.0f;
    bool mute = false;
    // kClickOnMaster: where the Master plays (the monitor bus's outputs),
    // the behaviour before the strip. Otherwise the first device output it
    // plays on, alone or with the next (`hardware_width`), as an output
    // path's (ADR-0060, ADR-0273); never on the Master as well.
    std::uint16_t hardware = kClickOnMaster;
    std::uint8_t hardware_width = 2;
    bool is_default() const {
        return gain_db == 0.0f && !mute && hardware == kClickOnMaster && hardware_width == 2;
    }
    bool operator==(const ClickBus& o) const {
        return gain_db == o.gain_db && mute == o.mute && hardware == o.hardware &&
               hardware_width == o.hardware_width;
    }
    bool operator!=(const ClickBus& o) const { return !(*this == o); }
};

// Why `c` is not a valid click strip, with `where` the key at fault; empty
// when it is. `outputs` bounds a hardware route (model.h kMaxOutputChannels).
std::string click_bus_problem(const ClickBus& c, std::uint16_t outputs, std::string& where);

}  // namespace sonora::model
