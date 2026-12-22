// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS Finisher Master's own stages, split out of processor.cpp
// (behaviour preserving, ADR-0356 sections 16-17): the glue (role Dense)
// before the level match, and after the matches, in this order,
//
//   Tone (tilt) -> Air (air, high cut) -> Notes -> Trim (level)
//   -> Loudness (loud) -> true-peak ceiling
//
// Tone, Air, Notes (ADR-0356 section 19), Trim and Loudness are Modern's:
// the processor asks neutral for each in Classic, and a neutral stage does
// not touch the buffer. The ceiling is last
// whatever the engine and holds the true-peak ceiling when on; with it off
// and `loud` 0, a tilt != 0 or a trim > 0 can raise peaks with nothing behind.
//
// Real time: prepare() builds and sizes; reset() and the process calls never
// allocate, lock or throw.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/finisher/ceiling.h"
#include "sonora/finisher/modern/air.h"
#include "sonora/finisher/modern/glue.h"
#include "sonora/finisher/modern/loudness.h"
#include "sonora/finisher/modern/notes.h"
#include "sonora/finisher/modern/tone.h"
#include "sonora/finisher/modern/trim.h"
#include "sonora/finisher/path_factory.h"
#include "sonora/rt.h"

namespace sonora::finisher {

class MasterTail {
public:
    struct Setup {
        double sample_rate = 48000.0;
        std::uint32_t max_frames = 0, channels = 0;
        std::uint32_t guard_lookahead = 0;
        double guard_release_s = 0.1;
    };
    // What the controls ask after the matches. Classic asks 0 for the first three.
    struct Asks {
        float tilt = 0.0f, trim_db = 0.0f, loud = 0.0f;
        modern::AirAsk air;      // neutral by default (section 19)
        modern::NotesAsk notes;  // all four bells at 0 dB
        bool guard_on = false;
        double ceiling_db = 0.0;
    };

    // Control thread. The ceiling's latency is the only one the tail adds.
    bool prepare(const Setup& setup, const modern::GlueSpec& glue, const modern::LoudCurve& loud,
                 const modern::ToneCurve& tone, PathFactory& factory, std::string& error);
    std::uint32_t latency() const noexcept { return guard_.latency(); }
    void reset() noexcept SONORA_RT;

    // Before the level match: the glue stage at `amount` 0..1.
    void glue(float* const* io, std::uint32_t frames, float amount) noexcept SONORA_RT {
        glue_.process(io, frames, amount);
    }
    // After both matches: Tone, Air, Notes, Trim, Loudness, then the ceiling.
    void finish(float* const* io, std::uint32_t frames, const Asks& asks) noexcept SONORA_RT;
    // The ceiling's largest reduction since the last take (the meter).
    double take_guard_gr_db() noexcept SONORA_RT;

private:
    modern::GlueStage glue_;
    modern::ToneStage tone_;
    modern::AirStage air_;
    modern::NotesStage notes_;
    modern::TrimStage trim_;
    modern::LoudnessStage loud_;
    Ceiling guard_;
    double guard_gr_db_ = 0.0;
};

}  // namespace sonora::finisher
