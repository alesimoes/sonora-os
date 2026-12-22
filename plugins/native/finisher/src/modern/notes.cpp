// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/notes.h"

#include <algorithm>
#include <cmath>

namespace sonora::finisher::modern {

namespace {

constexpr float kMinDb = -12.0f, kMaxDb = 9.0f;
constexpr float kMinQ = 0.5f, kMaxQ = 12.0f;
constexpr double kMinHz = 40.0, kMaxHz = 16000.0;

// The values the bell is designed from: clamped, a non-finite gain reads 0.
NoteAsk sane(const NoteAsk& a, float default_hz) noexcept {
    NoteAsk s;
    s.db = std::isfinite(a.db) ? std::clamp(a.db, kMinDb, kMaxDb) : 0.0f;
    s.hz = std::isfinite(a.hz) ? a.hz : default_hz;
    s.q = std::isfinite(a.q) ? std::clamp(a.q, kMinQ, kMaxQ) : kNoteDefaultQ;
    return s;
}

}  // namespace

bool note_neutral(const NoteAsk& ask) noexcept { return !std::isfinite(ask.db) || ask.db == 0.0f; }

bool notes_neutral(const NotesAsk& ask) noexcept {
    for (const NoteAsk& n : ask.notes)
        if (!note_neutral(n)) return false;
    return true;
}

bool NotesStage::prepare(double sample_rate, std::uint32_t channels) noexcept {
    rate_ = sample_rate;
    channels_ = channels;
    if (!(sample_rate > 0.0) || channels == 0) return false;
    ramp_ = s19_ramp_samples(sample_rate);
    reset();
    return true;
}

void NotesStage::reset() noexcept {
    if (!(rate_ > 0.0)) return;
    for (std::uint32_t n = 0; n < kNoteCount; ++n) {
        aimed_[n] = NoteAsk{kNoteDefaultHz[n]};
        bells_[n].reset(matched_svf({dsp::Shape::Peak, kNoteDefaultHz[n], kNoteDefaultQ, 0.0}, rate_, true));
    }
}

bool NotesStage::idle() const noexcept {
    for (const RampedSvf& b : bells_)
        if (!b.idle()) return false;
    return true;
}

void NotesStage::aim(std::uint32_t n, const NoteAsk& s) noexcept {
    const double hz = std::clamp(static_cast<double>(s.hz), kMinHz, std::min(kMaxHz, kS19MaxFreqRatio * rate_));
    const dsp::FilterSpec spec{dsp::Shape::Peak, hz, static_cast<double>(s.q), static_cast<double>(s.db)};
    bells_[n].aim(matched_svf(spec, rate_, s.db == 0.0f), ramp_);
    aimed_[n] = s;
}

void NotesStage::process(float* const* io, std::uint32_t frames, const NotesAsk& ask) noexcept {
    if (!(rate_ > 0.0) || frames == 0) return;
    for (std::uint32_t n = 0; n < kNoteCount; ++n) {
        if (note_neutral(ask.notes[n]) && bells_[n].idle()) continue;  // a settled 0 dB bell is skipped
        const NoteAsk s = sane(ask.notes[n], kNoteDefaultHz[n]);
        const NoteAsk& a = aimed_[n];
        // At 0 dB the centre and Q do not matter: no glide nobody hears.
        if (s.db != a.db || (s.db != 0.0f && (s.hz != a.hz || s.q != a.q))) aim(n, s);
        bells_[n].run(io, frames, channels_);
    }
}

}  // namespace sonora::finisher::modern
