// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tape's two voicings (ADR-0369). Classic is the model as shipped before
// the ADR, bit for bit: a symmetric loop, so an odd-harmonic series with the
// even harmonics at the numerical floor. Open adds what a real recorder has
// and the first model left out:
//
// - Bias asymmetry. A constant field offset `bias` (units of a) is added to
//   the field before the loop, which is what an unbalanced record-bias
//   current does to the working point (Mallinson, "The Magnetic Recording
//   Handbook", 1990, ch. 4). The curve is no longer odd about the working
//   point, so H2 appears together with H3 and both fall smoothly with order
//   (for a tanh-like curve H2/H3 ~ 6 bias / A at amplitude A). The loop's
//   rest magnetisation at the offset is subtracted and a one-pole DC blocker
//   removes the level-dependent mean the offset creates (rectification).
//   Rejected: an x^2 term after the loop, which gives H2 at full strength at
//   any level and is a harmonic ladder that does not roll off with the knee.
// - A narrower loop: a smaller pinning k, more reversibility c, less domain
//   coupling alpha, so the zero crossing has no kink (a kink is a step in
//   the slope and sounds as crossover distortion; measured: the largest
//   sample step through the zero crossing of a 100 Hz sine at 0 dBFS, drive
//   12 dB is the signal's own slope in both, 0.059 FS here, 0.064 FS Classic).
// - A lighter record pre-emphasis (its time constant scaled), with the exact
//   inverse behind the loop, so the small-signal response stays flat and the
//   highs load the loop less: an open top end instead of one that saturates
//   first.
// - A ceiling y / (1 + (y / c)^4)^(1/4) after the head loss, so the peak
//   stays under c at any drive (the oversampler's low-pass then rings it
//   up to 1.3 c on a hard-limited noise burst, so c is 0.74: noise at 0 dBFS,
//   drive 12 dB peaks at 0.98). Its knee is sharp on purpose: the first
//   version, c tanh(y / c), bends from a fifth of the ceiling and its third
//   harmonic (x^2 / 12 of the fundamental) sat at -33 dBc at the default
//   level, the loudest harmonic in the chain. This one has only a 5th and
//   higher order terms, (y / c)^4 / 4 of the level, under -50 dBc below half
//   the ceiling.
//
// These are modelling values, chosen by listening and by the measurements in
// brain/research/native-tape-n2.md, not fitted to a product.
#pragma once

#include <cmath>
#include <cstdint>

#include "sonora/dsp/math.h"
#include "sonora/dsp/tape.h"
#include "sonora/rt.h"

namespace sonora::dsp {

struct TapeVoicing {
    JilesAthertonParams ja;
    double field_scale = 2.0;      // field per unit of input after drive, units of a
    double bias = 0.0;             // constant field offset, units of a
    double emphasis_scale = 1.0;   // multiplies the pre-emphasis time constant
    double ceiling = 0.0;          // the ceiling's c, full scale = 1; 0: none
    double dc_hz = 0.0;            // DC blocker corner; 0: none
    bool open = false;
};

// Classic: the values the model shipped with.
inline TapeVoicing tape_classic_voicing() noexcept { return TapeVoicing{}; }

// The Open voicing's three tunings (soft, medium, warm); medium ships. They
// differ in how hard the loop is driven (field_scale), how much bias
// asymmetry there is and how much pre-emphasis loads the loop, so how much H2
// and H3 the default drive makes (medium: H2 -35 dBc, H3 -31 dBc at 1 kHz,
// -12 dBFS, drive 6 dB, measured by suite_open.cpp; soft and warm are for
// listening and carry no bars). The loop's k, c and alpha are the same in
// all three (k = 0.18 a, c = 0.93, alpha = 0.10, a narrower loop than
// Classic's).
constexpr int kTapeOpenVariants = 3;
constexpr int kTapeOpenDefaultVariant = 1;
inline TapeVoicing tape_open_voicing(int variant = kTapeOpenDefaultVariant) noexcept {
    struct Row {
        double bias, k, c, scale, emphasis;
    };
    constexpr Row rows[kTapeOpenVariants] = {
        {0.24, 0.18, 0.93, 1.0, 0.6},
        {0.30, 0.18, 0.93, 1.5, 0.5},
        {0.36, 0.18, 0.93, 2.2, 0.4},
    };
    const Row& r = rows[variant < 0 ? 0 : (variant >= kTapeOpenVariants ? kTapeOpenVariants - 1 : variant)];
    TapeVoicing v;
    v.ja.k = r.k * v.ja.a;
    v.ja.c = r.c;
    v.ja.alpha = 0.10;
    v.field_scale = r.scale;
    v.bias = r.bias;
    v.emphasis_scale = r.emphasis;
    v.ceiling = 0.74;
    v.dc_hz = 3.0;
    v.open = true;
    return v;
}

// 0 Classic, 1 Open (the voicing parameter's index).
inline TapeVoicing tape_voicing_for(long index, int open_variant = kTapeOpenDefaultVariant) noexcept {
    return index == 0 ? tape_classic_voicing() : tape_open_voicing(open_variant);
}

// y[n] = x[n] - x[n-1] + r y[n-1], unity gain above a few corners. State and
// a coefficient only (J. O. Smith, "Introduction to Digital Filters", the
// DC blocker); double so a 3 Hz corner at an oversampled rate keeps its
// precision (r = 1 - 1e-4).
struct TapeDcBlocker {
    double r = 0.0;
    double x1 = 0.0, y1 = 0.0;

    void design(double corner_hz, double sample_rate) noexcept { r = std::exp(-kTwoPi * corner_hz / sample_rate); }
    double tick(double x) noexcept SONORA_RT {
        const double y = x - x1 + r * y1;
        x1 = x;
        y1 = y;
        return y;
    }
    void reset() noexcept { x1 = y1 = 0.0; }
};

// Smooth, odd, monotonic, bounded by `ceiling`; unity slope at zero.
inline double tape_soft_ceiling(double y, double ceiling) noexcept SONORA_RT {
    double q = y / ceiling;
    q *= q;
    q *= q;
    return y / std::sqrt(std::sqrt(1.0 + q));
}

}  // namespace sonora::dsp
