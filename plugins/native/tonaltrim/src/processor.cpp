// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "sonora/native/processor_base.h"
#include "sonora/native/tonaltrim.h"
#include "sonora/native/tonaltrim_telemetry.h"
#include "sonora/native/ui_hints.h"
#include "sonora/dsp/smoothing.h"
#include "sonora/tonaltrim/core.h"
#include "sonora/tonaltrim/level_match.h"
#include "sonora/tonaltrim/match_engine.h"
#include "sonora/tonaltrim/match_target_slot.h"
#include "sonora/tonaltrim/target.h"
#include "sonora/tonaltrim/target_slot.h"

namespace sonora::native {

namespace {

using namespace tonaltrim_params;

const char* const kStereoChoices[] = {"Linked", "Mid/Side"};
const char* const kTargetChoices[] = {"Neutral", "Warm", "Open", "File"};
enum TargetChoice : int { kNeutral = 0, kWarm, kOpen, kFile };
const char* const kModeChoices[] = {"Adaptive", "Match"};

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
    // Match mode (appended ids). `mode` takes effect at the next prepare():
    // it changes the latency (ADR-0011 1.5).
    {"mode", "Mode", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, true, false, "%.0f", kModeChoices, 2},
    TT_PARAM("match_range", "Match range", Unit::Decibel, Taper::Linear, 0.5f, 12.0f, 6.0f, "%.1f dB"),
    TT_PARAM("match_average", "Match average", Unit::Seconds, Taper::Log, 1.0f, 600.0f, 30.0f, "%.0f s"),
};
static_assert(sizeof(kParams) / sizeof(kParams[0]) == kParamCount, "table and enum agree");

const Descriptor kDesc = {"org.sonora.tonaltrim", "AS Tonal Trim", "EQ", 1, kParams, kParamCount, 1, 2, false};

namespace ui = tonaltrim_ui;

// The faceplate's sections follow the controls' roles; the ids are the
// processor's (ADR-0345 section 4).
const ParamHint kHints[] = {
    {"depth", "trim", Widget::Knob, nullptr},   {"range", "trim", Widget::Knob, nullptr},
    {"speed", "trim", Widget::Knob, nullptr},   {"tonal", "trim", Widget::Knob, nullptr},
    {"low", "limits", Widget::Knob, nullptr},   {"high", "limits", Widget::Knob, nullptr},
    {"stereo", "limits", Widget::Choice, nullptr}, {"match", "ab", Widget::Switch, nullptr},
    {"target", "target", Widget::Choice, nullptr},
    {"mode", "target", Widget::Choice, nullptr},
    {"match_range", "target", Widget::Knob, nullptr},
    {"match_average", "target", Widget::Knob, nullptr},
};

// In the order of tonaltrim_ui::kMeter*: the in/out peaks are published by
// the base (publish_levels), the rest by on_publish().
const MeterDecl kMeters[ui::kMeterCount] = {
    kInputMeter,
    kOutputMeter,
    {"sat", "Saturation", "%", MeterKind::Other, 0.0f, 100.0f},
    {"trim_rms", "Trim RMS", "dB", MeterKind::Other, 0.0f, 3.0f},
    {"ab_comp", "A/B compensation", "dB", MeterKind::Other, -4.0f, 4.0f},
};

// x is the 24 band centres, 30 Hz to 16 kHz, ERB spaced (drawn on a log axis).
const CurveDecl kCurves[ui::kCurveCount] = {
    {"applied", "Applied trim", "Hz", "dB", ui::kPoints, true, 30.0f, 16000.0f, -3.0f, 3.0f},
    {"excess", "Excess", "Hz", "dB", ui::kPoints, true, 30.0f, 16000.0f, -12.0f, 12.0f},
};

const TrimLayoutDecl kTrimLayout = {"depth", "range", "low", "high", nullptr, "applied", "excess",
                                    "sat",   "trim_rms", ui::kPoints, "target"};

const UiHints kUi = {kHints, sizeof(kHints) / sizeof(kHints[0]), kMeters, ui::kMeterCount,
                     kCurves, ui::kCurveCount, nullptr, &kTrimLayout};

class TonalTrim final : public ProcessorBase, public FileSlots {
public:
    TonalTrim() : ProcessorBase(kDesc) {
        publish_levels(ui::kMeterIn, ui::kMeterOut);
        // Control thread, once: the factory tilts are parsed here so render()
        // only ever copies finished arrays.
        tonaltrim::TargetShape s;
        if (tonaltrim::factory_target("warm", s)) warm_ = s.db;
        if (tonaltrim::factory_target("open", s)) open_ = s.db;
        tonaltrim::build_match_grid(tonaltrim::kGuitarMatchGrid, match_grid_);
        match_slot_.set_grid(match_grid_);
    }

    const UiHints* ui_hints() const noexcept override { return &kUi; }
    FileSlots* files() noexcept override { return this; }
    const FileSlots* files() const noexcept override { return this; }
    std::uint32_t slot_count() const noexcept override { return 1; }
    const FileSlotInfo& slot(std::uint32_t) const noexcept override { return kTargetSlotInfo; }
    bool load(std::uint32_t index, const std::string& path, std::string& error) override {
        if (index != 0) {
            error = "no such file slot";
            return false;
        }
        // One file, two readers: the adaptive mode's 24 values and the Match
        // mode's dense target with weights. Either one taking it is a load; a
        // file neither takes is refused with the adaptive reader's reason.
        std::string match_error;
        const bool adaptive = target_slot_.load(path, error);
        const bool match = match_slot_.load(path, match_error);
        if (!adaptive && !match) return false;
        error.clear();
        std::lock_guard<std::mutex> lock(path_mutex_);
        path_ = path;
        return true;
    }
    std::string path(std::uint32_t) const override {
        std::lock_guard<std::mutex> lock(path_mutex_);
        return path_;
    }

protected:
    bool on_prepare() override {
        match_mode_ = value(kMode) > 0.5f;
        if (match_mode_) return prepare_match();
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
        if (match_mode_) match_engine_.reset();
        else core_.reset();
        match_.reset();
    }

