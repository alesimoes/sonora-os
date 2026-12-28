// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/vocal_rider.h"

#include "descriptor.h"
#include "rider_law.h"
#include "sonora/dsp/biquad.h"
#include "sonora/dsp/loudness.h"
#include "sonora/dsp/math.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace vocal_rider;

constexpr std::uint32_t kMaxCh = 2;

class VocalRider final : public ProcessorBase {
public:
    VocalRider() : ProcessorBase(rider_descriptor()) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &rider_ui(); }

protected:
    bool on_prepare() override {
        dsp::k_weighting(sample_rate(), shelf_, high_pass_);
        law_.prepare(sample_rate());
        law_.set_fast(value(kAttack) >= 0.5f);
        return true;
    }

    void on_reset() noexcept override {
        for (std::uint32_t c = 0; c < kMaxCh; ++c) {
            s1_[c].reset();
            s2_[c].reset();
        }
        law_.reset();
    }

    void on_param(std::uint32_t index, bool) noexcept override {
        if (index == kAttack) law_.set_fast(value(kAttack) >= 0.5f);
    }

    void on_publish(Telemetry& t) noexcept override {
        t.meter(kMeterRide, static_cast<float>(law_.ride_db()));
        t.meter(kMeterLevel, static_cast<float>(law_.level()));
        t.meter(kMeterActive, law_.active() ? 1.0f : 0.0f);
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const std::uint32_t chs = channels() < kMaxCh ? channels() : kMaxCh;
        for (std::uint32_t i = 0; i < frames; ++i) {
            double power = 0.0;
            for (std::uint32_t c = 0; c < chs; ++c) {
                const double w = s2_[c].tick(high_pass_, s1_[c].tick(shelf_, in[c][i]));
                power += w * w;
            }
            power /= chs;  // one voice on two channels reads as on one
            const double target = smoother(kTarget).next();
            const double down = smoother(kRangeMin).next();
            const double up = smoother(kRangeMax).next();
            const double idle = smoother(kIdleLevel).next();
            const double output = smoother(kOutput).next();
            const double g = dsp::db_to_gain(law_.tick(power, target, down, up, idle) + output);
            for (std::uint32_t c = 0; c < chs; ++c) out[c][i] = static_cast<float>(in[c][i] * g);
        }
    }

private:
    dsp::BiquadCoeffs shelf_, high_pass_;
    dsp::BiquadState s1_[kMaxCh], s2_[kMaxCh];
    RiderLaw law_;
};

}  // namespace

std::unique_ptr<Processor> make_vocal_rider() { return std::make_unique<VocalRider>(); }

}  // namespace sonora::native
