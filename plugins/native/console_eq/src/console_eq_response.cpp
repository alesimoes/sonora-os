// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Console EQ's analytic response (ADR-0272): the matched sections
// process() runs, at the session rate, from a copy of the knobs. Bands: 0 the
// high pass (both sections), 1 low, 2 mid, 3 high. The iron is left out: its
// small-signal gain is unity at any drive (console_eq.h).
#include <cmath>
#include <complex>

#include "sections.h"
#include "sonora/dsp/math.h"
#include "sonora/native/console_eq.h"
#include "sonora/native/response.h"

namespace sonora::native {

namespace {

using namespace console_eq;

constexpr int kBands = 4;

int pick(const ParamSnapshot& p, std::uint32_t i, int def, int n) noexcept {
    return dsp::clamp(static_cast<int>(std::lround(p.get(i, static_cast<float>(def)))), 0, n - 1);
}

struct Read {
    Settings s;
    bool hp = false, low = false, mid = false, eq = true;
};

Read read(const ParamSnapshot& p) noexcept {
    Read r;
    const int hp = pick(p, kHpfFreq, 0, kHpfSteps), lf = pick(p, kLowFreq, 0, kLowSteps);
    const int mf = pick(p, kMidFreq, 0, kMidSteps);
    r.hp = hp != 0;
    r.low = lf != 0;
    r.mid = mf != 0;
    r.eq = p.get(kEqIn, 1.0f) >= 0.5f;
    r.s.hp_hz = r.hp ? kHpfFreqs[hp] : kHpfFreqs[2];
    r.s.hp_q = p.get(kHpfQ, 1.0f);
    r.s.low_hz = r.low ? kLowFreqs[lf] : kLowFreqs[2];
    r.s.low_q = p.get(kLowQ, 0.71f);
    r.s.low_db = p.get(kLowGain, 0.0f);
    r.s.low_bell = p.get(kLowBell, 0.0f) >= 0.5f;
    r.s.mid_hz = r.mid ? kMidFreqs[mf] : kMidFreqs[3];
    r.s.mid_q = p.get(kMidQ, 0.9f);
    r.s.mid_db = p.get(kMidGain, 0.0f);
    r.s.high_hz = kHighFreqs[pick(p, kHighFreq, 2, kHighSteps)];
    r.s.high_q = p.get(kHighQ, 0.71f);
    r.s.high_db = p.get(kHighGain, 0.0f);
    r.s.high_bell = p.get(kHighBell, 0.0f) >= 0.5f;
    return r;
}

int band_of(int section) noexcept { return section <= kHp1 ? 0 : section - 1; }

bool runs(const Read& r, int section) noexcept {
    if (!r.eq) return false;
    if (section <= kHp1) return r.hp;
    if (section == kLow) return r.low && r.s.low_db != 0.0;
    if (section == kMid) return r.mid && r.s.mid_db != 0.0;
    return r.s.high_db != 0.0;
}

class ConsoleEqResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Frequency; }
    bool spectrum() const noexcept override { return true; }
    std::uint32_t bands(const ParamSnapshot&) const noexcept override { return kBands; }

    void frequency(const ParamSnapshot& p, double sample_rate, const float* hz, float* db, std::uint32_t n,
                   int band) const noexcept override {
        const double fs = sample_rate > 0.0 ? sample_rate : 48000.0;
        const Read r = read(p);
        const bool all = band < 0;
        dsp::BiquadCoeffs c[kSectionCount];
        bool used[kSectionCount] = {};
        for (int s = 0; s < kSectionCount; ++s) {
            used[s] = runs(r, s) && (all || band_of(s) == band);
            if (used[s]) c[s] = dsp::design_matched(section_spec(r.s, s, fs), fs);
        }
        const double out_db = all ? p.get(kOutput, 0.0f) : 0.0;
        for (std::uint32_t i = 0; i < n; ++i) {
            const double f = dsp::clamp(static_cast<double>(hz[i]), 1.0, 0.499 * fs);
            double mag = 1.0;
            for (int s = 0; s < kSectionCount; ++s)
                if (used[s]) mag *= std::abs(dsp::response(c[s], f, fs));
            db[i] = static_cast<float>(out_db + dsp::gain_to_db(mag, -200.0));
        }
    }

    std::uint32_t nodes(const ParamSnapshot& p, GraphNode* out, std::uint32_t max) const noexcept override {
        const Read r = read(p);
        const std::int32_t x_param[kBands] = {kHpfFreq, kLowFreq, kMidFreq, kHighFreq};
        const std::int32_t y_param[kBands] = {-1, kLowGain, kMidGain, kHighGain};
        const std::int32_t wheel[kBands] = {kHpfQ, kLowQ, kMidQ, kHighQ};
        const double x[kBands] = {r.s.hp_hz, r.s.low_hz, r.s.mid_hz, r.s.high_hz};
        const double y[kBands] = {0.0, r.s.low_db, r.s.mid_db, r.s.high_db};
        const bool on[kBands] = {r.hp, r.low && r.s.low_db != 0.0, r.mid && r.s.mid_db != 0.0, r.s.high_db != 0.0};
        std::uint32_t n = 0;
        for (int b = 0; b < kBands && n < max; ++b) {
            GraphNode& nd = out[n++];
            nd = GraphNode{};
            nd.band = b;
            nd.x_param = x_param[b];
            nd.y_param = y_param[b];
            nd.wheel_param = wheel[b];
            nd.bypass_param = static_cast<std::int32_t>(kEqIn);
            nd.x = static_cast<float>(x[b]);
            nd.y = static_cast<float>(y[b]);
            nd.active = r.eq && on[b];
        }
        return n;
    }
};

const ConsoleEqResponse kModel;

}  // namespace

const ResponseModel* console_eq_response() noexcept { return &kModel; }

}  // namespace sonora::native
