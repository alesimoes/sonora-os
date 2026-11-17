// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0272's control-thread half: spectrum from the telemetry rings and the
// gain-reduction history. See plugin_graphs.h for the why of each choice.
#include "sonora/plugin_graphs.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sonora {

namespace {

constexpr uint32_t kN = plugin::kSpectrumRingSamples;
constexpr double kPi = 3.14159265358979323846;

// The centre of bin j: log-spaced from kSpectrumMinHz to kSpectrumMaxHz.
double bin_centre(uint32_t j) {
    const double lo = api::kSpectrumMinHz, hi = api::kSpectrumMaxHz;
    return lo * std::pow(hi / lo, double(j) / double(api::kSpectrumBins - 1));
}

}  // namespace

SpectrumAnalyzer::SpectrumAnalyzer()
    : hann_(kN), frame_(kN), spectrum_(kN / 2 + 1), history_(kN, 0.0f), chunk_(kN),
      shown_(api::kSpectrumBins, kSpectrumFloorDb) {
    fft_.prepare(kN);
    // The periodic Hann window: its power sum normalises the bins (below).
    double power = 0.0;
    for (uint32_t i = 0; i < kN; ++i) {
        hann_[i] = 0.5 * (1.0 - std::cos(2.0 * kPi * double(i) / double(kN)));
        power += hann_[i] * hann_[i];
    }
    window_power_ = power;
}

void SpectrumAnalyzer::analyse(const float* window, double sample_rate, float* bins) {
    for (uint32_t i = 0; i < kN; ++i) frame_[i] = double(window[i]) * hann_[i];
    fft_.forward(frame_.data(), spectrum_.data());
    const double fs = sample_rate > 0.0 ? sample_rate : 48000.0;
    const double hz_per_bin = fs / double(kN);
    // Parseval: a sine of amplitude A puts N * A^2 / 4 * sum(w^2) into the
    // positive-frequency bins, so this scale makes a full-scale sine 0 dB.
    const double scale = 4.0 / (double(kN) * window_power_);
    const double third = std::pow(2.0, 1.0 / 6.0);
    for (uint32_t j = 0; j < api::kSpectrumBins; ++j) {
        const double fc = bin_centre(j);
        if (fc >= fs / 2.0) {
            bins[j] = kSpectrumFloorDb;
            continue;
        }
        const int64_t last = int64_t(kN / 2);
        int64_t k0 = int64_t(std::ceil(fc / third / hz_per_bin));
        int64_t k1 = int64_t(std::floor(fc * third / hz_per_bin));
        k0 = std::max<int64_t>(1, k0);
        k1 = std::min<int64_t>(last, k1);
        double p = 0.0;
        if (k0 <= k1) {
            for (int64_t k = k0; k <= k1; ++k) p += std::norm(spectrum_[size_t(k)]);
        } else {
            // A band narrower than one FFT bin (the lowest ones): the bin
            // the centre falls in.
            const int64_t k = std::min<int64_t>(last, std::max<int64_t>(1, std::llround(fc / hz_per_bin)));
            p = std::norm(spectrum_[size_t(k)]);
        }
        const double db = 10.0 * std::log10(std::max(p * scale, 1e-30));
        bins[j] = static_cast<float>(std::max(db, double(kSpectrumFloorDb)));
    }
}

bool SpectrumAnalyzer::update(const plugin::SpectrumRing& ring, double sample_rate, double elapsed_s,
                              float* bins) {
    if (!cursor_set_) {
        // What the ring held before anyone watched is stale: start from now.
        cursor_ = ring.written.load(std::memory_order_acquire);
        cursor_set_ = true;
    }
    const uint32_t n = ring.read(cursor_, chunk_.data(), kN, lost_);
    if (n == 0) return false;
    if (n < kN) std::memmove(history_.data(), history_.data() + n, (kN - n) * sizeof(float));
    std::memcpy(history_.data() + (kN - n), chunk_.data(), n * sizeof(float));
    filled_ = std::min(kN, filled_ + n);
    if (filled_ < kN) return false;
    float fresh[api::kSpectrumBins];
    analyse(history_.data(), sample_rate, fresh);
    const float fall = static_cast<float>(std::max(0.0, elapsed_s) * kSpectrumFallDbPerS);
    for (uint32_t j = 0; j < api::kSpectrumBins; ++j) {
        shown_[j] = std::max(fresh[j], std::max(shown_[j] - fall, kSpectrumFloorDb));
        bins[j] = shown_[j];
    }
    return true;
}

void GrHistory::push(float db) {
    values_[next_] = std::isfinite(db) ? db : 0.0f;
    next_ = (next_ + 1) % values_.size();
    count_ = std::min(count_ + 1, values_.size());
}

void GrHistory::copy(std::vector<float>& out) const {
    out.resize(count_);
    const std::size_t first = (next_ + values_.size() - count_) % values_.size();
    for (std::size_t i = 0; i < count_; ++i) out[i] = values_[(first + i) % values_.size()];
}

void PluginGraphs::watch(uint64_t insert, bool on) {
    if (on) {
        watched_.insert(insert);
    } else {
        watched_.erase(insert);
        spectra_.erase(insert);
    }
}

void PluginGraphs::clear() {
    watched_.clear();
    spectra_.clear();
    history_.clear();
}

uint32_t PluginGraphs::progress(uint32_t sequence, const plugin::TelemetryBlock* block, bool watched) {
    if (!watched || block == nullptr) return sequence;
    // Knuth's multiplicative hash spreads the ring count over the word, so a
    // change in either is a change of the sum.
    return sequence + block->spectrum_post.written.load(std::memory_order_relaxed) * 2654435761u;
}

void PluginGraphs::fill(uint64_t insert, plugin::TelemetryBlock* block, bool gr_slot0, double sample_rate,
                        uint64_t now_ns, api::PluginTelemetry& frame) {
    const bool on = watched(insert);
    if (block != nullptr) block->spectrum_wanted.store(on ? 1u : 0u, std::memory_order_relaxed);
    if (gr_slot0 && !frame.meters.empty() && (frame.meter_mask & 1u) != 0) {
        GrHistory& h = history_[insert];
        h.push(frame.meters[0]);
        h.copy(frame.gr_history);
    }
    if (!on || block == nullptr) return;
    std::unique_ptr<Spectra>& s = spectra_[insert];
    if (!s) {
        s = std::make_unique<Spectra>();
        s->last_ns = now_ns;
    }
    const double elapsed = now_ns > s->last_ns ? double(now_ns - s->last_ns) * 1e-9 : 0.0;
    s->last_ns = now_ns;
    float bins[api::kSpectrumBins];
    if (s->pre.update(block->spectrum_pre, sample_rate, elapsed, bins)) s->pre_bins.assign(bins, bins + api::kSpectrumBins);
    if (s->post.update(block->spectrum_post, sample_rate, elapsed, bins))
        s->post_bins.assign(bins, bins + api::kSpectrumBins);
    frame.spectrum_pre = s->pre_bins;
    frame.spectrum_post = s->post_bins;
}

void PluginGraphs::forget_except(const std::set<uint64_t>& live) {
    for (auto it = spectra_.begin(); it != spectra_.end();) it = live.count(it->first) ? std::next(it) : spectra_.erase(it);
    for (auto it = history_.begin(); it != history_.end();) it = live.count(it->first) ? std::next(it) : history_.erase(it);
}

}  // namespace sonora
