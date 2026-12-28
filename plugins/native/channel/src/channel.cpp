// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Channel's routing (ADR-0406 section 3). Each sample, in order:
//   input and polarity
//   filters, when they feed the path
//   the equaliser, when it is before the dynamics (filters first, when they
//     feed the EQ)
//   the dynamics, keyed by the signal here or by the side chain (filtered,
//     when the filters feed the key)
//   the equaliser, when it is after the dynamics
//   output
#include "sonora/native/channel.h"

#include "descriptor.h"
#include "dynamics_section.h"
#include "eq_section.h"
#include "sonora/dsp/math.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace channel;

constexpr std::uint32_t kControl = 16;
constexpr std::uint32_t kMaxCh = 2;

// The controls a filter or band design reads.
constexpr std::uint32_t kDesignParams[] = {kHpfFreq, kHpfQ,   kLpfFreq, kLpfQ,    kLfGain, kLfFreq, kLfQ,    kLmfGain,
                                           kLmfFreq, kLmfQ,   kHmfGain, kHmfFreq, kHmfQ,   kHfGain, kHfFreq, kHfQ};

class Channel final : public ProcessorBase {
public:
    Channel() : ProcessorBase(channel::descriptor()) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &channel::ui_hints(); }
    const ResponseModel* response() const noexcept override { return channel_response(); }

protected:
    bool on_prepare() override {
        eq_.prepare(sample_rate());
        dyn_.prepare(sample_rate());
        design(0);
        update_times();
        return true;
    }

    void on_reset() noexcept override {
        eq_.reset();
        dyn_.reset(smoother(kGateRange).current());
    }

    void on_param(std::uint32_t index, bool jump) noexcept override {
        if (!jump) return;
        if (is_design(index) || index == kEqType || index == kHfBell || index == kLfBell) design(0);
        if (index == kCompFast || index == kCompRelease || index == kCompLinRelease || index == kGateFast ||
            index == kGateRelease)
            update_times();
    }

    void on_publish(Telemetry& t) noexcept override {
        t.meter(kMeterGr, static_cast<float>(dyn_.comp_reduction_db()));
        t.meter(kMeterGateGr, static_cast<float>(dyn_.gate_reduction_db()));
    }

    void render(const float* const* in, float* const* out, const float* const* sc, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const std::uint32_t chs = channels();
        const bool external = value(kExternalSc) >= 0.5f;
        // A listen left on is never printed (ADR-0389 section 6).
        const bool listen = value(kListen) >= 0.5f && !transport().offline;
        const bool eq_first = static_cast<int>(value(kOrder) + 0.5f) == kEqThenDyn;
        const int feed = static_cast<int>(value(kFilterPos) + 0.5f);
        const double sign = value(kPhase) >= 0.5f ? -1.0 : 1.0;
        for (std::uint32_t pos = 0; pos < frames; pos += kControl) {
            const std::uint32_t m = frames - pos < kControl ? frames - pos : kControl;
            control(m);
            for (std::uint32_t i = 0; i < m; ++i) {
                const std::uint32_t k = pos + i;
                const double input = dsp::db_to_gain(smoother(kInput).next()) * sign;
                const double output = dsp::db_to_gain(smoother(kOutput).next());
                const double eqw = smoother(kEqIn).next();
                const DynamicsSettings s = settings();
                eq_.tick();

                double v[kMaxCh], key[kMaxCh], gain[kMaxCh];
                for (std::uint32_t c = 0; c < chs; ++c) {
                    double x = in[c][k] * input;
                    if (feed == kFiltersPath) x = eq_.filters(c, x);
                    if (eq_first) x = equalise(c, x, feed, eqw);
                    v[c] = x;
                    double side = external ? static_cast<double>(sc[c][k]) : x;
                    if (feed == kFiltersKey) side = eq_.filters(c, side);
                    key[c] = side;
                }
                dyn_.process(s, key, chs, gain);
                for (std::uint32_t c = 0; c < chs; ++c) {
                    double y = v[c] * gain[c];
                    if (!eq_first) y = equalise(c, y, feed, eqw);
                    out[c][k] = static_cast<float>(listen ? key[c] : y * output);
                }
            }
        }
    }

private:
    static bool is_design(std::uint32_t index) noexcept {
        for (std::uint32_t p : kDesignParams)
            if (p == index) return true;
        return false;
    }

    double equalise(std::uint32_t c, double x, int feed, double eqw) noexcept {
        if (feed == kFiltersEq) x = eq_.filters(c, x);
        return x + eqw * (eq_.bands(c, x) - x);
    }

    // Once per control block: move the designs and the times that are ramping.
    void control(std::uint32_t m) noexcept {
        bool moving = false;
        for (std::uint32_t p : kDesignParams) {
            moving = moving || smoother(p).moving();
            smoother(p).advance(m);
        }
        if (moving) design(m);
        const bool times = smoother(kCompRelease).moving() || smoother(kGateRelease).moving() ||
                           smoother(kCompFast).moving() || smoother(kGateFast).moving() ||
                           smoother(kCompLinRelease).moving();
        for (std::uint32_t p : {kCompRelease, kGateRelease, kCompFast, kGateFast, kCompLinRelease}) smoother(p).advance(m);
        if (times) update_times();
    }

    void design(std::uint32_t samples) noexcept {
        EqControls c{};
        c.hpf_freq = smoother(kHpfFreq).current();
        c.hpf_q = smoother(kHpfQ).current();
        c.lpf_freq = smoother(kLpfFreq).current();
        c.lpf_q = smoother(kLpfQ).current();
        c.type = static_cast<int>(value(kEqType) + 0.5f);
        for (int b = 0; b < kBandSections; ++b) {
            const BandIds& id = kBandIds[b];
            c.band[b] = {smoother(id.freq).current(), smoother(id.q).current(), smoother(id.gain).current(),
                         id.bell != kParamCount && value(id.bell) >= 0.5f};
        }
        eq_.design(c, samples);
    }

    void update_times() noexcept {
        dyn_.set_comp_times(value(kCompFast) >= 0.5f, smoother(kCompRelease).current(),
                            value(kCompLinRelease) >= 0.5f);
        dyn_.set_gate_times(value(kGateFast) >= 0.5f, smoother(kGateRelease).current());
    }

    DynamicsSettings settings() noexcept {
        DynamicsSettings s;
        s.comp_threshold = smoother(kCompThreshold).next();
        s.ratio = smoother(kCompRatio).next();
        s.makeup_db = smoother(kCompMakeup).next();
        s.mix = smoother(kCompMix).next() * 0.01;
        s.comp_w = smoother(kCompIn).next();
        s.soft_w = smoother(kCompSoft).next();
        s.gate_threshold = smoother(kGateThreshold).next();
        s.range_db = smoother(kGateRange).next();
        s.hold_samples = smoother(kGateHold).next() * sample_rate();
        s.hysteresis_db = smoother(kGateHysteresis).next();
        s.gate_w = smoother(kGateIn).next();
        s.expand = static_cast<int>(value(kGateMode) + 0.5f) == kModeExpand;
        s.link = smoother(kLink).next();
        return s;
    }

    EqSection eq_;
    DynamicsSection dyn_;
};

}  // namespace

std::unique_ptr<Processor> make_channel() { return std::make_unique<Channel>(); }

}  // namespace sonora::native
