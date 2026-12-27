// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS De-Hum (ADR-0370): the processor around the two engines. It owns the
// parameters, cuts the block into short chunks so the depth and the other
// moving values ramp, schedules the analysis jobs (a bounded number of small
// steps per block, never one big call), and publishes the lock lamp, the
// frequency and the comb to the editor.
#include "sonora/native/dehum.h"

#include <algorithm>
#include <cmath>

#include "dehum_finder.h"
#include "dehum_notch.h"
#include "dehum_track.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace dehum;

const char* const kMainsChoices[] = {"auto", "50", "60"};
const char* const kModes[] = {"track", "notch"};
const char* const kOffOn[] = {"off", "on"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"mains", "Mains", Unit::Choice, Taper::Stepped, 0.0f, 2.0f, 0.0f, 0.0f, false, false, true, "%.0f", kMainsChoices, 3},
    {"top", "Top", Unit::Hertz, Taper::Log, 1000.0f, 8000.0f, 8000.0f, 30.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"depth", "Depth", Unit::Decibel, Taper::Linear, 0.0f, 60.0f, 30.0f, 30.0f, true, false, false, "%.0f dB", nullptr, 0},
    {"width", "Width", Unit::Hertz, Taper::Log, 0.5f, 8.0f, 2.0f, 30.0f, true, false, false, "%.1f Hz", nullptr, 0},
    {"adapt", "Adapt", Unit::Seconds, Taper::Log, 0.3f, 10.0f, 2.0f, 30.0f, true, false, false, "%.1f s", nullptr, 0},
    {"taper", "Taper", Unit::Decibel, Taper::Linear, 0.0f, 12.0f, 0.0f, 30.0f, true, false, false, "%.1f dB/oct", nullptr, 0},
    // Notch for a new insert: Track lets a hum under louder playing through
    // (audit 2026-12-27: 0 dB, against 22 to 31 dB for Notch). A state that
    // does not say keeps Track, what it ran with.
    {"mode", "Mode", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 1.0f, 0.0f, false, false, true, "%.0f", kModes, 2, 0.0f},
    {"hold", "Hold", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, false, "%.0f", kOffOn, 2},
    {"learn", "Learn", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, false, "%.0f", kOffOn, 2},
    {"listen", "Listen", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kOffOn, 2},
};

const Descriptor kDesc = {"org.sonora.dehum", "AS De-Hum", "Restoration", 1, kParams, kParamCount, 1, 2, false};

// What an editor draws: the shared in and out levels, the mains frequency and
// the number of locked harmonics for the lamp's readout, the lamp's state, and
// the removed level per harmonic over 0 - 8 kHz (dehum_comb.h).
const MeterDecl kMeters[kMeterCount] = {
    kInputMeter,
    kOutputMeter,
    {"f0", "Mains frequency", "Hz", MeterKind::Other, 45.0f, 65.0f},
    {"harmonics", "Locked harmonics", "", MeterKind::Other, 0.0f, 164.0f},
    {"status", "Lock state", "", MeterKind::Other, 0.0f, 2.0f},
};
const CurveDecl kCurves[kCurveCount] = {
    {"removed", "Removed per harmonic", "Hz", "dB", kCombPoints, false, 0.0f, kCombMaxHz, kCombFloorDb, 0.0f}};
const ParamHint kHints[] = {
    {"mains", "Mains", Widget::Choice, nullptr},
    {"mode", "Mains", Widget::Choice, nullptr},
    {"top", "Removal", Widget::Knob, "removed"},
    {"depth", "Removal", Widget::Knob, "removed"},
    {"width", "Removal", Widget::Knob, nullptr},
    {"adapt", "Removal", Widget::Knob, nullptr},
    {"taper", "Removal", Widget::Knob, "removed"},
    {"hold", "Control", Widget::Switch, nullptr},
    {"learn", "Control", Widget::Switch, nullptr},
    {"listen", "Control", Widget::Switch, nullptr},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, kMeterCount, kCurves, kCurveCount};

// The depth, the removal and the other moving values are advanced in chunks
// of this many samples (0.67 ms at 48 kHz): the exp runs once per chunk and
// the gain between chunk ends is a straight ramp.
constexpr std::uint32_t kChunk = 32;
// Analysis jobs: one unit of work (a few microseconds) per this many frames,
// with at most this many units saved up from quiet blocks.
constexpr std::uint32_t kFramesPerUnit = 32;
constexpr std::uint32_t kMaxSavedUnits = 10;
constexpr std::uint32_t kBlockBudget = 4;
// The longest run of frames handed to the analysis in one go: the block
// length the budget above was measured at (class B, q128).
constexpr std::uint32_t kSlice = 128;

inline double removal_gain(double depth_db) noexcept {
    return depth_db <= 0.0 ? 0.0 : 1.0 - std::pow(10.0, -depth_db / 20.0);
}

class Dehum final : public ProcessorBase {
public:
    Dehum() : ProcessorBase(kDesc) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }

