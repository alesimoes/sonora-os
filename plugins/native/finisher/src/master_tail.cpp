// SPDX-License-Identifier: GPL-3.0-or-later
#include "master_tail.h"

#include <algorithm>
#include <cmath>

namespace sonora::finisher {

namespace {

// Guard off keeps the delay line (the latency never changes while playing):
// a ceiling no sample reaches.
constexpr double kGuardOffCeiling = 1.0e6;

}  // namespace

bool MasterTail::prepare(const Setup& s, const modern::GlueSpec& glue, const modern::LoudCurve& loud,
                         const modern::ToneCurve& tone, PathFactory& factory, std::string& error) {
    if (!guard_.prepare(s.sample_rate, s.channels, s.guard_lookahead, s.guard_release_s)) return false;
    // The glue: built for the one profile that has it, so the reported
    // latency is the same with it on or off (zero, held by GlueStage::prepare).
    if (!glue_.prepare(glue, factory, s.sample_rate, s.max_frames, s.channels, error)) return false;
    // Tone and Trim (ADR-0356 s.17): IIR and a gain, zero latency; Tone is not
    // built while its curve is gated.
    if (!tone_.prepare(tone, s.sample_rate, s.channels)) {
        error = "tone: no channels or no sample rate";
        return false;
    }
    trim_.prepare(s.sample_rate, s.channels);
    // Air and Notes (s.19): IIR, zero latency.
    if (!air_.prepare(s.sample_rate, s.channels) || !notes_.prepare(s.sample_rate, s.channels)) {
        error = "air/notes: no channels or no sample rate";
        return false;
    }
    // The Loudness stage (ADR-0356 s.16): zero latency too; not built while gated.
    return loud_.prepare(loud, factory, s.sample_rate, s.max_frames, s.channels, error);
}

void MasterTail::reset() noexcept {
    glue_.reset();
    tone_.reset();
    air_.reset();
    notes_.reset();
    trim_.reset();
    loud_.reset();
    guard_.reset();
    guard_gr_db_ = 0.0;
}

void MasterTail::finish(float* const* io, std::uint32_t frames, const Asks& a) noexcept {
    tone_.process(io, frames, a.tilt);
    air_.process(io, frames, a.air);
    notes_.process(io, frames, a.notes);
    trim_.process(io, frames, a.trim_db);
    loud_.process(io, frames, a.loud);
    // Last in the chain: whatever the stages above lifted, nothing leaves
    // over the ceiling in dBTP (true peak, 4x; ceiling.h).
    guard_.set_ceiling(a.guard_on ? std::pow(10.0, a.ceiling_db / 20.0) : kGuardOffCeiling);
    guard_.process(io, frames);
    guard_gr_db_ = std::max(guard_gr_db_, guard_.take_reduction_db());
}

double MasterTail::take_guard_gr_db() noexcept {
    const double gr = guard_gr_db_;
    guard_gr_db_ = 0.0;
    return gr;
}

}  // namespace sonora::finisher
