// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/passiveeq.h"

#include <array>
#include <cstdint>
#include <cmath>
#include <vector>

#include "mid_section.h"
#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/transformer.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace passiveeq;

const char* const kLfNames[] = {"20 Hz", "30 Hz", "60 Hz", "100 Hz"};
const char* const kHfNames[] = {"3 kHz", "4 kHz", "5 kHz", "8 kHz", "10 kHz", "12 kHz", "16 kHz"};
const char* const kHfAttenNames[] = {"5 kHz", "10 kHz", "20 kHz"};
const char* const kMidLoNames[] = {"200 Hz", "300 Hz", "500 Hz", "700 Hz", "1 kHz"};
const char* const kMidDipNames[] = {"200 Hz", "300 Hz", "500 Hz", "700 Hz", "1 kHz", "1.5 kHz",
                                    "2 kHz",  "3 kHz",  "4 kHz",  "5 kHz",  "7 kHz"};
const char* const kMidHiNames[] = {"1.5 kHz", "2 kHz", "3 kHz", "4 kHz", "5 kHz"};
const char* const kOffOn[] = {"off", "on"};

constexpr ParamInfo db_knob(const char* id, const char* name, float lo, float hi, float def) {
    return {id, name, Unit::Decibel, Taper::Linear, lo, hi, def, 20.0f, true, false, false, "%.1f dB", nullptr, 0};
}
// A frequency selector: live, the processor glides to it (FreqGlide).
constexpr ParamInfo pick(const char* id, const char* name, const char* const* names, std::uint32_t count) {
    return {id, name, Unit::Choice, Taper::Stepped, 0.0f, static_cast<float>(count - 1), 0.0f, 0.0f, false, false,
            false, "%.0f", names, count};
}

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    db_knob("lf_boost", "Low boost", 0.0f, 14.0f, 0.0f),
    db_knob("lf_atten", "Low cut", 0.0f, 16.0f, 0.0f),
    pick("lf_freq", "Low frequency", kLfNames, 4),
    db_knob("hf_boost", "High boost", 0.0f, 16.0f, 0.0f),
    {"hf_q", "High bandwidth (Q)", Unit::Q, Taper::Log, 0.3f, 3.0f, 0.8f, 20.0f, true, false, false, "%.2f", nullptr, 0},
    pick("hf_freq", "High boost frequency", kHfNames, 7),
    db_knob("hf_atten", "High cut", 0.0f, 20.0f, 0.0f),
    pick("hf_atten_freq", "High cut frequency", kHfAttenNames, 3),
    // The core is built in prepare(), so this one waits for it.
    {"iron", "Iron", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, true, false, "%.0f", kOffOn, 2},
    db_knob("drive", "Drive", 0.0f, 24.0f, 6.0f),
    db_knob("output", "Output", -12.0f, 12.0f, 0.0f),
    // State version 2 (ADR-0390). The knobs' 0 is the rack out of circuit, so
    // a session without them sounds as it did whatever the switch says.
    {"mid_in", "Mid in", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 1.0f, 20.0f, true, false, false, "%.0f", kOffOn, 2},
    db_knob("mid_lo_boost", "Mid low peak", 0.0f, 10.0f, 0.0f),
    pick("mid_lo_freq", "Mid low peak frequency", kMidLoNames, 5),
    db_knob("mid_dip", "Mid dip", 0.0f, 10.0f, 0.0f),
    pick("mid_dip_freq", "Mid dip frequency", kMidDipNames, 11),
    db_knob("mid_hi_boost", "Mid high peak", 0.0f, 10.0f, 0.0f),
    pick("mid_hi_freq", "Mid high peak frequency", kMidHiNames, 5),
};

const Descriptor kDesc = {"org.sonora.passiveeq", "AS Tube EQ", "EQ", 2, kParams, kParamCount, 1, 2, false};

constexpr std::uint32_t kControl = 16;  // samples between retunes
constexpr int kBands = 4;

