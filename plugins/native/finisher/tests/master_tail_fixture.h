// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Master Tone and Trim render tests share (ADR-0356 section 17):
// a programme fixture, the BS.1770 integrated loudness, peaks, a render whose
// parameters move per block, and the steady gain of one sine through the
// whole Master.
#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

#include "classic_render.h"
#include "sonora/dsp/loudness.h"
#include "sonora/dsp/reference_peak.h"
#include "sonora/finisher/modern/seed.h"
#include "sonora/native/finisher.h"

namespace tail_test {

using namespace classic_test;
namespace fin = sonora::finisher;
namespace nf = sonora::native::finisher_params;

constexpr std::size_t kSkip = 48000;  // the first second: the level match settles

inline bool tone_on() { return !sonora::finisher::modern::seed_tone_curve(fin::Variant::Master).gated; }

// Pink noise (Kellett's economy filter on a fixed LCG) at about -20 dBFS RMS,
// with a low thump and a click every 250 ms peaking near -1 dBFS.
inline Planar pink_and_transients(std::uint32_t channels, double seconds) {
    const auto n = static_cast<std::size_t>(seconds * kRate);
    Planar x(channels, std::vector<float>(n));
    for (std::uint32_t c = 0; c < channels; ++c) {
        Lcg rng(4321u + 17u * c);
        double b0 = 0.0, b1 = 0.0, b2 = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            const double w = rng.next();
            b0 = 0.99765 * b0 + w * 0.0990460;
            b1 = 0.96300 * b1 + w * 0.2965164;
            b2 = 0.57000 * b2 + w * 1.0526913;
            const double pink = (b0 + b1 + b2 + w * 0.1848) * 0.05;
            const double k = std::fmod(static_cast<double>(i) / kRate, 0.25);
            const double hit = 0.75 * std::exp(-k * 25.0) * std::sin(2.0 * kPi * 60.0 * k) +
                               0.15 * std::exp(-k * 300.0) * rng.next();
            x[c][i] = static_cast<float>(pink + hit);
        }
    }
    return x;
}

inline Planar sine(double hz, double amp, double seconds, std::uint32_t channels = 2) {
    const auto n = static_cast<std::size_t>(seconds * kRate);
    Planar x(channels, std::vector<float>(n));
    for (auto& c : x)
        for (std::size_t i = 0; i < n; ++i) c[i] = static_cast<float>(amp * std::sin(2.0 * kPi * hz * i / kRate));
    return x;
}

inline double integrated_lufs(const Planar& y, std::size_t skip) {
    sonora::dsp::LoudnessMeter meter;
    const auto ch = static_cast<std::uint32_t>(y.size());
    meter.prepare(kRate, ch, nullptr, false);
    for (std::size_t at = skip; at < y[0].size(); at += kBlock) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, y[0].size() - at));
        const float* p[2] = {y[0].data() + at, y[ch > 1 ? 1 : 0].data() + at};
        meter.process(p, n);
    }
    return meter.integrated_lufs();
}

inline double true_peak_db(const Planar& y, std::size_t skip) {
    double peak = 0.0;
    for (const auto& c : y)
        peak = std::max(peak, sonora::dsp::reference_true_peak(c.data() + skip, c.size() - skip, 0.5));
    return 20.0 * std::log10(peak + 1e-12);
}

inline double sample_peak_db(const Planar& y, std::size_t skip) {
    double peak = 0.0;
    for (const auto& c : y)
        for (std::size_t i = skip; i < c.size(); ++i) peak = std::max(peak, static_cast<double>(std::fabs(c[i])));
    return 20.0 * std::log10(peak + 1e-12);
}

// The Modern Master (or Classic, engine 0), ceiling off unless asked.
inline std::unique_ptr<sonora::native::Processor> master(float engine, float tilt, float trim, float guard = 0.0f) {
    auto p = fin::make_processor(fin::Variant::Master);
    p->set_param(nf::kMasterEngine, engine);
    p->set_param(nf::kMasterTilt, tilt);
    p->set_param(nf::kMasterTrim, trim);
    p->set_param(nf::kGuard, guard);
    return p;
}

// Renders x with `at_block(b, p)` called before each block (set_param there).
inline Planar render_moving(sonora::native::Processor& p, const Planar& x,
                            const std::function<void(std::size_t, sonora::native::Processor&)>& at_block) {
    const auto channels = static_cast<std::uint32_t>(x.size());
    Planar y(channels, std::vector<float>(x[0].size()));
    if (!p.prepare(kRate, kBlock, channels)) return {};
    const sonora::native::Transport tr;
    for (std::size_t at = 0, b = 0; at < x[0].size(); at += kBlock, ++b) {
        at_block(b, p);
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, x[0].size() - at));
        const float* in[2] = {x[0].data() + at, x[channels - 1].data() + at};
        float* out[2] = {y[0].data() + at, y[channels - 1].data() + at};
        p.process(sonora::native::AudioBuffers{in, out, nullptr, channels, 0, n}, nullptr, 0, tr);
    }
    return y;
}

// Energy ratio in dB of a over b after `skip`.
inline double gain_db(const Planar& a, const Planar& b, std::size_t skip) {
    double ea = 0.0, eb = 0.0;
    for (std::size_t c = 0; c < a.size(); ++c)
        for (std::size_t i = skip; i < a[c].size(); ++i) ea += double(a[c][i]) * a[c][i], eb += double(b[c][i]) * b[c][i];
    return 10.0 * std::log10(ea / eb);
}

}  // namespace tail_test
