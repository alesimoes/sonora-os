// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/console_eq.h"

#include <cmath>
#include <cstdint>
#include <vector>

#include "eq_chain.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/transformer.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace console_eq;

const char* const kHighNames[] = {"8 kHz", "10 kHz", "12 kHz", "16 kHz"};
const char* const kMidNames[] = {"off", "360 Hz", "700 Hz", "1.6 kHz", "3.2 kHz", "4.8 kHz", "7.2 kHz"};
const char* const kLowNames[] = {"off", "35 Hz", "60 Hz", "110 Hz", "220 Hz"};
const char* const kHpfNames[] = {"off", "50 Hz", "80 Hz", "160 Hz", "300 Hz"};
const char* const kShapeNames[] = {"shelf", "bell"};
const char* const kOffOn[] = {"off", "on"};

constexpr ParamInfo db_knob(const char* id, const char* name, float lo, float hi) {
    return {id, name, Unit::Decibel, Taper::Linear, lo, hi, 0.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0};
}
constexpr ParamInfo q_knob(const char* id, const char* name, float def) {
    return {id, name, Unit::Q, Taper::Log, 0.5f, 2.5f, def, 20.0f, true, false, false, "%.2f", nullptr, 0};
}
// A frequency selector: live, the processor glides to it.
constexpr ParamInfo pick(const char* id, const char* name, const char* const* names, int count, int def) {
    return {id, name, Unit::Choice, Taper::Stepped, 0.0f, static_cast<float>(count - 1), static_cast<float>(def),
            0.0f, false, false, false, "%.0f", names, static_cast<std::uint32_t>(count)};
}
// Shelf or bell: a different filter, so the output is faded across the change.
constexpr ParamInfo shape(const char* id, const char* name) {
    return {id, name, Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f",
            kShapeNames, 2};
}

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    db_knob("drive", "Drive", -20.0f, 10.0f),
    pick("high_freq", "High frequency", kHighNames, kHighSteps, 2),
    q_knob("high_q", "High Q", 0.71f),
    shape("high_bell", "High shape"),
    db_knob("high_gain", "High gain", -16.0f, 16.0f),
    pick("mid_freq", "Mid frequency", kMidNames, kMidSteps, 0),
    db_knob("mid_gain", "Mid gain", -18.0f, 18.0f),
    q_knob("mid_q", "Mid Q", 0.9f),
    q_knob("low_q", "Low Q", 0.71f),
    shape("low_bell", "Low shape"),
    pick("low_freq", "Low frequency", kLowNames, kLowSteps, 0),
    db_knob("low_gain", "Low gain", -16.0f, 16.0f),
    pick("hpf_freq", "High pass", kHpfNames, kHpfSteps, 0),
    q_knob("hpf_q", "High pass Q", 1.0f),
    {"eq_in", "EQ in", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 1.0f, 20.0f, true, false, false, "%.0f", kOffOn, 2},
    {"phase", "Phase invert", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 20.0f, false, false, false, "%.0f",
     kOffOn, 2},
    db_knob("output", "Output", -18.0f, 18.0f),
};

const Descriptor kDesc = {"org.sonora.console_eq", "AS Console EQ", "EQ", 1, kParams, kParamCount, 1, 2, false};

constexpr std::uint32_t kControl = 16;  // samples between retunes

constexpr std::uint32_t kMeterIn = 0, kMeterOut = 1;
const MeterDecl kMeters[] = {kInputMeter, kOutputMeter};
const CurveDecl kCurves[] = {
    {"response", "Frequency response", "Hz", "dB", 128, true, 20.0f, 20000.0f, -24.0f, 24.0f},
    {"band", "Selected section", "Hz", "dB", 128, true, 20.0f, 20000.0f, -24.0f, 24.0f}};
