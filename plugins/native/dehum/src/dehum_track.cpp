// SPDX-License-Identifier: GPL-3.0-or-later
#include "dehum_track.h"

#include <algorithm>
#include <cmath>

namespace sonora::native::dehum {

namespace {
// A new table is built every this many analysed cycles (about 67 ms at 60 Hz):
// the template moves by a few per cent of its time constant in that time.
constexpr std::uint64_t kRebuildEvery = 4;
// It fades in over this many cycles, so a changed table never steps.
constexpr double kFadeCycles = 3.5;
}  // namespace

bool TrackStage::prepare(double sample_rate, std::uint32_t channels) {
    fs_ = sample_rate;
    ch_ = channels;
    for (auto& s : synth_) {
        if (!s.prepare()) return false;
    }
    coef_.assign(dsp::kHumMaxHarmonics, {0.0, 0.0});
    reset();
    return true;
}

void TrackStage::reset() noexcept {
    for (auto& s : synth_) s.reset();
    comb_.clear();
    next_comb_.clear();
    built_gen_ = 0;
    dirty_ = true;
    pending_[0] = pending_[1] = false;
}

void TrackStage::render(const HumFinder& finder, const float* const* in, float* const* out, std::uint32_t frames,
                        std::uint32_t done, double beta0, double beta1, bool listen) noexcept {
    // A search that restarted between two service() calls (a Mains change, a
    // lost lock) leaves the old hum's table in the synth: pass through, not
    // subtract a hum that is no longer this one.
    if (finder.epoch() != epoch_) {
        epoch_ = finder.epoch();
        reset();
    }
    const dsp::HumTracker* t = finder.tracker();
    const bool live = t != nullptr && synth_[0].active();
    // Digital silence in: nothing to remove from, and the output must be as
    // silent (a table's tail on a zero input would be a hum of its own).
    bool silent = true;
    for (std::uint32_t c = 0; c < ch_ && silent; ++c) {
        for (std::uint32_t i = 0; i < frames; ++i) {
            if (in[c][i] != 0.0f) {
                silent = false;
                break;
            }
        }
    }
    if (!live || silent) {
        for (std::uint32_t c = 0; c < ch_; ++c) {
            for (std::uint32_t i = 0; i < frames; ++i) out[c][i] = listen ? 0.0f : in[c][i];
        }
        return;
    }
    const double base = t->phase(), inc = t->increment();
    const double db = frames > 0 ? (beta1 - beta0) / frames : 0.0;
    for (std::uint32_t i = 0; i < frames; ++i) {
        const double ph = base + static_cast<double>(done + i) * inc;
        const double pr = ph + t->offset(ph);
        const double beta = beta0 + db * i;
        for (std::uint32_t c = 0; c < ch_; ++c) {
            const double w = beta * synth_[c].next(pr);
            out[c][i] = static_cast<float>(listen ? w : static_cast<double>(in[c][i]) - w);
        }
    }
}

bool TrackStage::changed(const TrackSettings& s) const noexcept {
    return s.top_hz != built_.top_hz || s.depth_db != built_.depth_db || s.taper_db_per_oct != built_.taper_db_per_oct;
}

// The table of one channel: the template's confident harmonics up to `top`,
// each scaled by its share of the depth (taper), and the comb the editor shows.
void TrackStage::rebuild(const dsp::HumTracker& t, const TrackSettings& s, std::uint32_t c) noexcept {
    const double f0 = t.f0();
    const std::uint32_t n_top = harmonics_under(f0, s.top_hz, fs_, dsp::kHumMaxHarmonics);
    const double full = 1.0 - std::pow(10.0, -s.depth_db / 20.0);
    for (std::uint32_t n = 1; n <= dsp::kHumMaxHarmonics; ++n) {
        if (n > n_top) {
            coef_[n - 1] = {0.0, 0.0};
            continue;
        }
        const double share = depth_share(s.depth_db, s.taper_db_per_oct, n * f0);
        coef_[n - 1] = t.hum(c, n) * share;
        if (c == 0) next_comb_.add(f0, n, std::abs(coef_[n - 1]) * full);
    }
    const auto fade = static_cast<std::uint32_t>(kFadeCycles * fs_ / f0);
    synth_[c].begin_rebuild(coef_.data(), n_top, fade);
    if (c == 0) comb_ = next_comb_;
}

std::uint32_t TrackStage::service(const HumFinder& finder, const TrackSettings& s, std::uint32_t units) noexcept {
    if (finder.epoch() != epoch_) {
        // The search started again: the old hum is not this one.
        epoch_ = finder.epoch();
        reset();
    }
    const dsp::HumTracker* t = finder.tracker();
    if (t == nullptr) return units;
    const std::uint64_t gen = finder.generation();
    if (gen != built_gen_ && (gen % kRebuildEvery == 0 || changed(s) || dirty_) &&
        !waiting()) {
        for (std::uint32_t c = 0; c < ch_; ++c) pending_[c] = true;
        built_gen_ = gen;
        built_ = s;
        dirty_ = false;
        next_comb_.clear();
    }
    // One job a block (an inverse of half the table: class B's p99.9 bar
    // does not carry two): the one under way first, then a channel waiting.
    if (units < kBuildUnits) return units;
    for (std::uint32_t c = 0; c < ch_; ++c) {
        if (!synth_[c].building()) continue;
        synth_[c].build_step();
        return units - kBuildUnits;
    }
    for (std::uint32_t c = 0; c < ch_; ++c) {
        if (!pending_[c] || synth_[c].fading()) continue;
        rebuild(*t, built_, c);
        pending_[c] = false;
        synth_[c].build_step();
        return units - kBuildUnits;
    }
    return units;
}

}  // namespace sonora::native::dehum
