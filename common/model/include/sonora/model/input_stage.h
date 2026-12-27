// SPDX-License-Identifier: GPL-3.0-or-later
//
// The top of an audio track's strip (ADR-0387): the input trim and the
// phase (polarity) switch, before the strip filters and the inserts, as on
// a console channel. A strip setting like the fader: saved, carried in
// SetMix, not undone (ADR-0009 §3). The default is unity and not inverted,
// so a track that never touched them plays exactly as before.
#pragma once

#include <string>

namespace sonora::model {

inline constexpr float kTrimMinDb = -24.0f;
inline constexpr float kTrimMaxDb = 24.0f;
// The engine carries the trim in steps of this (dsp::pack_input_stage()),
// so an interface sends a multiple of it and shows what plays.
inline constexpr float kTrimStepDb = 0.05f;

struct InputStage {
    float trim_db = 0.0f;
    bool invert = false;
    bool is_default() const { return trim_db == 0.0f && !invert; }
    bool operator==(const InputStage& o) const {
        return trim_db == o.trim_db && invert == o.invert;
    }
    bool operator!=(const InputStage& o) const { return !(*this == o); }
};

// The trim into its range and on its step, a non-finite one to 0: what an
// interface sends after a drag.
InputStage clamp_input_stage(InputStage s);
// Empty when the trim is in range, otherwise why. The model and the file
// refuse rather than clamp.
std::string input_stage_problem(const InputStage& s);

}  // namespace sonora::model
