// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/tonaltrim/config.h"

#include <algorithm>
#include <cmath>

namespace sonora::tonaltrim {

bool make_geometry(double rate, Quality quality, Geometry& g) noexcept {
    if (!(rate >= 8000.0 && rate <= 384000.0)) return false;
    // The power of two nearest 128 * rate / 48 kHz: 64 at 22.05/24 kHz, 128
    // at 44.1/48, 256 at 88.2/96 (plan §5).
    const double ideal = 128.0 * rate / 48000.0;
    std::uint32_t hop = 32;
    while (hop < 1024 && std::fabs(std::log2(hop * 2.0 / ideal)) < std::fabs(std::log2(hop / ideal)))
        hop *= 2;
    const std::uint32_t scale = hop / 32;  // hop = 32 * scale; 128 -> 4
    const bool high = quality == Quality::High;
    g.rate = rate;
    g.quality = quality;
    g.hop = hop;
    g.analysis_n = (high ? 512u : 256u) * scale;  // 2048 / 1024 at 48 kHz
    g.fir_taps = (high ? 128u : 64u) * scale;     // 512 / 256
    // High delays the audio so a cut lands on the event, not after it: the
    // window's centre sits N/2 behind its newest sample, and the FIFO (hop)
    // and the FIR (taps/2) already delay the audio by part of that, so the
    // extra is 896 at 48 kHz and the declared total 1280 (plan §5).
    g.lookahead = high ? (224u * scale) : 0u;
    std::uint32_t conv = 1;
    while (conv < g.hop + g.fir_taps - 1) conv *= 2;
    g.conv_n = conv;
    g.history = std::max(g.analysis_n, g.conv_n + g.lookahead);
    g.latency = g.hop + g.fir_taps / 2 + g.lookahead;
    return true;
}

namespace {

double clamp_or(double v, double lo, double hi, double fallback) noexcept SONORA_RT {
    return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback;
}

}  // namespace

Params sanitize(const Params& p) noexcept SONORA_RT {
    const Params d;
    Params s = p;
    s.depth = clamp_or(p.depth, 0.0, 1.0, d.depth);
    s.range_db = clamp_or(p.range_db, kMinRangeDb, kMaxRangeDb, d.range_db);
    s.speed = clamp_or(p.speed, 0.5, 4.0, d.speed);
    s.tonal_weight = clamp_or(p.tonal_weight, 0.0, 1.0, d.tonal_weight);
    s.low_hz = clamp_or(p.low_hz, 20.0, 20000.0, d.low_hz);
    s.high_hz = clamp_or(p.high_hz, 20.0, 20000.0, d.high_hz);
    if (s.high_hz < s.low_hz) s.high_hz = s.low_hz;
    for (double& t : s.target_db) t = clamp_or(t, -24.0, 24.0, 0.0);
    return s;
}

}  // namespace sonora::tonaltrim