const ParamHint kHints[] = {
    {"drive", "Input", Widget::Knob, nullptr},       {"high_freq", "High", Widget::Choice, "response"},
    {"high_q", "High", Widget::Knob, "response"},    {"high_bell", "High", Widget::Choice, "response"},
    {"high_gain", "High", Widget::Knob, "response"}, {"mid_freq", "Mid", Widget::Choice, "response"},
    {"mid_gain", "Mid", Widget::Knob, "response"},   {"mid_q", "Mid", Widget::Knob, "response"},
    {"low_q", "Low", Widget::Knob, "response"},      {"low_bell", "Low", Widget::Choice, "response"},
    {"low_freq", "Low", Widget::Choice, "response"}, {"low_gain", "Low", Widget::Knob, "response"},
    {"hpf_freq", "High pass", Widget::Choice, "response"},
    {"hpf_q", "High pass", Widget::Knob, "response"},
    {"eq_in", "Output", Widget::Switch, "response"}, {"phase", "Output", Widget::Switch, nullptr},
    {"output", "Output", Widget::Knob, "response"},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 2, kCurves, 2};

// The transformer input: common/dsp's OutputStage with the large core of the
// transformer processor (transformer.cpp derives the Jiles-Atherton shape
// ratios): a 5 Hz corner so a flat unit keeps its bass, 0.7 V s of flux so
// DRIVE at +10 bends the bass (40 Hz, -6 dBFS: -31 dB THD+N) and at 0 does not
// (-46 dB). The reversible share and the coercivity keep the loop out of a
// 1 kHz tone at -18 dBFS (-101 dB): with 1.2 V s and the default share, DRIVE
// did nothing and 1 kHz stood at -89 dB (measured 2026-12-28).
dsp::CoreParams input_core(double r_parallel) {
    constexpr double corner_hz = 5.0, flux_vs = 0.7;
    dsp::CoreParams p;
    p.c = 0.5;
    const double chi = 4000.0 / 3.0;
    const double chi_low = p.c * chi / (1.0 - p.alpha * chi);
    p.l_core = r_parallel / (dsp::kTwoPi * corner_hz) / (1.0 + chi_low);
    p.m_sat = flux_vs / p.l_core;
    p.a = p.m_sat / 4000.0;
    p.k = 1.5e-4 * p.m_sat;
    return p;
}

class ConsoleEq final : public ProcessorBase {
public:
    ConsoleEq() : ProcessorBase(kDesc) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }
    const ResponseModel* response() const noexcept override { return console_eq_response(); }

protected:
    bool on_prepare() override {
        dsp::TransformerCircuit ckt;
        ckt.volts_per_unit = 100.0;
        ckt.r_source = 600.0;
        ckt.r_load = 10000.0;
        ckt.v_rail_idle = 1e6;
        ckt.r_supply = 0.0;
        const double rp = ckt.r_source * ckt.r_load / (ckt.r_source + ckt.r_load);
        if (!core_.prepare(sample_rate(), channels(), ckt, input_core(rp), 1)) return false;
        eq_.prepare(sample_rate(), channels());
        for (std::uint32_t c = 0; c < 2; ++c) {
            x_[c].assign(max_frames(), 0.0);
            y_[c].assign(max_frames(), 0.0);
        }
        drive_.assign(max_frames(), 1.0);
        work_.assign(static_cast<std::size_t>(channels()) * kControl, 0.0);
        for (std::uint32_t i = 0; i < kParamCount; ++i)
            if (is_selector(i)) select(i, true);
        dirty_ = true;
        retune(0, true);
        set_latency(0);
        return true;
    }

    void on_reset() noexcept override {
        core_.reset();
        eq_.reset();
    }

    void on_param(std::uint32_t index, bool jump) noexcept override {
        if (work_.empty()) return;  // before prepare(): on_prepare reads every value
        if (is_selector(index)) select(index, jump);
        dirty_ = true;
        if (jump) retune(0, true);
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        drive_core(in, frames);
        for (std::uint32_t pos = 0; pos < frames; pos += kControl) {
            const std::uint32_t m = frames - pos < kControl ? frames - pos : kControl;
            render_block(out, pos, m);
        }
    }

