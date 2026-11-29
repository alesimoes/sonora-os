// SPDX-License-Identifier: GPL-3.0-or-later
//
// Signals and a runner for the Finisher core's tests, on top of Tonal
// Trim's (signals.h: seeded Rng, Pink, BandPass). All synthetic and seeded.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <vector>

#include "signals.h"
#include "sonora/finisher/core.h"

namespace fin_test {

using tt_test::BandPass;
using tt_test::Pink;
using tt_test::Rng;
using tt_test::Stereo;
using tt_test::band_near;
namespace fin = sonora::finisher;

constexpr double kFs = 48000.0;

inline bool quick() {
    const char* q = std::getenv("SONORA_DSP_QUICK");
    return q != nullptr && q[0] == '1';
}

// Pink Mid and an independent pink Side `side_db` under it: L = M + S,
// R = M - S. gain scales both (0.1 is about -26 dBFS RMS per channel).
inline Stereo pink_ms(double seconds, double side_db, double gain = 1.0, std::uint64_t seed = 1) {
    const auto n = static_cast<std::size_t>(seconds * kFs);
    Stereo x(n);
    Pink m(seed), s(seed + 100);
    const double k = std::pow(10.0, side_db / 20.0);
    for (std::size_t i = 0; i < n; ++i) {
        const double mi = gain * m.next(), si = gain * k * s.next();
        x.l[i] = static_cast<float>(mi + si);
        x.r[i] = static_cast<float>(mi - si);
    }
    return x;
}

// In place: adds `amount` times the band-passed signal (amount < 0 carves).
inline void shape_band(Stereo& x, double hz, double q, double amount) {
    BandPass bl(hz, q, kFs), br(hz, q, kFs);
    for (std::size_t i = 0; i < x.l.size(); ++i) {
        x.l[i] += static_cast<float>(amount * bl.next(x.l[i]));
        x.r[i] += static_cast<float>(amount * br.next(x.r[i]));
    }
}

// In place: a one-pole low-pass at hz (a "muffled" source: -6 dB/oct above).
inline void muffle(Stereo& x, double hz) {
    const double a = 1.0 - std::exp(-2.0 * tt_test::kPi * hz / kFs);
    double yl = 0.0, yr = 0.0;
    for (std::size_t i = 0; i < x.l.size(); ++i) {
        yl += a * (x.l[i] - yl);
        yr += a * (x.r[i] - yr);
        x.l[i] = static_cast<float>(yl);
        x.r[i] = static_cast<float>(yr);
    }
}

// A profile whose target is pink noise and whose compressor never acts,
// so a test engages one stage at a time.
inline fin::ProfileRt flat_profile() {
    fin::ProfileRt p;
    p.side_db.fill(-12.0);
    p.dynamics.threshold_db = 24.0;
    return p;
}

inline fin::Params quiet_params() {
    fin::Params p;
    p.depth = 0.0;
    p.open = 0.0;
    p.dynamics = 0.0;
    p.width = 0.0;
    p.ambience = 0.0;
    p.balance = 0.0;
    p.profile = flat_profile();
    return p;
}

// Feeds the core in blocks from next_block(); on_block(samples_done) may
// read the core's state or change parameters.
inline void run(fin::FinisherCore& core, const Stereo& in, Stereo& out,
                const std::function<std::uint32_t()>& next_block,
                const std::function<void(std::size_t)>& on_block = {}) {
    const std::size_t n = in.l.size();
    out = Stereo(n);
    std::size_t done = 0;
    while (done < n) {
        const auto len = static_cast<std::uint32_t>(std::min<std::size_t>(next_block(), n - done));
        const float* i2[2] = {in.l.data() + done, in.r.data() + done};
        float* o2[2] = {out.l.data() + done, out.r.data() + done};
        core.process(i2, o2, len);
        done += len;
        if (on_block) on_block(done);
    }
}

inline void run(fin::FinisherCore& core, const Stereo& in, Stereo& out,
                const std::function<void(std::size_t)>& on_block = {}) {
    run(core, in, out, [] { return 128u; }, on_block);
}

// Power (dB) of x through a band-pass at hz, from sample `from` on.
inline double band_power_db(const std::vector<float>& x, double hz, std::size_t from, double q = 2.0) {
    BandPass bp(hz, q, kFs);
    double s = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double y = bp.next(x[i]);
        if (i >= from) s += y * y;
    }
    return 10.0 * std::log10(s / static_cast<double>(x.size() - from) + 1e-30);
}

inline std::vector<float> mid_of(const Stereo& x) {
    std::vector<float> m(x.l.size());
    for (std::size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (x.l[i] + x.r[i]);
    return m;
}
inline std::vector<float> side_of(const Stereo& x) {
    std::vector<float> s(x.l.size());
    for (std::size_t i = 0; i < s.size(); ++i) s[i] = 0.5f * (x.l[i] - x.r[i]);
    return s;
}

inline double power_db(const std::vector<float>& x, std::size_t from) {
    double s = 0.0;
    for (std::size_t i = from; i < x.size(); ++i) s += static_cast<double>(x[i]) * x[i];
    return 10.0 * std::log10(s / static_cast<double>(x.size() - from) + 1e-30);
}

// Tracks one value over the tail of a run and reports its spread: a
// correction that has converged and does not hunt keeps it small.
struct Spread {
    double lo = 1e9, hi = -1e9;
    void add(double v) {
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    }
    double width() const { return hi - lo; }
};

}  // namespace fin_test
