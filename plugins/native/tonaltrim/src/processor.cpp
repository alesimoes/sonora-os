// SPDX-License-Identifier: GPL-3.0-or-later
#include <array>
#include <cstdint>
#include <string>

#include "level_match.h"
#include "sonora/native/processor_base.h"
#include "sonora/native/tonaltrim.h"
#include "sonora/dsp/smoothing.h"
#include "sonora/tonaltrim/core.h"
#include "sonora/tonaltrim/target.h"
#include "sonora/tonaltrim/target_slot.h"

namespace sonora::native {

namespace {

using namespace tonaltrim_params;

const char* const kStereoChoices[] = {"Linked", "Mid/Side"};
const char* const kTargetChoices[] = {"Neutral", "Warm", "Open", "File"};
enum TargetChoice : int { kNeutral = 0, kWarm, kOpen, kFile };

// A change of target is a morph between two finished shapes: the decider's
// own smoothing then only sees a slow drift of its excess, so a switch is
// never a step in any band's gain.
constexpr double kTargetGlideMs = 250.0;

const FileSlotInfo kTargetSlotInfo = {"target", "Target shape", "json"};

// Smoothing is 50 ms on the continuous controls: the core decides at hop
// boundaries (2.67 ms) and smooths each band's gain itself, so a ramp here
// only keeps a sweep from being a step at the decider's input.
#define TT_PARAM(id, name, unit, taper, lo, hi, def, fmt) \
    {id, name, unit, taper, lo, hi, def, 50.0f, true, false, false, fmt, nullptr, 0}

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    TT_PARAM("depth", "Depth", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 50.0f, "%.0f %%"),
    TT_PARAM("range", "Range", Unit::Decibel, Taper::Linear, 0.5f, 3.0f, 3.0f, "%.1f dB"),
    TT_PARAM("speed", "Speed", Unit::Ratio, Taper::Log, 0.5f, 4.0f, 1.0f, "%.2fx"),
    TT_PARAM("tonal", "Tonal / Peaks", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 50.0f, "%.0f %%"),
    TT_PARAM("low", "Low limit", Unit::Hertz, Taper::Log, 30.0f, 16000.0f, 30.0f, "%.0f Hz"),
    TT_PARAM("high", "High limit", Unit::Hertz, Taper::Log, 30.0f, 16000.0f, 16000.0f, "%.0f Hz"),
    // Switching rebuilds the core's deciders: the base fades out and back in
    // rather than let the curve jump.
    {"stereo", "Stereo", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, true, false, true, "%.0f",
     kStereoChoices, 2},
    {"match", "Level match", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 50.0f, true, false, false, "%.0f",
     nullptr, 0},
    {"target", "Target", Unit::Choice, Taper::Stepped, 0.0f, 3.0f, 0.0f, 0.0f, true, false, false, "%.0f",
     kTargetChoices, 4},
};
static_assert(sizeof(kParams) / sizeof(kParams[0]) == kParamCount, "table and enum agree");

const Descriptor kDesc = {"org.sonora.tonaltrim", "Sonora Tonal Trim", "EQ", 1, kParams, kParamCount, 1, 2, false};

class TonalTrim final : public ProcessorBase, public FileSlots {
public:
    TonalTrim() : ProcessorBase(kDesc) {
        // Control thread, once: the factory tilts are parsed here so render()
        // only ever copies finished arrays.
        tonaltrim::TargetShape s;
        if (tonaltrim::factory_target("warm", s)) warm_ = s.db;
        if (tonaltrim::factory_target("open", s)) open_ = s.db;
    }

    FileSlots* files() noexcept override { return this; }
    const FileSlots* files() const noexcept override { return this; }
    std::uint32_t slot_count() const noexcept override { return 1; }
    const FileSlotInfo& slot(std::uint32_t) const noexcept override { return kTargetSlotInfo; }
    bool load(std::uint32_t index, const std::string& path, std::string& error) override {
        if (index != 0) {
            error = "no such file slot";
            return false;
        }
        return target_slot_.load(path, error);
    }
    std::string path(std::uint32_t) const override { return target_slot_.path(); }

protected:
    bool on_prepare() override {
        if (!core_.prepare(sample_rate(), channels(), tonaltrim::Quality::Live)) return false;
        match_.prepare(sample_rate());
        match_mix_ = smoother(kMatch).current();
        morph_.set_ramp_samples(static_cast<std::uint32_t>(kTargetGlideMs * 0.001 * sample_rate()));
        goal_ = wanted_target(goal_);
        from_ = cur_ = goal_;
        morph_.reset(1.0);
        core_.set_params(current_params());
        set_latency(core_.latency());
        return true;
    }

