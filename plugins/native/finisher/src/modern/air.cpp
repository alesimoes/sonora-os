// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/air.h"

#include <algorithm>
#include <cmath>

namespace sonora::finisher::modern {

namespace {

constexpr double kShelfQ = 0.7071067811865476;
constexpr float kMinDb = -12.0f, kMaxDb = 6.0f;
constexpr double kMinHz = 4000.0, kMaxHz = 16000.0;

float sane_db(float db) noexcept { return std::isfinite(db) ? std::clamp(db, kMinDb, kMaxDb) : 0.0f; }
float sane_hz(float hz) noexcept { return std::isfinite(hz) ? hz : kAirDefaultHz; }

}  // namespace

bool air_neutral(const AirAsk& ask) noexcept {
    return (!std::isfinite(ask.db) || ask.db == 0.0f) && high_cut_neutral(ask.cut);
}

bool AirStage::prepare(double sample_rate, std::uint32_t channels) noexcept {
    rate_ = sample_rate;
    channels_ = channels;
    if (!cut_.prepare(sample_rate, channels)) return false;
    ramp_ = s19_ramp_samples(sample_rate);
    reset();
    return true;
}

void AirStage::reset() noexcept {
    cut_.reset();
    if (!(rate_ > 0.0)) return;
    aimed_db_ = 0.0f;
    aimed_hz_ = kAirDefaultHz;
    const double hz = std::min(static_cast<double>(kAirDefaultHz), kS19MaxFreqRatio * rate_);
    shelf_.reset(matched_svf({dsp::Shape::HighShelf, hz, kShelfQ, 0.0}, rate_, true));
}

void AirStage::aim(float db, float hz) noexcept {
    const double f = std::clamp(static_cast<double>(hz), kMinHz, std::min(kMaxHz, kS19MaxFreqRatio * rate_));
    shelf_.aim(matched_svf({dsp::Shape::HighShelf, f, kShelfQ, static_cast<double>(db)}, rate_, db == 0.0f), ramp_);
    aimed_db_ = db;
    aimed_hz_ = hz;
}

void AirStage::process(float* const* io, std::uint32_t frames, const AirAsk& ask) noexcept {
    if (!(rate_ > 0.0) || frames == 0) return;
    if (air_neutral(ask) && idle()) return;  // settled neutral: untouched
    const float db = sane_db(ask.db), hz = sane_hz(ask.hz);
    // At 0 dB the corner does not matter: no glide for a corner nobody hears.
    if (db != aimed_db_ || (db != 0.0f && hz != aimed_hz_)) aim(db, hz);
    shelf_.run(io, frames, channels_);
    cut_.process(io, frames, ask.cut);
}

}  // namespace sonora::finisher::modern
