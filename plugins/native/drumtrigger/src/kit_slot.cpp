// SPDX-License-Identifier: GPL-3.0-or-later
#include "kit_slot.h"

#include <algorithm>
#include <cmath>

#include "sonora/dsp/math.h"

namespace sonora::native::dt {

namespace {

constexpr int kHalfTaps = 32;
constexpr double kKaiserBeta = 9.0;

double bessel_i0(double x) {
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 40; ++k) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
    }
    return sum;
}

// y[n] = x(n * step), by a Kaiser-windowed sinc (J. O. Smith, "Digital Audio
// Resampling Home Page", CCRMA) cut at the lower of the two Nyquists. Direct
// evaluation: offline, at most a few seconds of audio, and any ratio (a tune
// in semitones is not a rational one). Time maps exactly, so an anchor at
// `a` lands at a / step with no filter delay to account for.
std::vector<float> resample(const std::vector<float>& x, double step) {
    if (step == 1.0) return x;
    const std::size_t n = static_cast<std::size_t>(std::floor(static_cast<double>(x.size()) / step));
    const double cut = std::min(1.0, 1.0 / step);
    const double reach = kHalfTaps / cut;
    const double norm = bessel_i0(kKaiserBeta);
    std::vector<float> y(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) * step;
        const auto lo = static_cast<std::ptrdiff_t>(std::ceil(t - reach));
        const auto hi = static_cast<std::ptrdiff_t>(std::floor(t + reach));
        double acc = 0.0;
        for (std::ptrdiff_t k = std::max<std::ptrdiff_t>(lo, 0);
             k <= hi && k < static_cast<std::ptrdiff_t>(x.size()); ++k) {
            const double d = static_cast<double>(k) - t;
            const double u = d / reach;
            const double w = bessel_i0(kKaiserBeta * std::sqrt(std::max(0.0, 1.0 - u * u))) / norm;
            const double a = dsp::kPi * cut * d;
            const double sinc = std::fabs(a) < 1e-9 ? 1.0 : std::sin(a) / a;
            acc += static_cast<double>(x[static_cast<std::size_t>(k)]) * cut * sinc * w;
        }
        y[i] = static_cast<float>(acc);
    }
    return y;
}

// A sample tuned down has its lead stretched; the look-ahead covers only
// kMaxLeadMs (kit.h), so the rest is cut with a 0.5 ms fade.
std::size_t excess_lead(double anchor, double rate) {
    const double most = drumkit::kMaxLeadMs * 1e-3 * rate;
    return anchor > most ? static_cast<std::size_t>(std::ceil(anchor - most)) : 0;
}

PlaySample make_sample(const drumkit::Sample& s, std::uint32_t channels, double rate, double tune) {
    PlaySample out;
    const std::size_t frames = s.frames(channels);
    const double step = static_cast<double>(drumkit::kKitRate) / rate * std::pow(2.0, tune / 12.0);
    for (std::uint32_t c = 0; c < 2; ++c) {
        const std::uint32_t from = c < channels ? c : 0;
        std::vector<float> plane(frames);
        for (std::size_t i = 0; i < frames; ++i) plane[i] = s.audio[i * channels + from];
        out.ch[c] = resample(plane, step);
    }
    out.anchor = static_cast<double>(s.anchor_frame) / step;
    const std::size_t cut = excess_lead(out.anchor, rate);
    if (cut > 0 && cut < out.ch[0].size()) {
        const auto fade = static_cast<std::size_t>(0.0005 * rate);
        for (auto& plane : out.ch) {
            plane.erase(plane.begin(), plane.begin() + static_cast<std::ptrdiff_t>(cut));
            for (std::size_t i = 0; i < fade && i < plane.size(); ++i) {
                plane[i] *= static_cast<float>(i) / static_cast<float>(fade);
            }
        }
        out.anchor -= static_cast<double>(cut);
    }
    out.frames = out.ch[0].size();
    out.mono.resize(out.frames);
    for (std::size_t i = 0; i < out.frames; ++i) out.mono[i] = 0.5f * (out.ch[0][i] + out.ch[1][i]);
    out.level_db = s.level_db;
    out.gain_db = s.gain_db;
    out.layer = s.layer;
    out.round_robin = s.round_robin;
    out.shape.build(out.mono.data(), out.frames, rate);
    return out;
}

void index_layers(PlayDrum& d) {
    std::sort(d.samples.begin(), d.samples.end(), [](const PlaySample& a, const PlaySample& b) {
        return a.layer != b.layer ? a.layer < b.layer : a.round_robin < b.round_robin;
    });
    for (std::size_t i = 0; i < d.samples.size(); ++i) {
        const PlaySample& s = d.samples[i];
        const std::uint32_t l = std::min(s.layer, drumkit::kMaxLayers - 1);
        if (d.count[l] == 0) d.first[l] = static_cast<std::uint32_t>(i);
        ++d.count[l];
        d.level_db[l] += s.level_db;
        d.layers = std::max(d.layers, l + 1);
        d.max_anchor = std::max(d.max_anchor, s.anchor);
    }
    for (std::uint32_t l = 0; l < d.layers; ++l) {
        if (d.count[l] > 0) d.level_db[l] /= static_cast<float>(d.count[l]);
        d.top_db = l == 0 ? d.level_db[l] : std::max(d.top_db, d.level_db[l]);
    }
}

}  // namespace

std::unique_ptr<PlayKit> make_play_kit(const drumkit::DrumKit& kit, double rate, double tune) {
    auto out = std::make_unique<PlayKit>();
    for (const drumkit::Sample& s : kit.samples) {
        if (kit.channels == 0 || s.frames(kit.channels) == 0) continue;
        out->drum[static_cast<std::size_t>(s.drum)].samples.push_back(make_sample(s, kit.channels, rate, tune));
    }
    for (auto& d : out->drum) index_layers(d);
    return out;
}

void KitSlot::publish(std::unique_ptr<PlayKit> kit) {
    collect();
    PlayKit* raw = kit.get();
    owned_.push_back(std::move(kit));
    // One never taken by the audio thread is free to go at once.
    PlayKit* unseen = pending_.exchange(raw, std::memory_order_acq_rel);
    if (unseen != nullptr) unseen->released.store(true, std::memory_order_release);
    collect();
}

void KitSlot::install(std::unique_ptr<PlayKit> kit) {
    pending_.store(nullptr, std::memory_order_relaxed);
    draining_ = nullptr;
    current_ = kit.get();
    owned_.clear();
    owned_.push_back(std::move(kit));
}

void KitSlot::collect() {
    owned_.erase(std::remove_if(owned_.begin(), owned_.end(),
                                [](const std::unique_ptr<PlayKit>& k) {
                                    return k->released.load(std::memory_order_acquire);
                                }),
                 owned_.end());
}

}  // namespace sonora::native::dt
