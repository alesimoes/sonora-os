// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>

#include "sonora/native/processor_base.h"
#include "sonora/native/tonaltrim.h"
#include "sonora/native/tonaltrim_telemetry.h"
#include "sonora/native/ui_hints.h"
#include "sonora/dsp/smoothing.h"
#include "learned_text.h"
#include "slot_extensions.h"
#include "sonora/tonaltrim/core.h"
#include "sonora/tonaltrim/level_match.h"
#include "sonora/tonaltrim/match_engine.h"
#include "sonora/tonaltrim/match_learned_slot.h"
#include "sonora/tonaltrim/match_roles.h"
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
// tonaltrim::MatchRole, in its order.
const char* const kRoleChoices[] = {"None", "Guitar", "Bass", "Kick", "Snare", "Toms", "Overheads", "Vocal", "Keys", "Mix"};
constexpr auto kRoleCount = static_cast<std::uint32_t>(tonaltrim::MatchRole::Count);
static_assert(sizeof(kRoleChoices) / sizeof(kRoleChoices[0]) == kRoleCount, "a name for every role");
const char* const kBandChoices[] = {"Guitar", "Mix"};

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
    // On for a new insert: louder must not win the comparison (owner,
    // 2026-12-27). A state that does not say was not level matched.
    {"match", "Level match", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 1.0f, 50.0f, true, false, false, "%.0f",
     nullptr, 0, 0.0f},
    {"target", "Target", Unit::Choice, Taper::Stepped, 0.0f, 3.0f, 0.0f, 0.0f, true, false, false, "%.0f",
     kTargetChoices, 4},
    // Match mode (appended ids). `mode` takes effect at the next prepare():
    // it changes the latency (ADR-0011 1.5).
    {"mode", "Mode", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, true, false, "%.0f", kModeChoices, 2},
    // 0.5 .. 18 dB, 12 by default (owner, 2026-12-24): the only ceiling on a
    // point's gain in Match.
    TT_PARAM("match_range", "Match range", Unit::Decibel, Taper::Linear, 0.5f, 18.0f, 12.0f, "%.1f dB"),
    TT_PARAM("match_average", "Match average", Unit::Seconds, Taper::Log, 1.0f, 600.0f, 30.0f, "%.0f s"),
    // Match has its own depth, 100 % by default (a match is meant whole),
    // so that `depth` keeps the adaptive mode's 50 % and its goldens.
    TT_PARAM("match_depth", "Match depth", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, "%.0f %%"),
    // The band Match works on (match_roles.h): a grid, so the next prepare().
    {"role", "Role", Unit::Choice, Taper::Stepped, 0.0f, static_cast<float>(kRoleCount - 1), 0.0f, 0.0f, false, true,
     false, "%.0f", kRoleChoices, kRoleCount, 0.0f},
    // How `match` keeps the level in Match mode: 1, inside the filter's design
    // (match_engine.h, "Level"); 0, the running gain sessions from before
    // 2026-12-27 were mixed with, which is what a state without this holds.
    // Not a control: it has no hint.
    {"match_level", "Level match by design", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 1.0f, 0.0f, false, false, false,
     "%.0f", nullptr, 0, 0.0f},
    // Read at prepare() like `mode`: the grid sizes the engine's buffers.
    {"match_band", "Match band", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, true, false, "%.0f",
     kBandChoices, 2},
    // Holds the Match filter in use (match_engine.h, "Lock"). Off, as every
    // session from before it.
    {"match_lock", "Match lock", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, true, false, false, "%.0f",
     nullptr, 0, 0.0f},
    // A count, so that each press of Learn is a change. Not automatable.
    {"match_take", "Learn", Unit::None, Taper::Stepped, 0.0f, 9999.0f, 0.0f, 0.0f, false, false, false, "%.0f",
     nullptr, 0, 0.0f},
    TT_PARAM("match_low", "Low cut", Unit::Hertz, Taper::Log, 20.0f, 20000.0f, 20.0f, "%.0f Hz"),
    TT_PARAM("match_high", "High cut", Unit::Hertz, Taper::Log, 20.0f, 20000.0f, 20000.0f, "%.0f Hz"),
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
    {"role", "target", Widget::Choice, nullptr},
    {"mode", "target", Widget::Choice, nullptr},
    {"match_range", "target", Widget::Knob, nullptr},
    {"match_average", "target", Widget::Knob, nullptr},
    {"match_depth", "target", Widget::Knob, nullptr},
    {"match_band", "target", Widget::Choice, nullptr},
    {"match_lock", "target", Widget::Switch, nullptr},
    {"match_take", "target", Widget::Knob, nullptr},
    {"match_low", "limits", Widget::Knob, nullptr},
    {"match_high", "limits", Widget::Knob, nullptr},
};

