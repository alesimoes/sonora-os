// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/resonance.h"

#include <cmath>

#include "descriptor.h"
#include "sonora/dsp/math.h"
#include "sonora/native/processor_base.h"
#include "spectral_engine.h"

namespace sonora::native {

namespace {

using namespace resonance;

class Resonance final : public ProcessorBase {
public:
    Resonance() : ProcessorBase(resonance::descriptor()) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &resonance::ui_hints(); }

protected:
    bool on_prepare() override {
        if (!engine_.prepare(sample_rate(), channels())) return false;
        set_latency(engine_.latency());
        return true;
    }

    void on_reset() noexcept override {
        engine_.reset();
        out_db_ = smoother(kOutput).current();
        out_gain_ = dsp::db_to_gain(out_db_);
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        for (std::uint32_t pos = 0; pos < frames;) {
            const std::uint32_t left = frames - pos, hop_left = engine_.until_frame();
            const std::uint32_t n = left < hop_left ? left : hop_left;
            engine_.push(in, out, pos, n);
            pos += n;
            if (n == hop_left) engine_.take_frame(settings());
        }
        output(out, frames);
    }

    void on_publish(Telemetry& t) noexcept override {
        t.meter(kMeterGr, engine_.deepest_cut_db());
        if (!engine_.consume_fresh()) return;
        t.curve(kCurveReduction, engine_.curve(0), kCurvePoints);
        t.curve(kCurveSide, engine_.curve(1), engine_.side_shown() ? kCurvePoints : 0);
    }

private:
    FrameSettings settings() noexcept {
        const std::uint32_t hop = engine_.hop();
        const double frame_rate = sample_rate() / hop;
        const auto next = [&](std::uint32_t index) { return smoother(index).advance(hop); };
        FrameSettings s;
        s.detector.depth = next(kDepth) * 0.01;
        s.detector.half_width = Detector::kMaxHalfWidth * (1.0 - next(kSharpness) * 0.01);
        s.detector.detect_db = next(kDetect);
        s.detector.max_cut_db = next(kMaxCut);
        s.detector.attack = dsp::time_constant_coeff(next(kAttack) * 1e-3, frame_rate);
        s.detector.release = dsp::time_constant_coeff(next(kRelease) * 1e-3, frame_rate);
        s.detector.log2_low = std::log2(next(kLow));
        s.detector.log2_high = std::log2(next(kHigh));
        s.mix = next(kMix) * 0.01;
        // One channel has no mid and side.
        s.mode = channels() == 2 ? static_cast<int>(value(kMode) + 0.5f) : static_cast<int>(kLinked);
        s.delta = value(kListen) >= 0.5f;
        return s;
    }

    void output(float* const* out, std::uint32_t frames) noexcept {
        ParamSmoother& o = smoother(kOutput);
        if (!o.moving() && o.current() == out_db_ && out_db_ == 0.0) return;
        for (std::uint32_t i = 0; i < frames; ++i) {
            const double db = o.next();
            if (db != out_db_) {
                out_db_ = db;
                out_gain_ = dsp::db_to_gain(db);
            }
            for (std::uint32_t c = 0; c < channels(); ++c) out[c][i] = static_cast<float>(out[c][i] * out_gain_);
        }
    }

    SpectralEngine engine_;
    double out_db_ = 0.0, out_gain_ = 1.0;
};

}  // namespace

std::unique_ptr<Processor> make_resonance() { return std::make_unique<Resonance>(); }

}  // namespace sonora::native
