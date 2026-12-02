// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/as2a.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "sonora/dsp/as2a_audio.h"
#include "sonora/dsp/as2a_sidechain.h"
#include "sonora/dsp/as2a_tubes.h"
#include "sonora/dsp/delay_line.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace as2a;

const char* const kOffOn[] = {"off", "on"};
const char* const kModes[] = {"compress", "limit"};
const char* const kHp[] = {"off", "150 Hz"};
const char* const kMeterModes[] = {"gr", "out"};
const char* const kQualities[] = {"eco (no latency)", "standard (4x)", "high (8x)"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    // 70: a few dB of levelling on material peaking near -12 dBFS. The audio
    // path and the side chain smooth the controls they own, so the values
    // below are read as targets.
    {"peak_reduction", "Peak reduction", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 70.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"gain", "Gain", Unit::Decibel, Taper::Linear, -12.0f, 24.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"mode", "Mode", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, true, false, false, "%.0f", kModes, 2},
    {"sc_hp", "Side-chain high-pass", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, true, false, false, "%.0f", kHp, 2},
    // The view's state: saved with the plugin, never read by the audio.
    {"meter_mode", "Meter", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, false, "%.0f", kMeterModes, 2},
    {"link", "Stereo link", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 1.0f, 0.0f, true, false, true, "%.0f", kOffOn, 2},
    {"mix", "Mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"external_sc", "External key", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kOffOn, 2},
    {"quality", "Quality", Unit::Choice, Taper::Stepped, 0.0f, 2.0f, 0.0f, 0.0f, false, true, false, "%.0f", kQualities, 3},
};

const Descriptor kDesc = {"org.sonora.as2a", "AS-2A", "Dynamics", 1, kParams, kParamCount, 1, 2, true};

constexpr std::uint32_t kMaxCh = 2;

const MeterDecl kMeters[] = {kGainReductionMeter, kInputMeter, kOutputMeter,
                             {"lamp", "Drive lamp", "", MeterKind::Other, 0.0f, 1.0f}};
const ParamHint kHints[] = {
    {"peak_reduction", "Compression", Widget::Knob, nullptr},
    {"gain", "Compression", Widget::Knob, nullptr},
    {"mode", "Mode", Widget::Switch, nullptr},
    {"sc_hp", "Side-chain", Widget::Switch, nullptr},
    {"meter_mode", "Meter", Widget::Switch, nullptr},
    {"external_sc", "Side-chain", Widget::Switch, nullptr},
    {"link", "Stereo", Widget::Switch, nullptr},
    {"mix", "Stereo", Widget::Knob, nullptr},
    {"quality", "Quality", Widget::Choice, nullptr},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 4, nullptr, 0};

// The photocell as the audio path sees it: the 100k leak is in parallel.
double effective_ohms(double cell) noexcept { return 1.0 / (1.0 / cell + 1.0e-5); }

class As2a final : public ProcessorBase {
public:
    As2a() : ProcessorBase(kDesc) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }

protected:
    void on_publish(Telemetry& t) noexcept override {
        t.meter(kMeterGr, gr_ > 0.0f ? gr_ : 0.0f);
        t.meter(kMeterLamp, lamp_);
    }

    bool on_prepare() override {
        long q = std::lround(value(kQuality));
        q = q < 0 ? 0 : (q > 2 ? 2 : q);
        const std::uint32_t chs = channels();
        for (std::uint32_t c = 0; c < chs; ++c) {
            if (!path_[c].prepare(sample_rate(), kFactors[q], kSubBlock)) return false;
            sc_[c].prepare(sample_rate(), static_cast<int>(kSubBlock));
        }
        latency_ = path_[0].latency();
        set_latency(latency_);
        for (std::uint32_t c = 0; c < chs; ++c) dry_[c].prepare(latency_ + 1);
        mix_.assign(max_frames(), 0.0);
        key_scale_ = measure_node_a_per_input();
        // The targets first: reset() then lands the smoothed controls on them, as a fresh run does.
        apply_controls();
        restart();
        return true;
    }

    void on_reset() noexcept override { restart(); }

    void render(const float* const* in, float* const* out, const float* const* sc, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const std::uint32_t chs = channels();
        const bool keyed = value(kExternalSc) >= 0.5f;
        const bool limit_closed = value(kMode) < 0.5f;
        apply_controls();
        for (std::uint32_t k = 0; k < frames; ++k) mix_[k] = smoother(kMix).next() * 0.01;
        // The segments end on the sub-block grid wherever the host's block
        // ends, so the block size does not move the loop's delay.
        std::uint32_t pos = 0;
        while (pos < frames) {
            const std::uint32_t m = std::min(frames - pos, kSubBlock - phase_);
            for (std::uint32_t c = 0; c < chs; ++c)
                path_[c].process(in[c] + pos, out[c] + pos, static_cast<int>(m), shunt_[c], stage_[c] + phase_);
            if (keyed) stage_key(sc, chs, pos, m, limit_closed);
            phase_ += m;
            pos += m;
            if (phase_ == kSubBlock) close_sub_block(chs);
        }
        for (std::uint32_t c = 0; c < chs; ++c) {
            for (std::uint32_t k = 0; k < frames; ++k) {
                // The dry signal delayed by the oversampler's latency, so the mix never combs.
                dry_[c].push(in[c][k]);
                const double dry = dry_[c].read(latency_);
                out[c][k] = static_cast<float>(dry + mix_[k] * (static_cast<double>(out[c][k]) - dry));
            }
        }
    }

private:
    // Targets only: the audio path and the side chain smooth what they own.
    void apply_controls() noexcept {
        const bool limit_closed = value(kMode) < 0.5f;
        for (std::uint32_t c = 0; c < channels(); ++c) {
            path_[c].set_limit_closed(limit_closed);
            path_[c].set_output_gain_db(value(kGain));
            sc_[c].set_peak_reduction(value(kPeakReduction) * 0.01f);
            sc_[c].set_hp_150(value(kScHp) >= 0.5f);
            sc_[c].set_limit_closed(limit_closed);
        }
    }

    // The key at the node-A scale of the input, through the share of the
    // divider the held cell gives the input (the reissue's key law).
    void stage_key(const float* const* sc, std::uint32_t chs, std::uint32_t pos, std::uint32_t m,
                   bool limit_closed) noexcept {
        const double dark = effective_ohms(dsp::as2a::kCellDarkOhms);
        const double share = dsp::As2aSideChain::node_a_per_input(effective_ohms(shunt_[0][0]), limit_closed) /
                             dsp::As2aSideChain::node_a_per_input(dark, limit_closed);
        const float g = static_cast<float>(key_scale_ * share);
        for (std::uint32_t c = 0; c < chs; ++c)
            for (std::uint32_t i = 0; i < m; ++i) stage_[c][phase_ + i] = sc[c][pos + i] * g;
    }

    // The side chain consumes the sub-block's node A; its last shunt value is
    // held for the next sub-block.
    void close_sub_block(std::uint32_t chs) noexcept {
        phase_ = 0;
        float shunt[kSubBlock], gr[kSubBlock], lamp[kSubBlock];
        if (chs == 2 && value(kLink) >= 0.5f) {
            // One cell for both channels; the second chain idles while linked.
            float feed[kSubBlock];
            for (std::uint32_t i = 0; i < kSubBlock; ++i) feed[i] = 0.5f * (stage_[0][i] + stage_[1][i]);
            sc_[0].process(feed, shunt, static_cast<int>(kSubBlock), gr, lamp);
            hold(0, shunt[kSubBlock - 1]);
            hold(1, shunt[kSubBlock - 1]);
            gr_ = gr[kSubBlock - 1];
            lamp_ = lamp[kSubBlock - 1];
            return;
        }
        gr_ = lamp_ = 0.0f;
        for (std::uint32_t c = 0; c < chs; ++c) {
            sc_[c].process(stage_[c], shunt, static_cast<int>(kSubBlock), gr, lamp);
            hold(c, shunt[kSubBlock - 1]);
            gr_ = std::fmax(gr_, gr[kSubBlock - 1]);
            lamp_ = std::fmax(lamp_, lamp[kSubBlock - 1]);
        }
    }

    void hold(std::uint32_t c, float ohms) noexcept { std::fill(shunt_[c], shunt_[c] + kSubBlock, ohms); }

    void restart() noexcept {
        for (std::uint32_t c = 0; c < channels(); ++c) {
            path_[c].reset();
            sc_[c].reset();
            dry_[c].reset();
            hold(c, dsp::As2aCellState{}.shunt_ohms);
            std::fill(stage_[c], stage_[c] + kSubBlock, 0.0f);
        }
        phase_ = 0;
        gr_ = lamp_ = 0.0f;
    }

    // Node A per unit of input (volts per full scale, plan scale) of the dark
    // cell, from a short tone: the key's scale. Not real-time (prepare()).
    double measure_node_a_per_input() {
        constexpr int kN = 4096;
        std::vector<float> x(kN), y(kN), a(kN);
        for (int i = 0; i < kN; ++i)
            x[i] = static_cast<float>(0.03 * std::sin(2.0 * 3.14159265358979323846 * 1000.0 * i / sample_rate()));
        path_[0].process(x.data(), y.data(), kN, nullptr, a.data());
        double ra = 0.0, rx = 0.0;
        for (int i = kN / 2; i < kN; ++i) {
            ra += static_cast<double>(a[i]) * a[i];
            rx += static_cast<double>(x[i]) * x[i];
        }
        return rx > 0.0 ? std::sqrt(ra / rx) : 1.0;
    }

    dsp::As2aAudioPath path_[kMaxCh];
    dsp::As2aSideChain sc_[kMaxCh];
    dsp::DelayLine dry_[kMaxCh];
    std::vector<double> mix_;
    // Node A of the sub-block in progress, and the shunt held for it.
    float stage_[kMaxCh][kSubBlock] = {};
    float shunt_[kMaxCh][kSubBlock] = {};
    std::uint32_t phase_ = 0;
    std::uint32_t latency_ = 0;
    double key_scale_ = 1.0;
    float gr_ = 0.0f, lamp_ = 0.0f;
};

}  // namespace

std::unique_ptr<Processor> make_as2a() { return std::make_unique<As2a>(); }

}  // namespace sonora::native