// What an editor draws (ui_hints.h): level meters and the response, which
// the host's control thread computes from the ResponseModel
// (passiveeq_response.cpp), never process(): both racks in one curve. Curve
// slot 1 is the selected section.
constexpr std::uint32_t kMeterIn = 0, kMeterOut = 1;
const MeterDecl kMeters[] = {kInputMeter, kOutputMeter};
const CurveDecl kCurves[] = {
    {"response", "Frequency response", "Hz", "dB", 128, true, 20.0f, 20000.0f, -24.0f, 24.0f},
    {"band", "Selected section", "Hz", "dB", 128, true, 20.0f, 20000.0f, -24.0f, 24.0f}};
const ParamHint kHints[] = {
    {"lf_boost", "Low", Widget::Knob, "response"},
    {"lf_atten", "Low", Widget::Knob, "response"},
    {"lf_freq", "Low", Widget::Choice, "response"},
    {"hf_boost", "High", Widget::Knob, "response"},
    {"hf_q", "High", Widget::Knob, "response"},
    {"hf_freq", "High", Widget::Choice, "response"},
    {"hf_atten", "High cut", Widget::Knob, "response"},
    {"hf_atten_freq", "High cut", Widget::Choice, "response"},
    {"iron", "Output", Widget::Choice, nullptr},
    {"drive", "Output", Widget::Knob, nullptr},
    {"output", "Output", Widget::Knob, "response"},
    {"mid_in", "Mid", Widget::Switch, "response"},
    {"mid_lo_boost", "Mid", Widget::Knob, "response"},
    {"mid_lo_freq", "Mid", Widget::Choice, "response"},
    {"mid_dip", "Mid", Widget::Knob, "response"},
    {"mid_dip_freq", "Mid", Widget::Choice, "response"},
    {"mid_hi_boost", "Mid", Widget::Knob, "response"},
    {"mid_hi_freq", "Mid", Widget::Choice, "response"},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 2, kCurves, 2};

// The transformer processor's large core, with the same Jiles-Atherton
// shape ratios (see transformer.cpp for the derivation).
dsp::CoreParams large_core(double r_parallel) {
    constexpr double corner_hz = 5.0, flux_vs = 1.2;
    dsp::CoreParams p;
    const double chi = 4000.0 / 3.0;
    const double chi_low = p.c * chi / (1.0 - p.alpha * chi);
    const double l_low = r_parallel / (dsp::kTwoPi * corner_hz);
    p.l_core = l_low / (1.0 + chi_low);
    p.m_sat = flux_vs / p.l_core;
    p.a = p.m_sat / 4000.0;
    p.k = 7.5e-5 * p.m_sat;
    return p;
}

class PassiveEq final : public ProcessorBase {
public:
    PassiveEq() : ProcessorBase(kDesc) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }
    const ResponseModel* response() const noexcept override { return passiveeq_response(); }

protected:
    bool on_prepare() override {
        iron_ = value(kIron) >= 0.5f;
        st_.assign(channels(), {});
        work_.assign(static_cast<std::size_t>(channels()) * max_frames(), 0.0);
        if (iron_) {
            dsp::TransformerCircuit ckt;
            ckt.volts_per_unit = 100.0;
            ckt.r_source = 600.0;
            ckt.r_load = 10000.0;
            ckt.v_rail_idle = 1e6;
            ckt.r_supply = 0.0;
            const double rp = ckt.r_source * ckt.r_load / (ckt.r_source + ckt.r_load);
            if (!stage_.prepare(sample_rate(), channels(), ckt, large_core(rp), 1)) return false;
            for (auto* v : {&drive_, &inv_drive_, &post_}) v->assign(max_frames(), 0.0);
            for (std::uint32_t ch = 0; ch < 2; ++ch) {
                x_[ch].assign(max_frames(), 0.0);
                y_[ch].assign(max_frames(), 0.0);
            }
        }
        mid_.prepare(sample_rate(), channels());
        for (std::uint32_t s = 0; s < kSelectorCount; ++s) {
            glide_[s].prepare(sample_rate());
            glide_[s].set(selected_hz(s), true);
        }
        dirty_ = true;
        retune(0, true);
        set_latency(0);
        return true;
    }

    void on_reset() noexcept override {
        for (auto& ch : st_)
            for (auto& s : ch) s.reset();
        mid_.reset();
        if (iron_) stage_.reset();
    }

    void on_param(std::uint32_t index, bool jump) noexcept override {
        for (std::uint32_t s = 0; s < kSelectorCount; ++s)
            if (kSelectors[s].param == index) glide_[s].set(selected_hz(s), jump);
        if (jump && !st_.empty()) {
            dirty_ = true;
            retune(0, true);
        }
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        for (std::uint32_t pos = 0; pos < frames; pos += kControl) {
            const std::uint32_t m = frames - pos < kControl ? frames - pos : kControl;
            render_block(in, out, pos, m);
        }
    }

