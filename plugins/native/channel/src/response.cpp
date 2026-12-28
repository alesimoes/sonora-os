// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Channel's analytic response (ADR-0272): the matched designs process()
// runs, evaluated from a copy of the parameter values. Filters that feed the
// key are not in the signal, so they are not in the curve.
#include <cmath>
#include <complex>

#include "eq_design.h"
#include "sonora/dsp/math.h"
#include "sonora/native/response.h"

namespace sonora::native {

namespace {

using namespace channel;

EqControls controls(const ParamSnapshot& p) noexcept {
    EqControls c{};
    c.hpf_freq = p.get(kHpfFreq, 16.0f);
    c.hpf_q = p.get(kHpfQ, 0.7071f);
    c.lpf_freq = p.get(kLpfFreq, 18000.0f);
    c.lpf_q = p.get(kLpfQ, 0.7071f);
    c.type = static_cast<int>(p.get(kEqType, 0.0f) + 0.5f);
    constexpr float kFreq[kBandSections] = {100.0f, 600.0f, 3000.0f, 8000.0f};
    for (int b = 0; b < kBandSections; ++b) {
        const BandIds& id = kBandIds[b];
        c.band[b] = {p.get(id.freq, kFreq[b]), p.get(id.q, 1.0f), p.get(id.gain, 0.0f),
                     id.bell != kParamCount && p.get(id.bell, 0.0f) >= 0.5f};
    }
    return c;
}

bool shown(const ParamSnapshot& p, const EqControls& c, int section) noexcept {
    const bool filters = static_cast<int>(p.get(kFilterPos, 0.0f) + 0.5f) != kFiltersKey;
    if (section == kSecHpf) return filters && hpf_on(c.hpf_freq);
    if (section == kSecLpf) return filters && lpf_on(c.lpf_freq);
    return p.get(kEqIn, 1.0f) >= 0.5f && c.band[section - kSecLf].gain_db != 0.0;
}

class ChannelResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Frequency; }
    std::uint32_t bands(const ParamSnapshot&) const noexcept override { return kSections; }

    void frequency(const ParamSnapshot& p, double sample_rate, const float* hz, float* db, std::uint32_t n,
                   int band) const noexcept override {
        const double rate = sample_rate > 0.0 ? sample_rate : 48000.0;
        const EqControls c = controls(p);
        dsp::BiquadCoeffs q[kSections];
        bool use[kSections] = {};
        for (int s = 0; s < kSections; ++s) {
            use[s] = (band < 0 || band == s) && shown(p, c, s);
            if (use[s]) q[s] = dsp::design_matched(section_spec(c, s), rate);
        }
        for (std::uint32_t i = 0; i < n; ++i) {
            const double f = dsp::clamp(static_cast<double>(hz[i]), 1.0, 0.499 * rate);
            double mag = 1.0;
            for (int s = 0; s < kSections; ++s)
                if (use[s]) mag *= std::abs(dsp::response(q[s], f, rate));
            db[i] = static_cast<float>(dsp::gain_to_db(mag, -200.0));
        }
    }

    std::uint32_t nodes(const ParamSnapshot& p, GraphNode* out, std::uint32_t max) const noexcept override {
        const EqControls c = controls(p);
        std::uint32_t n = 0;
        const auto add = [&](int section, std::uint32_t freq, std::int32_t gain, std::uint32_t q, double x, double y,
                             bool active) {
            if (n >= max) return;
            GraphNode& nd = out[n++];
            nd = GraphNode{};
            nd.band = section;
            nd.x_param = static_cast<std::int32_t>(freq);
            nd.y_param = gain;
            nd.wheel_param = static_cast<std::int32_t>(q);
            nd.x = static_cast<float>(x);
            nd.y = static_cast<float>(y);
            nd.active = active;
        };
        add(kSecHpf, kHpfFreq, -1, kHpfQ, c.hpf_freq, 0.0, hpf_on(c.hpf_freq));
        add(kSecLpf, kLpfFreq, -1, kLpfQ, c.lpf_freq, 0.0, lpf_on(c.lpf_freq));
        for (int b = 0; b < kBandSections; ++b) {
            const BandIds& id = kBandIds[b];
            add(kSecLf + b, id.freq, static_cast<std::int32_t>(id.gain), id.q, c.band[b].freq,
                type_gain(c.type, c.band[b].gain_db), p.get(kEqIn, 1.0f) >= 0.5f);
        }
        return n;
    }
};

const ChannelResponse kModel;

}  // namespace

const ResponseModel* channel_response() noexcept { return &kModel; }

}  // namespace sonora::native
