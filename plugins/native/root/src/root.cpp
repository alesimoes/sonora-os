// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Root (ADR-0413): the processor around the core. Reads the settings, has
// the added signal made and held back, and puts it on the untouched input.
#include "sonora/native/root.h"

#include <cmath>
#include <initializer_list>

#include "descriptor.h"
#include "root_core.h"
#include "root_guard.h"
#include "sonora/dsp/math.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace root;

constexpr double kListenSeconds = 0.010;
constexpr std::uint32_t kControl = 16;  // how often the settings are read

double mono(const float* const* in, std::uint32_t channels, std::uint32_t i) noexcept {
    if (channels == 0) return 0.0;
    return channels > 1 ? 0.5 * (static_cast<double>(in[0][i]) + static_cast<double>(in[1][i]))
                        : static_cast<double>(in[0][i]);
}

class Root final : public ProcessorBase {
public:
    Root() : ProcessorBase(root::descriptor()) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &root::ui_hints(); }

protected:
    bool on_prepare() override {
        core_.prepare(sample_rate());
        guard_.prepare(sample_rate(), dsp::db_to_gain(smoother(kLimit).current()));
        listen_step_ = 1.0 / (kListenSeconds * sample_rate());
        gain_ = gain_now();
        dry_ = listening() ? 0.0 : 1.0;
        added_peak_ = 0.0;
        return true;
    }

    void on_reset() noexcept override {
        core_.reset();
        guard_.reset();
        gain_ = gain_now();
        added_peak_ = 0.0;
    }

    void on_param(std::uint32_t index, bool jump) noexcept override {
        // The base has the output faded out: the other source starts clean.
        if (index == kMode) core_.reset();
        if (index == kMode || jump) gain_ = gain_now();
        if (index == kListen && jump) dry_ = listening() ? 0.0 : 1.0;
    }

    void render(const float* const* in, float* const* out, const float* const* sidechain,
                std::uint32_t sidechain_channels, std::uint32_t frames) noexcept override {
        // Never the track's own note: it would duck its own boost.
        const std::uint32_t keys = keyed() ? sidechain_channels : 0;
        // A bounce plays the whole output from its first sample.
        if (transport().offline) dry_ = 1.0;
        const double dry_target = listening() && !transport().offline ? 0.0 : 1.0;
        for (std::uint32_t pos = 0; pos < frames; pos += kControl) {
            const std::uint32_t m = frames - pos < kControl ? frames - pos : kControl;
            const double gain_step = control(m);
            for (std::uint32_t i = pos; i < pos + m; ++i) {
                gain_ += gain_step;
                double x[kMaxCh] = {}, added[kMaxCh] = {};
                for (std::uint32_t c = 0; c < channels(); ++c) x[c] = static_cast<double>(in[c][i]);
                core_.tick(x, channels(), gain_, added);
                const double peak = std::fmax(std::fabs(added[0]), std::fabs(added[1]));
                const double held = guard_.gain(peak, mono(sidechain, keys, i));
                added_peak_ = std::fmax(added_peak_, peak * held);
                dry_ = dry_ < dry_target ? std::fmin(dry_target, dry_ + listen_step_)
                                         : std::fmax(dry_target, dry_ - listen_step_);
                for (std::uint32_t c = 0; c < channels(); ++c)
                    out[c][i] = static_cast<float>(dry_ * x[c] + added[c] * held);
            }
        }
    }

    void on_publish(Telemetry& t) noexcept override {
        t.meter(kMeterNote, static_cast<float>(core_.sounding_hz()));
        t.meter(kMeterAdded, static_cast<float>(dsp::gain_to_db(added_peak_, -120.0)));
        added_peak_ = 0.0;
    }

private:
    bool generating() const noexcept { return value(kMode) >= 0.5f; }
    bool listening() const noexcept { return value(kListen) >= 0.5f; }

    double gain_now() noexcept {
        return generating() ? dsp::db_to_gain(smoother(kLevel).current())
                            : dsp::db_to_gain(smoother(kBoost).current()) - 1.0;
    }

    // Moves every setting `m` samples on; the step of the gain over them.
    double control(std::uint32_t m) noexcept {
        for (const std::uint32_t p : {kBoost, kFocus, kLevel, kGlide, kTail, kTailAmount, kLimit, kDuck, kDuckThreshold})
            smoother(p).advance(m);
        CoreSettings s;
        s.focus = smoother(kFocus).current();
        s.glide_s = smoother(kGlide).current() * 1e-3;
        s.tail_s = value(kTailMode) >= 0.5f ? smoother(kTail).current() * 1e-3 : 0.0;
        s.tail_share = dsp::db_to_gain(smoother(kTailAmount).current());
        s.generate = generating();
        core_.control(static_cast<double>(value(kNote)), s, m);
        guard_.control(smoother(kDuck).current(), smoother(kDuckThreshold).current(),
                       dsp::db_to_gain(smoother(kLimit).current()), m);
        return (gain_now() - gain_) / static_cast<double>(m);
    }

    RootCore core_;
    RootGuard guard_;
    double gain_ = 0.0;
    double dry_ = 1.0, listen_step_ = 0.0;
    double added_peak_ = 0.0;
};

}  // namespace

std::unique_ptr<Processor> make_root() { return std::make_unique<Root>(); }

}  // namespace sonora::native