private:
    // The frequency selectors and what their positions stand for.
    struct Selector {
        std::uint32_t param;
        const double* hz;
        int count;
    };
    enum : std::uint32_t { kSelLf, kSelHf, kSelHfAtten, kSelMidLo, kSelMidDip, kSelMidHi, kSelectorCount };
    static constexpr Selector kSelectors[kSelectorCount] = {
        {kLfFreq, kLfFreqs, 4},        {kHfFreq, kHfFreqs, 7},          {kHfAttenFreq, kHfAttenFreqs, 3},
        {kMidLoFreq, kMidLoFreqs, 5},  {kMidDipFreq, kMidDipFreqs, 11}, {kMidHiFreq, kMidHiFreqs, 5},
    };
    double selected_hz(std::uint32_t s) const noexcept {
        const long i = std::lround(value(kSelectors[s].param));
        return kSelectors[s].hz[i < 0 ? 0 : (i >= kSelectors[s].count ? kSelectors[s].count - 1 : i)];
    }

    bool params_moving() noexcept {
        for (std::uint32_t s : {kSelLf, kSelHf, kSelHfAtten})
            if (glide_[s].moving()) return true;
        for (std::uint32_t p : {kLfBoost, kLfAtten, kHfBoost, kHfQ, kHfAtten})
            if (smoother(p).moving()) return true;
        return false;
    }

    // Advances the knobs by m samples and ramps each section to its new design.
    void retune(std::uint32_t m, bool jump) noexcept {
        retune_mid(m, jump);
        const bool moving = params_moving();
        auto get = [&](std::uint32_t p) { return jump ? smoother(p).current() : smoother(p).advance(m); };
        const double lb = get(kLfBoost), la = get(kLfAtten), hb = get(kHfBoost), hq = get(kHfQ), ha = get(kHfAtten);
        const double lf = selector_hz(kSelLf, m, jump);
        const double hf = selector_hz(kSelHf, m, jump);
        const double haf = selector_hz(kSelHfAtten, m, jump);
        if (!(dirty_ || moving)) return;
        dirty_ = false;
        const dsp::FilterSpec specs[kBands] = {
            {dsp::Shape::LowShelf, lf, kLfBoostQ, lb},
            {dsp::Shape::LowShelf, lf * kCutRatio, kLfCutQ, -la * kCutScale},
            {dsp::Shape::Peak, hf, hq, hb},
            {dsp::Shape::HighShelf, haf, kHfCutQ, -ha},
        };
        const std::uint32_t ramp = jump ? 0 : m;
        for (int b = 0; b < kBands; ++b) {
            // A corner at or above Nyquist cannot be designed at this rate;
            // it is moved just under it.
            dsp::FilterSpec s = specs[b];
            s.freq_hz = std::fmin(s.freq_hz, 0.45 * sample_rate());
            const auto c = dsp::to_svf(dsp::design_matched(s, sample_rate()));
            if (ramp == 0) ramp_[b].set(c);
            else ramp_[b].ramp_to(c, ramp);
        }
    }

    double selector_hz(std::uint32_t s, std::uint32_t m, bool jump) noexcept {
        return jump ? glide_[s].current() : glide_[s].advance(m);
    }

    // The mid rack's switch fades its knobs to 0 and back.
    void retune_mid(std::uint32_t m, bool jump) noexcept {
        auto get = [&](std::uint32_t p) { return jump ? smoother(p).current() : smoother(p).advance(m); };
        const double on = get(kMidIn);
        const MidSection::Values knobs = {on * get(kMidLoBoost), on * get(kMidDip), on * get(kMidHiBoost)};
        const MidSection::Values freqs = {selector_hz(kSelMidLo, m, jump), selector_hz(kSelMidDip, m, jump),
                                          selector_hz(kSelMidHi, m, jump)};
        mid_.retune(freqs, knobs, m, jump);
    }

    void render_block(const float* const* in, float* const* out, std::uint32_t pos, std::uint32_t m) noexcept {
        retune(m, false);
        const std::uint32_t chs = channels();
        const dsp::SvfState::Derived* d[kBands];
        for (std::uint32_t c = 0; c < chs; ++c) {
            double* w = &work_[static_cast<std::size_t>(c) * max_frames()];
            for (std::uint32_t i = 0; i < m; ++i) w[i] = in[c][pos + i];
        }
        // The ramps are shared by the channels, so they advance once a sample.
        for (std::uint32_t i = 0; i < m; ++i) {
            for (int b = 0; b < kBands; ++b) d[b] = &ramp_[b].next();
            for (std::uint32_t c = 0; c < chs; ++c) {
                double& v = work_[static_cast<std::size_t>(c) * max_frames() + i];
                for (int b = 0; b < kBands; ++b) v = st_[c][b].tick(*d[b], v);
            }
        }
        mid_.process(work_.data(), max_frames(), chs, m);
        ParamSmoother& og = smoother(kOutput);
        ParamSmoother& dg = smoother(kDrive);
        if (iron_) {
            for (std::uint32_t k = 0; k < m; ++k) {
                drive_[k] = dsp::db_to_gain(dg.next());
                post_[k] = dsp::db_to_gain(og.next());
                inv_drive_[k] = post_[k] / drive_[k];
            }
            const double* ip[2] = {x_[0].data(), x_[1].data()};
            double* op[2] = {y_[0].data(), y_[1].data()};
            for (std::uint32_t c = 0; c < chs; ++c)
                for (std::uint32_t k = 0; k < m; ++k)
                    x_[c][k] = work_[static_cast<std::size_t>(c) * max_frames() + k] * drive_[k];
            stage_.process_block(ip, op, m, nullptr, 1);
            for (std::uint32_t c = 0; c < chs; ++c)
                for (std::uint32_t k = 0; k < m; ++k) out[c][pos + k] = static_cast<float>(y_[c][k] * inv_drive_[k]);
        } else {
            for (std::uint32_t k = 0; k < m; ++k) {
                const double g = dsp::db_to_gain(og.next());
                for (std::uint32_t c = 0; c < chs; ++c)
                    out[c][pos + k] = static_cast<float>(work_[static_cast<std::size_t>(c) * max_frames() + k] * g);
            }
            dg.advance(m);
        }
    }

    bool iron_ = false;
    bool dirty_ = true;
    dsp::SvfRamp ramp_[kBands];
    MidSection mid_;
    FreqGlide glide_[kSelectorCount];
    std::vector<std::array<dsp::SvfState, kBands>> st_;
    std::vector<double> work_;
    dsp::OutputStage stage_;
    std::vector<double> x_[2], y_[2], drive_, inv_drive_, post_;
};

}  // namespace

std::unique_ptr<Processor> make_passiveeq() { return std::make_unique<PassiveEq>(); }

}  // namespace sonora::native
