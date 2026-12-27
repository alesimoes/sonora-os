// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/stepped_eq.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "descriptor.h"
#include "design.h"
#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/smoothing.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace stepped_eq;

constexpr std::uint32_t kControl = 16;  // samples between retunes
// A switch glides to its new position: a jump of a high boost clicks
// (passiveeq/src/mid_section.h has the figures for its selectors).
constexpr double kGlideSeconds = 0.020;
constexpr std::uint32_t kMeterIn = 0, kMeterOut = 1;

class SteppedEq final : public ProcessorBase {
public:
    SteppedEq() : ProcessorBase(stepped_eq::descriptor()) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &stepped_eq::ui_hints(); }
    const ResponseModel* response() const noexcept override { return stepped_eq_response(); }

protected:
    bool on_prepare() override {
        state_.assign(channels(), {});
        const auto glide = static_cast<std::uint32_t>(std::lround(kGlideSeconds * sample_rate()));
        for (int b = 0; b < kBands; ++b) {
            log_hz_[b].set_ramp_samples(glide);
            manual_[b].set_ramp_samples(glide);
            manual_q_[b].set_ramp_samples(glide);
            manual_q_[b].reset(kManualQ[1]);
            read_switches(b, true);
        }
        dirty_ = true;
        retune(0, true);
        set_latency(0);
        return true;
    }

    void on_reset() noexcept override {
        for (auto& ch : state_)
            for (auto& s : ch) s.reset();
    }

    void on_param(std::uint32_t index, bool jump) noexcept override {
        if (state_.empty()) return;
        for (int b = 0; b < kBands; ++b) {
            const BandParams& p = kBandParams[b];
            if (index == p.freq || (p.q >= 0 && index == static_cast<std::uint32_t>(p.q))) read_switches(b, jump);
        }
        dirty_ = true;
        if (jump) retune(0, true);
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        for (std::uint32_t pos = 0; pos < frames; pos += kControl) {
            const std::uint32_t m = frames - pos < kControl ? frames - pos : kControl;
            render_block(in, out, pos, m);
        }
    }

private:
    int step(std::uint32_t index, int count) const noexcept {
        return dsp::clamp(static_cast<int>(std::lround(value(index))), 0, count - 1);
    }

    // The frequency and Q switches of one band, as glide targets.
    void read_switches(int b, bool jump) noexcept {
        const double hz = kFreqs[b][step(kBandParams[b].freq, kSteps)];
        const int q = kBandParams[b].q < 0 ? 0 : step(static_cast<std::uint32_t>(kBandParams[b].q), kQPositions);
        const double manual = q > 0 ? 1.0 : 0.0;
        if (jump) {
            log_hz_[b].reset(std::log(hz));
            manual_[b].reset(manual);
            if (q > 0) manual_q_[b].reset(kManualQ[q]);
        } else {
            log_hz_[b].set_target(std::log(hz));
            manual_[b].set_target(manual);
            // Back to AUTO keeps the held Q while the weight leaves it.
            if (q > 0) manual_q_[b].set_target(kManualQ[q]);
        }
    }

    bool moving() noexcept {
        for (int b = 0; b < kBands; ++b)
            if (log_hz_[b].moving() || manual_[b].moving() || manual_q_[b].moving() ||
                smoother(kBandParams[b].gain).moving())
                return true;
        return false;
    }

    // Advances the controls by m samples and ramps each band to its design.
    void retune(std::uint32_t m, bool jump) noexcept {
        if (!(dirty_ || jump || moving())) return;
        dirty_ = false;
        for (int b = 0; b < kBands; ++b) {
            const BandParams& p = kBandParams[b];
            auto at = [&](dsp::LinearSmoother& s) { return jump ? s.current() : s.advance(m); };
            Band v;
            v.freq_hz = std::exp(at(log_hz_[b]));
            v.gain_db = jump ? smoother(p.gain).current() : smoother(p.gain).advance(m);
            v.manual = at(manual_[b]);
            v.manual_q = at(manual_q_[b]);
            v.shelf = p.shape >= 0 && value(static_cast<std::uint32_t>(p.shape)) < 0.5f;
            const auto c = dsp::to_svf(dsp::design_matched(band_spec(b, v, sample_rate()), sample_rate()));
            if (jump || m == 0) ramp_[b].set(c);
            else ramp_[b].ramp_to(c, m);
        }
    }

    void render_block(const float* const* in, float* const* out, std::uint32_t pos, std::uint32_t m) noexcept {
        retune(m, false);
        const std::uint32_t chs = channels();
        ParamSmoother& og = smoother(kOutput);
        const dsp::SvfState::Derived* d[kBands];
        // The ramps are shared by the channels, so they advance once a sample.
        for (std::uint32_t i = 0; i < m; ++i) {
            for (int b = 0; b < kBands; ++b) d[b] = &ramp_[b].next();
            const double g = dsp::db_to_gain(og.next());
            for (std::uint32_t c = 0; c < chs; ++c) {
                double v = in[c][pos + i];
                for (int b = 0; b < kBands; ++b) v = state_[c][b].tick(*d[b], v);
                out[c][pos + i] = static_cast<float>(v * g);
            }
        }
    }

    bool dirty_ = true;
    std::array<dsp::SvfRamp, kBands> ramp_;
    std::array<dsp::LinearSmoother, kBands> log_hz_, manual_, manual_q_;
    std::vector<std::array<dsp::SvfState, kBands>> state_;  // per channel
};

}  // namespace

std::unique_ptr<Processor> make_stepped_eq() { return std::make_unique<SteppedEq>(); }

}  // namespace sonora::native
