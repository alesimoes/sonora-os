// SPDX-License-Identifier: GPL-3.0-or-later
//
// The processor: six sections as trapezoidal SVFs whose coefficients ramp
// over each control block (common/dsp/biquad.h), so no knob zippers. The
// air shelf is redesigned only when its corner, gain or Q moved: it is the
// one design that costs more than a handful of operations (air_shelf.h).
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

#include "air_bands.h"
#include "air_params.h"
#include "air_shelf.h"
#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/smoothing.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace air;

constexpr std::uint32_t kControl = 32;  // samples between retunes
constexpr double kGlideSeconds = 0.02;  // the air corner's, on a log scale

class Air final : public ProcessorBase {
public:
    Air() : ProcessorBase(descriptor_table()) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &ui_table(); }
    const ResponseModel* response() const noexcept override { return air_response(); }

protected:
    bool on_prepare() override {
        st_.assign(channels(), {});
        work_.assign(static_cast<std::size_t>(channels()) * max_frames(), 0.0);
        shelves_.prepare(sample_rate());
        glide_.set_ramp_samples(static_cast<std::uint32_t>(kGlideSeconds * sample_rate()));
        glide_.reset(std::log(air_hz()));
        designed_air_ = {};
        dirty_ = true;
        retune(0, true);
        set_latency(0);
        return true;
    }

    void on_reset() noexcept override {
        for (auto& ch : st_)
            for (auto& s : ch) s.reset();
    }

    void on_param(std::uint32_t index, bool jump) noexcept override {
        if (index == kAirFreq) {
            if (jump) glide_.reset(std::log(air_hz()));
            else glide_.set_target(std::log(air_hz()));
        }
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
    double air_hz() const noexcept {
        const long i = std::lround(value(kAirFreq));
        return kAirFreqs[dsp::clamp(static_cast<int>(i), 0, kAirFreqCount - 1)];
    }

    bool params_moving() noexcept {
        for (std::uint32_t p : {kG10, kG40, kG160, kG650, kG2k5, kAir, kLowLaw, kLowQ, kHighLaw, kHighQ})
            if (smoother(p).moving()) return true;
        return glide_.moving();
    }

    // Advances the knobs by m samples and ramps each section to its new design.
    void retune(std::uint32_t m, bool jump) noexcept {
        const bool moving = params_moving();
        auto get = [&](std::uint32_t p) { return jump ? smoother(p).current() : smoother(p).advance(m); };
        const double gain[kBands] = {get(kG10), get(kG40), get(kG160), get(kG650), get(kG2k5), get(kAir)};
        const double low_law = get(kLowLaw), low_q = get(kLowQ), high_law = get(kHighLaw), high_q = get(kHighQ);
        const double log_hz = jump ? glide_.current() : glide_.advance(m);
        if (!(dirty_ || moving)) return;
        dirty_ = false;
        // The selector's own figure when still, not exp(log()) of it.
        const double hz = glide_.moving() ? std::exp(log_hz) : air_hz();
        const std::uint32_t ramp = jump ? 0 : m;
        for (int b = 0; b < kBands; ++b) {
            const bool low = b < kBells;
            const double q = section_q(b, low ? low_law : high_law, low ? low_q : high_q);
            if (b == kBands - 1) {
                const std::array<double, 3> now = {hz, gain[b], q};
                if (!jump && now == designed_air_) continue;
                designed_air_ = now;
            }
            const auto c = dsp::to_svf(section(b, gain[b], q, hz, sample_rate(), shelves_));
            if (ramp == 0) ramp_[b].set(c);
            else ramp_[b].ramp_to(c, ramp);
        }
    }

    void render_block(const float* const* in, float* const* out, std::uint32_t pos, std::uint32_t m) noexcept {
        retune(m, false);
        const std::uint32_t chs = channels();
        for (std::uint32_t c = 0; c < chs; ++c) {
            double* w = &work_[static_cast<std::size_t>(c) * max_frames()];
            for (std::uint32_t i = 0; i < m; ++i) w[i] = in[c][pos + i];
        }
        // The ramps are shared by the channels, so they advance once a sample.
        const dsp::SvfState::Derived* d[kBands];
        ParamSmoother& og = smoother(kOutput);
        for (std::uint32_t i = 0; i < m; ++i) {
            for (int b = 0; b < kBands; ++b) d[b] = &ramp_[b].next();
            const double g = dsp::db_to_gain(og.next());
            for (std::uint32_t c = 0; c < chs; ++c) {
                double v = work_[static_cast<std::size_t>(c) * max_frames() + i];
                for (int b = 0; b < kBands; ++b) v = st_[c][b].tick(*d[b], v);
                out[c][pos + i] = static_cast<float>(v * g);
            }
        }
    }

    bool dirty_ = true;
    ShelfDesigner shelves_;
    dsp::LinearSmoother glide_;  // log of the air corner in Hz
    std::array<double, 3> designed_air_{};
    std::array<dsp::SvfRamp, kBands> ramp_;
    std::vector<std::array<dsp::SvfState, kBands>> st_;
    std::vector<double> work_;
};

}  // namespace

std::unique_ptr<Processor> make_air() { return std::make_unique<Air>(); }

}  // namespace sonora::native