protected:
    bool on_prepare() override {
        if (!finder_.prepare(sample_rate(), channels()) || !track_.prepare(sample_rate(), channels()) ||
            !notch_.prepare(sample_rate(), channels())) {
            return false;
        }
        beta_ = removal_gain(smoother(kDepth).current());
        learn_prev_ = value(kLearn) >= 0.5f;
        credit_ = 0;
        return true;
    }

    void on_reset() noexcept override {
        finder_.reset();
        track_.reset();
        notch_.reset();
        beta_ = removal_gain(smoother(kDepth).current());
        credit_ = 0;
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const bool notch = value(kMode) >= 0.5f;
        notch_mode_ = notch;
        const bool listen = value(kListen) >= 0.5f;
        const bool learn = value(kLearn) >= 0.5f;
        if (learn && !learn_prev_) finder_.learn();
        learn_prev_ = learn;
        const std::uint32_t chs = channels();
        finder_.configure(static_cast<std::uint32_t>(value(kMains) + 0.5f), smoother(kAdapt).current(),
                          value(kHold) >= 0.5f);
        // The analysis is fed and served in slices of at most kSlice frames,
        // whatever the host's block: its budget is a number of jobs per call,
        // so one call per 256-frame block gave it half the jobs per second of
        // a 128-frame host. In Auto, stereo, that starved the 60 Hz tracker
        // (the 50 Hz one is served first) until its queued cycles were older
        // than the ring, and Auto never chose 60 Hz (audit 2026-12-27).
        for (std::uint32_t at = 0; at < frames; at += kSlice) {
            const std::uint32_t n = std::min(kSlice, frames - at);
            const float* si[dsp::kHumMaxChannels];
            float* so[dsp::kHumMaxChannels];
            for (std::uint32_t c = 0; c < chs; ++c) {
                si[c] = in[c] + at;
                so[c] = out[c] + at;
            }
            render_slice(si, so, n, notch, listen);
        }
    }

    void on_publish(Telemetry& t) noexcept override {
        const double f0 = finder_.f0();
        t.meter(kMeterF0, static_cast<float>(f0));
        t.meter(kMeterHarmonics,
                static_cast<float>(finder_.locked_harmonics(
                    harmonics_under(f0, last_ts_.top_hz, sample_rate(), dsp::kHumMaxHarmonics))));
        t.meter(kMeterStatus, static_cast<float>(finder_.status()));
        const Comb& comb = value(kMode) >= 0.5f ? notch_.comb() : track_.comb();
        t.curve(kCurveRemoved, comb.db, kCombPoints);
    }

private:
    void render_slice(const float* const* in, float* const* out, std::uint32_t frames, bool notch,
                      bool listen) noexcept {
        const std::uint32_t chs = channels();
        TrackSettings ts;
        NotchSettings ns;
        for (std::uint32_t pos = 0; pos < frames; pos += kChunk) {
            const std::uint32_t m = std::min(kChunk, frames - pos);
            const double depth = smoother(kDepth).advance(m);
            ts.depth_db = ns.depth_db = depth;
            ts.top_hz = ns.top_hz = smoother(kTop).advance(m);
            ts.taper_db_per_oct = ns.taper_db_per_oct = smoother(kTaper).advance(m);
            ns.width_hz = smoother(kWidth).advance(m);
            smoother(kAdapt).advance(m);
            ts.listen = listen;
            const double beta0 = beta_;
            beta_ = removal_gain(depth);
            const float* ci[dsp::kHumMaxChannels];
            float* co[dsp::kHumMaxChannels];
            for (std::uint32_t c = 0; c < chs; ++c) {
                ci[c] = in[c] + pos;
                co[c] = out[c] + pos;
            }
            if (notch) notch_.render(finder_, ns, ci, co, m, beta0, beta_, listen);
            else track_.render(finder_, ci, co, m, pos, beta0, beta_, listen);
            last_ts_ = ts;
        }
        finder_.push(in, frames);
        service(frames);
    }

    // The analysis: bounded jobs, paid for out of a credit that grows with
    // the frames rendered (one unit per kFramesPerUnit, about 8 us of the
    // development machine's time). A block spends at most kBlockBudget (a
    // job dearer than that, the acquisition's scan, runs alone), so the
    // slowest block stays under class B's p99.9 bar; what is unspent waits.
    void service(std::uint32_t frames) noexcept {
        credit_ += frames;
        std::uint32_t units = credit_ / kFramesPerUnit;
        credit_ -= units * kFramesPerUnit;
        std::uint32_t spent = 0;
        // The tables are for the Track engine only: its fade advances as it
        // renders, so a table waiting in Notch mode would wait for ever and
        // hold the analysis back with it.
        if (!notch_mode_) {
            const std::uint32_t left = track_.service(finder_, last_ts_, units);
            spent = units - left;
            units = left;
        }
        // A table waiting for its units is served first: the credit is kept
        // for it instead of being spent on the analysis.
        while (notch_mode_ || !track_.waiting()) {
            const std::uint32_t c = finder_.next_cost();
            if (units < c || (spent != 0 && spent + c > kBlockBudget) || !finder_.step()) break;
            units -= c;
            spent += c;
        }
        credit_ += std::min(units, kMaxSavedUnits) * kFramesPerUnit;
    }

    HumFinder finder_;
    TrackStage track_;
    NotchStage notch_;
    TrackSettings last_ts_;
    double beta_ = 0.0;
    std::uint32_t credit_ = 0;
    bool learn_prev_ = false;
    bool notch_mode_ = false;
};

}  // namespace

std::unique_ptr<Processor> make_dehum() { return std::make_unique<Dehum>(); }

}  // namespace sonora::native