    void on_reset() noexcept override {
        core_.reset();
        match_.reset();
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        // The smoothers advance by the chunk, so the core sees the value at
        // the chunk's end and takes it at its next hop boundary.
        advance(frames);
        advance_target(frames);
        core_.set_params(current_params());
        core_.process(in, out, frames);
        apply_match(in, out, frames);
    }

private:
    void advance(std::uint32_t frames) noexcept {
        for (std::uint32_t i : {kDepth, kRange, kSpeed, kTonal, kLow, kHigh}) smoother(i).advance(frames);
    }

    using Shape = std::array<double, tonaltrim::kBands>;

    // The shape the controls ask for now. A file being published at this
    // instant is read next block: `keep` stands in.
    Shape wanted_target(const Shape& keep) const noexcept {
        switch (static_cast<int>(value(kTarget) + 0.5f)) {
            case kWarm: return warm_;
            case kOpen: return open_;
            case kFile: {
                Shape s;
                return target_slot_.read(s) ? s : keep;
            }
            default: return Shape{};
        }
    }

    void advance_target(std::uint32_t frames) noexcept {
        const Shape want = wanted_target(goal_);
        if (want != goal_) {
            // Start from where the glide is now, so a second change mid-glide
            // does not jump either.
            from_ = cur_;
            goal_ = want;
            morph_.reset(0.0);
            morph_.set_target(1.0);
        }
        const double m = morph_.advance(frames);
        for (std::size_t b = 0; b < cur_.size(); ++b) cur_[b] = from_[b] + m * (goal_[b] - from_[b]);
    }

    tonaltrim::Params current_params() noexcept {
        tonaltrim::Params p;
        p.depth = smoother(kDepth).current() * 0.01;
        p.range_db = smoother(kRange).current();
        p.speed = smoother(kSpeed).current();
        p.tonal_weight = smoother(kTonal).current() * 0.01;
        p.low_hz = smoother(kLow).current();
        p.high_hz = smoother(kHigh).current();
        p.mid_side = value(kStereo) > 0.5f;
        p.target_db = cur_;
        return p;
    }

    void apply_match(const float* const* in, float* const* out, std::uint32_t frames) noexcept {
        const std::uint32_t chs = channels();
        const double m0 = match_mix_;
        const double m1 = smoother(kMatch).advance(frames);
        match_mix_ = m1;
        if (m0 <= 0.0 && m1 <= 0.0) {
            // Off: the means still run, so switching on finds a settled gain.
            for (std::uint32_t i = 0; i < frames; ++i) match_.next(mean_square(in, i, chs), mean_square(out, i, chs));
            return;
        }
        const double step = (m1 - m0) / static_cast<double>(frames);
        double m = m0;
        for (std::uint32_t i = 0; i < frames; ++i) {
            const double g = match_.next(mean_square(in, i, chs), mean_square(out, i, chs));
            m += step;
            const float k = static_cast<float>(1.0 + m * (g - 1.0));
            for (std::uint32_t c = 0; c < chs; ++c) out[c][i] *= k;
        }
    }

    static double mean_square(const float* const* x, std::uint32_t i, std::uint32_t chs) noexcept {
        double s = 0.0;
        for (std::uint32_t c = 0; c < chs; ++c) s += static_cast<double>(x[c][i]) * x[c][i];
        return s / static_cast<double>(chs);
    }

    tonaltrim::TonalTrimCore core_;
    LevelMatch match_;
    double match_mix_ = 0.0;

    tonaltrim::TargetSlot target_slot_;
    Shape warm_{};
    Shape open_{};
    Shape from_{};
    Shape goal_{};
    Shape cur_{};
    dsp::LinearSmoother morph_;
};

}  // namespace

std::unique_ptr<Processor> make_tonaltrim() { return std::make_unique<TonalTrim>(); }

}  // namespace sonora::native