// In the order of tonaltrim_ui::kMeter*: the in/out peaks are published by
// the base (publish_levels), the rest by on_publish().
const MeterDecl kMeters[ui::kMeterCount] = {
    kInputMeter,
    kOutputMeter,
    {"sat", "Saturation", "%", MeterKind::Other, 0.0f, 100.0f},
    {"trim_rms", "Trim RMS", "dB", MeterKind::Other, 0.0f, 3.0f},
    {"ab_comp", "A/B compensation", "dB", MeterKind::Other, -4.0f, 4.0f},
    // Both 0: the reference covers the whole band. Otherwise the part of the
    // band it does cover, the only part that is matched; both the same: too
    // little of it, and nothing is.
    {"ref_low", "Reference covers from", "Hz", MeterKind::Other, 0.0f, 20000.0f},
    {"ref_high", "Reference covers to", "Hz", MeterKind::Other, 0.0f, 20000.0f},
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

class TonalTrim final : public ProcessorBase, public FileSlots, public StateData {
public:
    explicit TonalTrim(TonalTrimReferenceReader reader = nullptr, const char* extensions = "")
        : ProcessorBase(kDesc), reader_(reader), audio_extensions_(reader != nullptr ? extensions : "") {
        // The chooser offers the JSON target and, with a reader, its recordings.
        slot_extensions_ = audio_extensions_.empty() ? std::string("json") : "json," + audio_extensions_;
        slot_info_ = {kTargetSlotInfo.id, kTargetSlotInfo.name, slot_extensions_.c_str()};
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
    const FileSlotInfo& slot(std::uint32_t) const noexcept override { return slot_info_; }
    bool load(std::uint32_t index, const std::string& path, std::string& error) override {
        if (index != 0) {
            error = "no such file slot";
            return false;
        }
        const std::string ext = slot_ext::extension_of(path);
        if (slot_ext::listed(audio_extensions_, ext)) return load_recording(path, error);
        if (ext == "aif" || ext == "aiff" || ext == "aifc" || ext == "flac" || ext == "ogg" || ext == "m4a") {
            // Said plainly: the usual mistake is a reference kept in a format
            // the reader (common/audiofile) does not decode.
            error = "Tonal Trim does not read ." + ext + " recordings" +
                    (audio_extensions_.empty() ? std::string() : " (it reads: " + audio_extensions_ + ")") +
                    ". Convert the reference to WAV and load that.";
            return false;
        }
        // One file, two readers: the adaptive mode's 24 values and the Match
        // mode's dense target with weights. Either one taking it is a load; a
        // file neither takes is refused with the adaptive reader's reason.
        std::string match_error;
        const bool adaptive = target_slot_.load(path, error);
        const bool match = match_slot_.load(path, match_error);
        if (!adaptive && !match) {
            // The operator reads this in the editor: say what is taken, since
            // the usual mistake is a recording picked as the reference.
            error = "Tonal Trim did not take this file (" + error +
                    "). It reads a JSON target, {\"bands_hz\": [...], \"db\": [...]}, or a reference spectrum "
                    "report with bands_hz and reference_db" +
                    (audio_extensions_.empty() ? std::string("; a recording is not read.")
                                               : "; a recording is read as " + audio_extensions_ + ".");
            return false;
        }
        error.clear();
        std::lock_guard<std::mutex> lock(path_mutex_);
        path_ = path;
        return true;
    }
    std::string path(std::uint32_t) const override {
        std::lock_guard<std::mutex> lock(path_mutex_);
        return path_;
    }

    // A recording as the reference: measured by the reader (control thread),
    // then handed to both modes as one measured spectrum. Nothing changes
    // unless both take it, so the two modes never steer to different files.
    // The adaptive mode keeps the band it always had from a recording: what
    // the wider roles need measured beyond it is Match's alone.
    bool load_recording(const std::string& path, std::string& error) {
        std::vector<double> hz, db;
        if (!reader_(path, hz, db, error)) {
            error = "Tonal Trim did not take this recording: " + error;
            return false;
        }
        std::vector<double> mid_hz, mid_db;
        for (std::size_t i = 0; i < hz.size(); ++i) {
            if (hz[i] < tonaltrim::kGuitarMatchGrid.low_hz * 0.9999 || hz[i] > tonaltrim::kGuitarMatchGrid.high_hz * 1.0001)
                continue;
            mid_hz.push_back(hz[i]);
            mid_db.push_back(db[i]);
        }
        tonaltrim::TargetShape shape;
        std::string why;
        if (!tonaltrim::target_from_spectrum(mid_hz, mid_db, {}, shape, why) || !match_slot_.load_points(path, hz, db, why) ||
            !target_slot_.load_spectrum(path, mid_hz, mid_db, why)) {
            error = "Tonal Trim could not use this recording's spectrum: " + why;
            return false;
        }
        error.clear();
        std::lock_guard<std::mutex> lock(path_mutex_);
        path_ = path;
        return true;
    }

    StateData* state_data() noexcept override { return this; }
    const StateData* state_data() const noexcept override { return this; }

    // What Match holds now: what the audio thread published since the last
    // prepare(), or, before it has, what a state load or that prepare() put in.
    std::string save_data() const override {
        std::lock_guard<std::mutex> lock(learned_mutex_);
        const bool ran = learned_out_.generation() != out_at_prepare_;
        const tonaltrim::MatchLearnedSlot& from = ran ? learned_out_ : learned_in_;
        learned_text::Measurement m;
        bool present = false;
        // A write is a few hundred stores: a read that met one meets none the next time.
        for (int tries = 0; tries < 1000; ++tries) {
            const std::uint32_t n = from.count();
            // What was learned under another role says nothing of this one's band.
            if (n == 0 || (ran && n != match_grid_.size())) return {};
            m.db.assign(n, 0.0);
            if (from.read(m.db.data(), n, present, m.frames, m.outside.data()) && present) return learned_text::write(m);
        }
        return {};
    }

    bool load_data(const std::string& text, std::string& error) override {
        // Its size is not judged here: the role, which picks the grid, is a
        // parameter and the state's parameters come after its data. One made
        // for another grid is not used: Match learns again.
        learned_text::Measurement m;
        if (!text.empty() && !learned_text::read(text, m, error)) return false;
        std::lock_guard<std::mutex> lock(learned_mutex_);
        learned_in_.write(m.db.data(), static_cast<std::uint32_t>(m.db.size()), !m.db.empty(), m.frames, m.outside.data());
        return true;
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
        t.meter(ui::kMeterAbComp, by_design() ? ui::finite_or_zero(match_engine_.makeup_db())
                                              : ui::ab_comp_db(match_.gain(), match_mix_));
        t.meter(ui::kMeterRefLow, match_mode_ ? static_cast<float>(match_cover_.low_hz) : 0.0f);
        t.meter(ui::kMeterRefHigh, match_mode_ ? static_cast<float>(match_cover_.high_hz) : 0.0f);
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
        // Match band Mix is the whole band at 5103 points whatever the role is.
        const auto role = static_cast<tonaltrim::MatchRole>(static_cast<int>(value(kRole) + 0.5f));
        const bool mix_band = value(kMatchBand) > 0.5f;
        const auto spec = tonaltrim::fitted_to_rate(
            mix_band ? tonaltrim::kMixMatchGrid : tonaltrim::match_role_spec(role), sample_rate());
        if (!match_engine_.prepare(sample_rate(), channels(), spec)) return false;
        {
            std::lock_guard<std::mutex> lock(learned_mutex_);
            match_grid_ = match_engine_.grid_hz();
        }
        match_slot_.set_grid(match_grid_, spec);
        match_cover_ = {};
        match_engine_.set_level_neutral(by_design() && value(kMatch) > 0.5f);
        match_.prepare(sample_rate());
        match_mix_ = smoother(kMatch).current();
        match_db_.assign(match_engine_.grid_size(), 0.0);
        match_w_.assign(match_engine_.grid_size(), 1.0);
        match_file_ = false;
        seen_generation_ = 0xFFFFFFFFu;
        take_seen_ = value(kMatchTake);
        take_armed_ = false;
        match_engine_.set_lock(locked());
        match_engine_.set_params(match_params());
        restore_learned();
        if (locked()) {
            // A locked session opens with its correction in, not fading to it.
            sync_match_target();
            match_engine_.design_restored();
        }
        set_latency(match_engine_.latency());
        return true;
    }

    // prepare(): the engine starts with nothing learned, so what was held
    // goes back in. What this instance learned while it ran wins over an
    // older state load; a load nobody has taken yet wins over both.
    void restore_learned() {
        const std::uint32_t n = match_engine_.grid_size();
        learned_buf_.assign(n, 0.0);
        std::lock_guard<std::mutex> lock(learned_mutex_);
        bool present = false;
        std::uint64_t frames = 0;
        std::array<double, tonaltrim::kMatchOutsideZones> outside{};
        const bool pending = learned_in_.generation() != seen_learned_in_;
        if (!pending && learned_out_.generation() != out_at_prepare_ &&
            learned_out_.read(learned_buf_.data(), n, present, frames, outside.data()))
            learned_in_.write(learned_buf_.data(), n, present, frames, outside.data());
        present = false;
        if (learned_in_.read(learned_buf_.data(), n, present, frames, outside.data()) && present)
            match_engine_.set_learned(learned_buf_.data(), frames, outside.data());
        out_at_prepare_ = learned_out_.generation();
        seen_learned_in_ = learned_in_.generation();
        seen_learn_gen_ = match_engine_.learn_generation();
    }

    // Audio thread: a measurement a state load put in is what the learning
    // goes on from; a load without one learns again. Two integer compares
    // when idle.
    void sync_learned() noexcept {
        const std::uint32_t gen = learned_in_.generation();
        if (gen == seen_learned_in_) return;
        // Made for another role's grid: left for the prepare() that the same
        // state's role is about to ask for.
        const std::uint32_t points = learned_in_.count();
        if (points != 0 && points != match_engine_.grid_size()) return;
        bool present = false;
        std::uint64_t frames = 0;
        std::array<double, tonaltrim::kMatchOutsideZones> outside{};
        if (!learned_in_.read(learned_buf_.data(), match_engine_.grid_size(), present, frames, outside.data())) return;
        if (present) match_engine_.set_learned(learned_buf_.data(), frames, outside.data());
        else match_engine_.restart_learn();
        seen_learned_in_ = gen;
    }

    // Audio thread: what the engine holds now, for the next state save.
    void publish_learned() noexcept {
        const std::uint32_t gen = match_engine_.learn_generation();
        if (gen == seen_learn_gen_) return;
        learned_out_.write(match_engine_.learned_db().data(), match_engine_.grid_size(), match_engine_.held(),
                           match_engine_.learned_frames(), match_engine_.learned_outside().data());
        seen_learn_gen_ = gen;
    }

    tonaltrim::MatchParams match_params() noexcept {
        tonaltrim::MatchParams p;
        p.depth = smoother(kMatchDepth).current() * 0.01;
        p.range_db = smoother(kMatchRange).current();
        p.average_seconds = smoother(kMatchAverage).current();
        p.low_hz = smoother(kMatchLow).current();
        p.high_hz = smoother(kMatchHigh).current();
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
        tonaltrim::MatchTargetCover cover;
        if (file && !match_slot_.read(match_db_.data(), match_w_.data(), match_engine_.grid_size(), present, &cover)) return;
        match_cover_ = file && present ? cover : tonaltrim::MatchTargetCover{};
        if (file && present) match_engine_.set_target(match_db_.data(), match_w_.data(), {cover.first, cover.last});
        else match_engine_.clear_target();
        match_file_ = file;
        seen_generation_ = gen;
    }

    void render_match(const float* const* in, float* const* out, std::uint32_t frames) noexcept {
        for (std::uint32_t i : {kMatchDepth, kMatchRange, kMatchAverage, kMatchLow, kMatchHigh})
            smoother(i).advance(frames);
        // The lock before all: under it a change of the average forgets nothing.
        match_engine_.set_lock(locked());
        // The settings first: a change of the average learns again, and a
        // restored measurement must come after that, not be undone by it.
        match_engine_.set_params(match_params());
        take_learn();
        sync_match_target();
        sync_learned();
        const bool design = by_design();
        match_engine_.set_level_neutral(design && value(kMatch) > 0.5f);
        match_engine_.process(in, out, frames);
        publish_learned();
        if (design) {
            match_mix_ = smoother(kMatch).advance(frames);
            return;
        }
        apply_match(in, out, frames);
    }

    // A higher count is a new press of Learn; a lower one (an undo) keeps
    // what is held. The first block after prepare() takes the value as it
    // finds it: a host may hand a restored session's value over only then.
    // Before sync_learned(), so that a state loaded with the count wins.
    void take_learn() noexcept SONORA_RT {
        const float take = value(kMatchTake);
        if (take_armed_ && take > take_seen_) match_engine_.restart_learn();
        take_seen_ = take;
        take_armed_ = true;
    }

    // Match keeps the level in the filter itself, not with a running gain.
    bool by_design() const noexcept { return match_mode_ && value(kMatchLevel) > 0.5f; }

    bool locked() const noexcept { return value(kMatchLock) > 0.5f; }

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
        // Locked and not yet there: how far Learn is, -1 .. -2.
        if (locked() && !match_engine_.holding())
            frame_.trim_rms_db = static_cast<float>(-1.0 - match_engine_.lock_progress());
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

    const TonalTrimReferenceReader reader_;
    const std::string audio_extensions_;  // what the reader takes; empty without one
    std::string slot_extensions_;
    FileSlotInfo slot_info_{};
    tonaltrim::TonalTrimCore core_;
    bool match_mode_ = false;
    tonaltrim::MatchEngine match_engine_;
    tonaltrim::MatchTargetSlot match_slot_;
    std::vector<double> match_grid_, match_db_, match_w_;
    tonaltrim::MatchTargetCover match_cover_;
    bool match_file_ = false;
    std::uint32_t seen_generation_ = 0xFFFFFFFFu;
    // The held measurement across threads (match_learned_slot.h): in from a
    // state load, out to a state save.
    tonaltrim::MatchLearnedSlot learned_in_, learned_out_;
    mutable std::mutex learned_mutex_;  // control threads
    std::vector<double> learned_buf_;
    std::uint32_t seen_learned_in_ = 0, seen_learn_gen_ = 0;
    float take_seen_ = 0.0f;
    bool take_armed_ = false;
    // learned_out_ at the last prepare(): until the audio thread publishes
    // again, what is held is what prepare() put in learned_in_.
    std::uint32_t out_at_prepare_ = 0;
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

std::unique_ptr<Processor> make_tonaltrim_with_reference(TonalTrimReferenceReader reader, const char* extensions) {
    return std::make_unique<TonalTrim>(reader, extensions != nullptr ? extensions : "");
}

}  // namespace sonora::native
