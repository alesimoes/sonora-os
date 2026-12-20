// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/config.h"

#include <algorithm>
#include <cmath>

namespace sonora::finisher {

namespace {

double clamp_or(double v, double lo, double hi, double fallback) noexcept SONORA_RT {
    return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback;
}

DynamicsSpec sanitize(const DynamicsSpec& s) noexcept SONORA_RT {
    const DynamicsSpec d;
    DynamicsSpec o;
    o.threshold_db = clamp_or(s.threshold_db, 0.0, 24.0, d.threshold_db);
    o.ratio = clamp_or(s.ratio, 1.0, 10.0, d.ratio);
    o.attack_ms = clamp_or(s.attack_ms, 1.0, 200.0, d.attack_ms);
    o.release_ms = clamp_or(s.release_ms, 20.0, 2000.0, d.release_ms);
    o.max_gr_db = clamp_or(s.max_gr_db, 0.0, kMaxGainReductionDb, d.max_gr_db);
    return o;
}

ProfileRt sanitize(const ProfileRt& p) noexcept SONORA_RT {
    const ProfileRt d;
    ProfileRt o;
    for (std::uint32_t b = 0; b < kBands; ++b) {
        o.target_db[b] = clamp_or(p.target_db[b], -48.0, 48.0, 0.0);
        o.side_db[b] = clamp_or(p.side_db[b], -60.0, 6.0, -12.0);
    }
    o.low_hz = clamp_or(p.low_hz, 20.0, 20000.0, d.low_hz);
    o.high_hz = clamp_or(p.high_hz, 20.0, 20000.0, d.high_hz);
    if (o.high_hz < o.low_hz) o.high_hz = o.low_hz;
    o.tonal_weight = clamp_or(p.tonal_weight, 0.0, 1.0, d.tonal_weight);
    o.air_max_db = clamp_or(p.air_max_db, 0.0, kMaxAirDb, d.air_max_db);
    o.dynamics = sanitize(p.dynamics);
    return o;
}

// The Master's FIR: kMasterFirTapsPerHop hops long (1024 taps at 48 kHz)
// instead of Tonal Trim's 2 (256). A Hann-windowed frequency-sampling
// design resolves about four of its bins (rate / taps each): 750 Hz wide at
// 256 taps, so a correction asked at the 81 Hz band was realised as +0.8 dB
// of +6 and spilled onto 142-215 Hz, and on a real mix the spectral
// corrector cut the residual error by 21 % where its gains asked for about
// twice that (measured 2026-12-04, see the commit). At 1024 taps the main
// lobe is 190 Hz wide and the 81 Hz band moves +3.5 dB.
//
// High's look-ahead puts the cut on the event; it is shortened by what the
// longer FIR already delays, so High keeps its total latency. Live's grows
// by the extra taps / 2 (384 samples at 48 kHz). Track keeps Tonal Trim's
// geometry: it sits on every track and its class C has no room for the
// longer convolution.
void lengthen_fir(tonaltrim::Geometry& g) noexcept {
    const std::uint32_t taps = std::max(g.fir_taps, kMasterFirTapsPerHop * g.hop);
    if (taps == g.fir_taps) return;
    const std::uint32_t total = g.latency;
    g.fir_taps = taps;
    const std::uint32_t fixed = g.hop + taps / 2;
    g.lookahead = (g.lookahead > 0 && total > fixed) ? total - fixed : 0;
    std::uint32_t conv = 1;
    while (conv < g.hop + g.fir_taps - 1) conv *= 2;
    g.conv_n = conv;
    g.history = std::max(g.analysis_n, g.conv_n + g.lookahead);
    g.latency = g.hop + g.fir_taps / 2 + g.lookahead;
}

}  // namespace

Params sanitize(const Params& p) noexcept SONORA_RT {
    const Params d;
    Params s;
    s.depth = clamp_or(p.depth, 0.0, 1.0, d.depth);
    s.range_db = clamp_or(p.range_db, kMinRangeDb, kMaxRangeDb, d.range_db);
    s.speed = clamp_or(p.speed, 0.5, 4.0, d.speed);
    s.low_hz = clamp_or(p.low_hz, 20.0, 20000.0, d.low_hz);
    s.high_hz = clamp_or(p.high_hz, 20.0, 20000.0, d.high_hz);
    if (s.high_hz < s.low_hz) s.high_hz = s.low_hz;
    s.open = clamp_or(p.open, 0.0, 1.0, d.open);
    s.dynamics = clamp_or(p.dynamics, 0.0, 1.0, d.dynamics);
    s.width = clamp_or(p.width, 0.0, 1.0, d.width);
    s.ambience = clamp_or(p.ambience, 0.0, 1.0, d.ambience);
    s.balance = clamp_or(p.balance, 0.0, 1.0, d.balance);
    s.profile = sanitize(p.profile);
    return s;
}

bool make_plan(double rate, std::uint32_t channels, Quality quality, Variant variant, Plan& out) noexcept {
    if (channels < 1 || channels > 2) return false;
    const bool track = variant == Variant::Track;
    // Track is Live geometry only: the light variant has no High.
    const bool high = !track && quality == Quality::High;
    if (!tonaltrim::make_geometry(rate, high ? tonaltrim::Quality::High : tonaltrim::Quality::Live, out.geo))
        return false;
    if (!track) lengthen_fir(out.geo);
    out.channels = channels;
    out.mid_side = !track && channels == 2;
    out.curves = out.mid_side ? 2 : 1;
    // Track analyses the sum of its channels: one FFT, whatever the layout.
    out.analyses = out.mid_side ? 2 : 1;
    // Live decides every 5.3 ms; High and Track every 10.7 ms. The tonal
    // corrector's memory is 3 s and the fastest band attack 5 ms, so the
    // slower grid costs a few ms of reaction on a resonance and nothing on
    // the balance, for half or a quarter of the analysis and design work.
    out.period = (track || high) ? 4 : 2;
    return true;
}

double low_boost_ceiling_db(double hz, double range_db) noexcept SONORA_RT {
    if (hz <= kNoBoostHz) return 0.0;
    if (hz >= kBoostFullHz) return kMaxTotalDb;
    const double u = std::log(hz / kNoBoostHz) / std::log(kBoostFullHz / kNoBoostHz);
    return u * u * range_db;
}

}  // namespace sonora::finisher