private:
    static bool is_selector(std::uint32_t i) noexcept {
        return i == kHpfFreq || i == kLowFreq || i == kMidFreq || i == kHighFreq;
    }

    void select(std::uint32_t index, bool jump) noexcept {
        const long i = std::lround(value(index));
        auto at = [i](const double* hz, int n) noexcept { return hz[i < 0 ? 0 : (i >= n ? n - 1 : i)]; };
        if (index == kHpfFreq) eq_.select(kSelHp, at(kHpfFreqs, kHpfSteps), jump);
        else if (index == kLowFreq) eq_.select(kSelLow, at(kLowFreqs, kLowSteps), jump);
        else if (index == kMidFreq) eq_.select(kSelMid, at(kMidFreqs, kMidSteps), jump);
        else eq_.select(kSelHigh, at(kHighFreqs, kHighSteps), jump);
    }

    // The input through the iron: y_ = core(x * drive) / drive.
    void drive_core(const float* const* in, std::uint32_t frames) noexcept {
        ParamSmoother& d = smoother(kDrive);
        for (std::uint32_t k = 0; k < frames; ++k) drive_[k] = dsp::db_to_gain(d.next());
        const double* ip[2] = {x_[0].data(), x_[1].data()};
        double* op[2] = {y_[0].data(), y_[1].data()};
        for (std::uint32_t c = 0; c < channels(); ++c)
            for (std::uint32_t k = 0; k < frames; ++k) x_[c][k] = static_cast<double>(in[c][k]) * drive_[k];
        core_.process_block(ip, op, frames, nullptr, 1);
        for (std::uint32_t c = 0; c < channels(); ++c)
            for (std::uint32_t k = 0; k < frames; ++k) y_[c][k] /= drive_[k];
    }

    bool knobs_moving() noexcept {
        for (std::uint32_t p : {kHighQ, kHighGain, kMidGain, kMidQ, kLowQ, kLowGain, kHpfQ})
            if (smoother(p).moving()) return true;
        return false;
    }

    // Advances the knobs by m samples and ramps each section to its design.
    void retune(std::uint32_t m, bool jump) noexcept {
        const bool moving = knobs_moving() || eq_.moving();
        auto get = [&](std::uint32_t p) { return jump ? smoother(p).current() : smoother(p).advance(m); };
        Settings s;
        s.hp_q = get(kHpfQ);
        s.low_q = get(kLowQ);
        s.low_db = get(kLowGain);
        s.low_bell = value(kLowBell) >= 0.5f;
        s.mid_q = get(kMidQ);
        s.mid_db = get(kMidGain);
        s.high_q = get(kHighQ);
        s.high_db = get(kHighGain);
        s.high_bell = value(kHighBell) >= 0.5f;
        if (!(dirty_ || moving)) return;
        dirty_ = eq_.retune(s, m, jump);
    }

    void render_block(float* const* out, std::uint32_t pos, std::uint32_t m) noexcept {
        retune(m, false);
        const std::uint32_t chs = channels();
        for (std::uint32_t c = 0; c < chs; ++c)
            for (std::uint32_t i = 0; i < m; ++i) work_[c * kControl + i] = y_[c][pos + i];
        eq_.process(work_.data(), kControl, chs, m);
        ParamSmoother& in = smoother(kEqIn);
        ParamSmoother& phase = smoother(kPhase);
        ParamSmoother& og = smoother(kOutput);
        for (std::uint32_t k = 0; k < m; ++k) {
            const double e = in.next();
            // 1 to -1 through silence: a polarity flip without a step.
            const double g = dsp::db_to_gain(og.next()) * (1.0 - 2.0 * phase.next());
            for (std::uint32_t c = 0; c < chs; ++c) {
                const double dry = y_[c][pos + k];
                const double v = e >= 1.0 ? work_[c * kControl + k] : dry + e * (work_[c * kControl + k] - dry);
                out[c][pos + k] = static_cast<float>(v * g);
            }
        }
    }

    dsp::OutputStage core_;
    EqChain eq_;
    bool dirty_ = true;
    std::vector<double> x_[2], y_[2], drive_, work_;
};

}  // namespace

std::unique_ptr<Processor> make_console_eq() { return std::make_unique<ConsoleEq>(); }

}  // namespace sonora::native