    // Once per process() call, after render(): fixed arrays, no allocation.
    // Curves are published even when unchanged: 24 relaxed stores each.
    void on_publish(Telemetry& t) noexcept override {
        if (match_mode_) publish_match_frame();
        else ui::make_frame(core_, smoother(kRange).current(), frame_);
        t.curve(ui::kCurveApplied, frame_.applied.data(), ui::kPoints);
        t.curve(ui::kCurveExcess, frame_.excess.data(), ui::kPoints);
        t.meter(ui::kMeterSat, frame_.sat_percent);
        t.meter(ui::kMeterTrimRms, frame_.trim_rms_db);
        t.meter(ui::kMeterAbComp, ui::ab_comp_db(match_.gain(), match_mix_));
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        if (match_mode_) {
            render_match(in, out, frames);
            return;
        }
        // The smoothers advance by the chunk, so the core sees the value at
        // the chunk's end and takes it at its next hop boundary.
        advance(frames);
        advance_target(frames);
        core_.set_params(current_params());
        core_.process(in, out, frames);
        apply_match(in, out, frames);
    }

private:
    // Match mode: its own engine, geometry and latency (match_engine.h); the
    // adaptive core stays unprepared and untouched.
    bool prepare_match() {
        if (!match_engine_.prepare(sample_rate(), channels(), tonaltrim::kGuitarMatchGrid)) return false;
        match_.prepare(sample_rate());
        match_mix_ = smoother(kMatch).current();
        match_db_.assign(match_engine_.grid_size(), 0.0);
        match_w_.assign(match_engine_.grid_size(), 1.0);
        match_file_ = false;
        seen_generation_ = 0xFFFFFFFFu;
        match_engine_.set_params(match_params());
        set_latency(match_engine_.latency());
        return true;
    }

    tonaltrim::MatchParams match_params() noexcept {
        tonaltrim::MatchParams p;
        p.depth = smoother(kDepth).current() * 0.01;
        p.range_db = smoother(kMatchRange).current();
        p.average_seconds = smoother(kMatchAverage).current();
        return p;
    }

    // Only the File target means anything to Match (Neutral, Warm and Open
    // are 24-band tilts): without one the engine holds 0 dB. A load that is
    // publishing right now is read next block.
    void sync_match_target() noexcept {
        const bool file = static_cast<int>(value(kTarget) + 0.5f) == kFile;
        const std::uint32_t gen = match_slot_.generation();
        if (file == match_file_ && gen == seen_generation_) return;
        bool present = false;
        if (file && !match_slot_.read(match_db_.data(), match_w_.data(), match_engine_.grid_size(), present)) return;
        if (file && present) match_engine_.set_target(match_db_.data(), match_w_.data());
        else match_engine_.clear_target();
        match_file_ = file;
        seen_generation_ = gen;
    }

    void render_match(const float* const* in, float* const* out, std::uint32_t frames) noexcept {
        for (std::uint32_t i : {kDepth, kMatchRange, kMatchAverage}) smoother(i).advance(frames);
        sync_match_target();
        match_engine_.set_params(match_params());
        match_engine_.process(in, out, frames);
        apply_match(in, out, frames);
    }

    // What the editor draws for Match: the applied gain at the 24 band
    // centres that fall inside the match band, 0 elsewhere.
    void publish_match_frame() noexcept {
        const auto& hz = match_engine_.grid_hz();
        const auto& gain = match_engine_.applied_db();
        const auto centres = tonaltrim::band_centres();
        const double range = smoother(kMatchRange).current();
        double sum2 = 0.0;
        std::uint32_t pinned = 0;
        for (std::uint32_t b = 0; b < ui::kPoints; ++b) {
            float g = 0.0f;
            if (centres[b] >= hz.front() && centres[b] <= hz.back()) {
                const auto it = std::lower_bound(hz.begin(), hz.end(), centres[b]);
                g = ui::finite_or_zero(gain[static_cast<std::size_t>(it - hz.begin())]);
            }
            frame_.applied[b] = g;
            frame_.excess[b] = 0.0f;
            sum2 += static_cast<double>(g) * g;
            if (std::fabs(static_cast<double>(g)) >= range - ui::kSatMarginDb) ++pinned;
        }
        frame_.sat_percent = 100.0f * static_cast<float>(pinned) / static_cast<float>(ui::kPoints);
        frame_.trim_rms_db = static_cast<float>(std::sqrt(sum2 / ui::kPoints));
    }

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
    bool match_mode_ = false;
    tonaltrim::MatchEngine match_engine_;
    tonaltrim::MatchTargetSlot match_slot_;
    std::vector<double> match_grid_, match_db_, match_w_;
    bool match_file_ = false;
    std::uint32_t seen_generation_ = 0xFFFFFFFFu;
    mutable std::mutex path_mutex_;  // control threads
    std::string path_;
    ui::Frame frame_;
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
