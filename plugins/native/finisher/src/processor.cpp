// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "hold_state.h"
#include "param_tables.h"
#include "tail_asks.h"
#include "sonora/dsp/smoothing.h"
#include "sonora/finisher/core.h"
#include "sonora/finisher/loudness_match.h"
#include "sonora/finisher/low_cut.h"
#include "sonora/finisher/modern/learn.h"
#include "sonora/finisher/modern/path_bank.h"
#include "sonora/finisher/modern/path_factory_native.h"
#include "sonora/finisher/modern/quiet_floor.h"
#include "sonora/finisher/modern/seed.h"
#include "sonora/finisher/modern/taste_layer.h"
#include "sonora/finisher/modern/tonal_profile.h"
#include "sonora/finisher/processor.h"
#include "sonora/finisher/profile.h"
#include "sonora/native/finisher.h"
#include "sonora/native/finisher_telemetry.h"
#include "sonora/native/processor_base.h"
#include "sonora/tonaltrim/level_match.h"
#include "sonora/tonaltrim/bands.h"
#include "sonora/tonaltrim/target_slot.h"

namespace sonora::native {

namespace {

using namespace finisher_params;
namespace ui = finisher_ui;
using finisher::ProfileRt;
using finisher::Variant;

// A change of profile or of target file is a morph between two finished
// profiles: the deciders then see a drift, never a step.
constexpr double kProfileGlideMs = 250.0;
// The ceiling's look-ahead. 1.5 ms is enough for the gain to arrive without
// a corner at audio rates and adds 72 samples at 48 kHz.
constexpr double kGuardLookaheadSeconds = 0.0015;
constexpr double kGuardReleaseSeconds = 0.10;
// The compressor (6 dB at most) and the trim together stay inside this. The
// A/B match is the only reader: the level match has its own +-6 dB clamp.
constexpr double kMatchMaxGain = 2.5119;  // 8 dB

const FileSlotInfo kTargetSlotInfo = {"target", "Target shape", "json"};

ProfileRt lerp(const ProfileRt& a, const ProfileRt& b, double m) noexcept {
    const auto mix = [m](double x, double y) { return x + m * (y - x); };
    ProfileRt o;
    for (std::uint32_t i = 0; i < finisher::kBands; ++i) {
        o.target_db[i] = mix(a.target_db[i], b.target_db[i]);
        o.side_db[i] = mix(a.side_db[i], b.side_db[i]);
    }
    o.low_hz = mix(a.low_hz, b.low_hz);
    o.high_hz = mix(a.high_hz, b.high_hz);
    o.tonal_weight = mix(a.tonal_weight, b.tonal_weight);
    o.air_max_db = mix(a.air_max_db, b.air_max_db);
    o.dynamics.threshold_db = mix(a.dynamics.threshold_db, b.dynamics.threshold_db);
    o.dynamics.ratio = mix(a.dynamics.ratio, b.dynamics.ratio);
    o.dynamics.attack_ms = mix(a.dynamics.attack_ms, b.dynamics.attack_ms);
    o.dynamics.release_ms = mix(a.dynamics.release_ms, b.dynamics.release_ms);
    o.dynamics.max_gr_db = mix(a.dynamics.max_gr_db, b.dynamics.max_gr_db);
    return o;
}

class Finisher final : public ProcessorBase, public FileSlots, public StateData {
public:
    explicit Finisher(Variant variant)
        : ProcessorBase(finisher_tables::descriptor(variant)), variant_(variant) {
        publish_levels(ui::kMeterIn, ui::kMeterOut);
        // Control thread, once: the data file is parsed here, so render()
        // only ever copies finished values.
        // Each engine reads only its own data (ADR-0356 section 11).
        load_table(finisher::factory_profiles(variant), classic_);
        load_table(finisher::modern::seed_profiles(variant), modern_);
        modern_generic_ = static_cast<std::uint32_t>(finisher::modern::seed_generic_count(variant));
        build_tonal_designs();
        for (const auto& e : finisher::modern::seed_entries(variant))
            // A gated profile (unmeasured CPU, ADR-0011 3.5) builds no glue.
            if (e.glue.present && e.mode != finisher::modern::PathMode::Gated && glue_spec_.stages.empty())
                glue_spec_ = e.glue;
    }

    const UiHints* ui_hints() const noexcept override { return &finisher_tables::ui_hints(variant_); }
    FileSlots* files() noexcept override { return this; }
    const FileSlots* files() const noexcept override { return this; }
    std::uint32_t slot_count() const noexcept override { return 1; }
    const FileSlotInfo& slot(std::uint32_t) const noexcept override { return kTargetSlotInfo; }
    bool load(std::uint32_t index, const std::string& path, std::string& error) override {
        if (index != 0) {
            error = "no such file slot";
            return false;
        }
        // Cleared before the slot publishes its neutral shape, so render()
        // never steers to that shape for a block; set only once a file's
        // shape is published.
        if (path.empty()) has_file_.store(false, std::memory_order_release);
        if (!target_slot_.load(path, error)) return false;
        if (!path.empty()) has_file_.store(true, std::memory_order_release);
        return true;
    }
    std::string path(std::uint32_t) const override { return target_slot_.path(); }

    StateData* state_data() noexcept override { return this; }
    const StateData* state_data() const noexcept override { return this; }

    // What is held now: what the audio thread published since the last
    // prepare(), or, before it has, what a state load put in.
    std::string save_data() const override {
        std::lock_guard<std::mutex> lock(hold_mutex_);
        const HoldSlot& from = hold_out_.generation() != out_at_load_ ? hold_out_ : hold_in_;
        finisher::HoldMeasurement m;
        bool present = false;
        for (int tries = 0; tries < 1000; ++tries)
            if (from.read(m, present)) return present ? HoldSlot::text(m) : std::string();
        return {};
    }
    bool load_data(const std::string& text, std::string& error) override {
        finisher::HoldMeasurement m;
        if (!text.empty() && !HoldSlot::parse(text, m, error)) return false;
        std::lock_guard<std::mutex> lock(hold_mutex_);
        out_at_load_ = hold_out_.generation();
        hold_in_.write(text.empty() ? nullptr : &m);
        return true;
    }

protected:
    // Before its users: a deduced return type is usable only once defined.
    auto value_fn() const noexcept { return [this](std::uint32_t i) noexcept { return value(i); }; }
    bool on_prepare() override {
        const auto quality = master() && value(kQuality) > 0.5f ? finisher::Quality::High : finisher::Quality::Live;
        if (!core_.prepare(sample_rate(), channels(), quality, variant_)) return false;
        std::uint32_t latency = core_.latency();
        match_.prepare(sample_rate(), kMatchMaxGain);
        match_mix_ = smoother(kMatch).current();
        // The dry is delayed by the core's latency alone: the ceiling after
        // it delays dry and wet alike, and the gain is applied before it.
        if (!level_.prepare(sample_rate(), channels(), max_frames(), core_.latency())) return false;
        level_mix_ = smoother(level_match_index()).current();
        if (!low_cut_.prepare(sample_rate(), channels())) return false;
        for (auto& b : cut_) b.assign(max_frames(), 0.0f);
        low_cut_.reset(value(low_cut_index()) > 0.5f, smoother(low_cut_index() + 1).current());
        morph_.set_ramp_samples(static_cast<std::uint32_t>(kProfileGlideMs * 0.001 * sample_rate()));
        goal_ = wanted_profile(goal_);
        from_ = cur_ = goal_;
        morph_.reset(1.0);
        core_.set_params(current_params());
        // Every Modern profile's paths, aligned to the core's latency, so
        // the reported latency is the same in both engines (path_runner.h).
        // A recipe that cannot be built fails prepare() with the reason.
        std::string error;
        if (!paths_.prepare(finisher::modern::seed_paths(variant_), *path_factory_, sample_rate(), max_frames(),
                            channels(), core_.latency(), error))
            return false;
        paths_.land(path_profile(), paths_active(), macros_now());
        // Zero latency (IIR): the reported figure does not move.
        if (!tonal_.prepare(tonal_designs_, sample_rate(), channels())) return false;
        tonal_.snap(tonal_key());
        // The Master's own stages (master_tail.h): the ceiling's look-ahead
        // is the only latency they add; glue, Tone, Trim and Loudness add none.
        if (master()) {
            const finisher::MasterTail::Setup setup = {
                sample_rate(), max_frames(), channels(),
                static_cast<std::uint32_t>(std::lround(kGuardLookaheadSeconds * sample_rate())), kGuardReleaseSeconds};
            if (!tail_.prepare(setup, glue_spec_, finisher::modern::seed_loud_curve(variant_),
                               finisher::modern::seed_tone_curve(variant_), *path_factory_, error))
                return false;
            latency += tail_.latency();
        } else if (!track_tail_.prepare(sample_rate(), channels())) return false;  // IIR (s.19): no latency
        set_latency(latency);
        prepare_hold();
        return true;
    }

    // A jump (prepare, set_param: a state restore, the values a format
    // adapter hands over before the first block) lands the profile at once,
    // as the base lands the smoothers. Without it an instance restored with
    // Target on File glided 250 ms from the profile's shape to the file's,
    // and sounded unlike one prepared with the same values (the bundle
    // driver's options, setup and state scenarios; test_reprepare).
    void on_param(std::uint32_t index, bool jump) noexcept SONORA_RT override {
        if (jump && (index == low_cut_index() || index == low_cut_index() + 1))
            low_cut_.reset(value(low_cut_index()) > 0.5f, value(low_cut_index() + 1));
        // The engine is left out on purpose: a switch glides like a
        // profile change (advance_profile), even when set at once.
        const bool role_moved = index == (master() ? kMasterRole : kTrackRole);
        if (jump && (role_moved || (!master() && index == kTrackLearnTaste))) tonal_.snap(tonal_key());
        if (!jump || (index != kProfile && index != kTarget && !role_moved)) return;
        goal_ = wanted_profile(goal_);
        from_ = cur_ = goal_;
        morph_.reset(1.0);
    }

    void on_reset() noexcept override {
        core_.reset();
        held_gain_.reset(held_goal_ = core_.held_level_gain());
        low_cut_.reset(value(low_cut_index()) > 0.5f, smoother(low_cut_index() + 1).current());
        match_.reset();
        level_.reset();
        paths_.reset(path_profile(), paths_active(), macros_now());
        tonal_.snap(tonal_key());
        if (master()) tail_.reset(); else track_tail_.reset();
    }

    // Once per process() call, after render(): fixed arrays, no allocation.
    void on_publish(Telemetry& t) noexcept override {
        ui::make_frame(core_, frame_);
        t.curve(ui::kCurveApplied, frame_.applied.data(), ui::kPoints);
        t.curve(ui::kCurveExcess, frame_.excess.data(), ui::kPoints);
        t.curve(ui::kCurveSide, frame_.side.data(), ui::kPoints);
        t.curve(ui::kCurveTarget, frame_.target.data(), ui::kPoints);
        // Two meters, never summed (ADR-0356 decision 4): the compressor's
        // and the ceiling's gain reduction are different things.
        t.meter(ui::kMeterGr, ui::finite_or_zero(core_.dynamics().take_peak_reduction_db()));
        t.meter(ui::kMeterBalance, frame_.balance_db);
        t.meter(ui::kMeterWidth, frame_.width_db);
        t.meter(ui::kMeterOpen, frame_.open_db);
        t.meter(ui::kMeterGrCeiling, ui::finite_or_zero(master() ? tail_.take_guard_gr_db() : 0.0));
        t.meter(ui::kMeterTrimRms, frame_.trim_rms_db);
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        // The smoothers advance by the chunk, so the core sees the value at
        // the chunk's end and takes it at its next hop boundary.
        for (std::uint32_t i : {kDepth, kRange, kSpeed, kLow, kHigh, kOpen, kDynamics}) smoother(i).advance(frames);
        if (master())
            for (std::uint32_t i : {kWidth, kAmbience, kBalance, kCeilingDbtp, kMasterGlue}) smoother(i).advance(frames);
        advance_profile(frames);
        sync_hold();
        // The Low Cut first, so the corrector never learns from what it
        // removes, and the level match compares against the cut input: the
        // cut is a choice, not a loss to make up.
        const std::uint32_t lc = low_cut_index();
        low_cut_.set(value(lc) > 0.5f, smoother(lc + 1).advance(frames), frames);
        float* cut[2] = {cut_[0].data(), cut_[channels() > 1 ? 1 : 0].data()};
        low_cut_.process(in, cut, frames);
        finisher::modern::apply_quiet_floor(tonal_key() != 0, core_, level_);  // a role: bleed is not learnt
        core_.set_params(current_params());
        core_.process(cut, out, frames);
        // Modern's tonal stage (plan S2b): the role's HPF and taste sections
        // on the corrected base, before the paths join and before the level
        // match, which so counts its boosts (A.9 rail 2).
        tonal_.select(tonal_key());
        tonal_.process(out, frames);
        // Modern's parallel paths, summed before the level match so it
        // counts them (ADR-0356 section 11.1). Classic: nothing runs.
        paths_.process(cut, out, frames, path_profile(), paths_active(), advance_macros(frames));
        // The Master's glue (Modern, role Dense): after the base and its
        // tonal stage, before the level match and the true-peak ceiling.
        if (master()) tail_.glue(out, frames, glue_amount());
        apply_level_match(cut, out, frames);
        apply_match(in, out, frames);
        // After both matches measured, so neither gives them back (Classic asks
        // neutral): the Master's Tone..ceiling, the Track's Width, high cut.
        if (master()) tail_.finish(out, frames, tail_asks());
        else track_tail_.finish(out, frames, finisher::read_track_s19(modern(), value_fn()));
    }

private:
    std::uint32_t hold_index() const noexcept { return master() ? kMasterHold : kTrackHold; }

    // prepare(): what was held goes back in, and is in the filter before the
    // first sample.
    void prepare_hold() noexcept {
        held_gain_.set_ramp_samples(static_cast<std::uint32_t>(0.05 * sample_rate()));
        take_seen_ = value(hold_index());
        take_armed_ = false;
        seen_hold_in_ = hold_in_.generation() - 2;  // read it again
        if (take_seen_ < 0.5f) core_.hold().follow();
        else if (core_.hold().mode() == finisher::Hold::Mode::Follow) core_.hold().analyse();
        load_held();
        core_.set_params(current_params());
        core_.land();
        held_gain_.reset(held_goal_ = core_.held_level_gain());
        publish_hold();
    }

    // A state load's measurement, when there is a new one and Analyze is on.
    void load_held() noexcept SONORA_RT {
        const std::uint32_t gen = hold_in_.generation();
        if (gen == seen_hold_in_) return;
        finisher::HoldMeasurement m;
        bool present = false;
        if (!hold_in_.read(m, present)) return;
        if (value(hold_index()) < 0.5f) return;  // kept for when Analyze is on
        seen_hold_in_ = gen;
        if (present) core_.hold().set_measurement(m);
    }

    // Audio thread, per chunk. A higher count is a new press of Analyze; a
    // lower one (an undo) keeps what is held. The first block after prepare()
    // takes the value as it finds it: a host may hand a restored session's
    // value over only then, and that is not a press.
    void sync_hold() noexcept SONORA_RT {
        finisher::Hold& hold = core_.hold();
        const float take = value(hold_index());
        // Switched off: what was loaded and never used is forgotten with it.
        if (take < 0.5f && take_seen_ >= 0.5f) seen_hold_in_ = hold_in_.generation();
        if (take < 0.5f) hold.follow();
        else if (hold.mode() == finisher::Hold::Mode::Follow || (take_armed_ && take > take_seen_)) hold.analyse();
        take_seen_ = take;
        take_armed_ = true;
        load_held();
        publish_hold();
    }

    void publish_hold() noexcept SONORA_RT {
        const finisher::Hold& hold = core_.hold();
        if (hold.generation() == seen_hold_gen_) return;
        seen_hold_gen_ = hold.generation();
        hold_out_.write(hold.mode() == finisher::Hold::Mode::Held ? &hold.measurement() : nullptr);
    }

    bool master() const noexcept { return variant_ == Variant::Master; }
    std::uint32_t engine_index() const noexcept { return master() ? kMasterEngine : kTrackEngine; }
    bool modern() const noexcept { return value(engine_index()) > 0.5f; }

    // The Modern table's entry the controls ask for: a role (Track, Modern)
    // picks one after the generic profiles; None leaves `profile` alone.
    // Classic never reads this: its table is the frozen copy.
    std::uint32_t modern_index() const noexcept {
        const std::uint32_t n = modern_.count == 0 ? 1 : modern_.count;
        const auto role = static_cast<std::uint32_t>(value(master() ? kMasterRole : kTrackRole) + 0.5f);
        if (role > 0 && modern_generic_ + role <= modern_.count) return modern_generic_ + role - 1;
        return std::min<std::uint32_t>(static_cast<std::uint32_t>(value(kProfile) + 0.5f), n - 1);
    }
    std::size_t path_profile() const noexcept { return modern_index(); }
    // 0..1: the glue stage's amount; only Modern, Master, role Dense.
    float glue_amount() noexcept {
        if (!master() || !modern() || value(kMasterRole) < 0.5f) return 0.0f;
        return std::clamp(static_cast<float>(smoother(kMasterGlue).current()) * 0.01f, 0.0f, 1.0f);
    }
    // The paths run only in Modern and, on a Track, only with `paths_on`.
    bool paths_active() const noexcept { return modern() && (master() || value(kTrackPathsOn) > 0.5f); }

    // The tonal stage's row: 0 = none (Classic, no role); then
    // two per Modern profile, the recording taste entries off and on.
    std::size_t tonal_key() const noexcept {
        const std::uint32_t role = static_cast<std::uint32_t>(value(master() ? kMasterRole : kTrackRole) + 0.5f);
        if (!modern() || role == 0) return 0;
        // The Master has no recording entries to switch (dense is all generic).
        const bool taste = !master() && value(kTrackLearnTaste) > 0.5f;
        return 1 + 2 * static_cast<std::size_t>(modern_index()) + (taste ? 1 : 0);
    }

    // Control thread, once: every Modern profile's design, both ways.
    void build_tonal_designs() {
        namespace m = finisher::modern;
        tonal_designs_.assign(1, m::TonalDesign{});
        const auto& entries = m::seed_entries(variant_);
        for (std::uint32_t i = 0; i < modern_.count && i < entries.size(); ++i)
            for (bool recording : {false, true})
                tonal_designs_.push_back(entries[i].role ? m::design_tonal(entries[i].tonal, recording)
                                                         : m::TonalDesign{});
    }

    // The macros (Track only; the Master has no paths and no macros).
    finisher::modern::MacroValues macros_now() noexcept {
        finisher::modern::MacroValues m{};
        if (!master())
            for (std::uint32_t i = 0; i < m.size(); ++i) m[i] = static_cast<float>(smoother(kTrackBody + i).current());
        return m;
    }
    finisher::modern::MacroValues advance_macros(std::uint32_t frames) noexcept {
        finisher::modern::MacroValues m{};
        if (!master())
            for (std::uint32_t i = 0; i < m.size(); ++i)
                m[i] = static_cast<float>(smoother(kTrackBody + i).advance(frames));
        return m;
    }

    struct Table {
        std::array<ProfileRt, finisher::kMaxProfiles> profiles{};
        std::uint32_t count = 0;
    };

    static void load_table(const std::vector<finisher::Profile>& set, Table& t) {
        t.count = static_cast<std::uint32_t>(std::min(set.size(), t.profiles.size()));
        for (std::uint32_t i = 0; i < t.count; ++i) t.profiles[i] = set[i].rt;
    }

    // Modern has no stages of its own yet: it differs from Classic only by
    // the table it reads. A switch glides like a profile change.
    const Table& table() const noexcept {
        return value(engine_index()) > 0.5f ? modern_ : classic_;
    }

    // The profile the controls ask for now. A target file being published
    // at this instant is read next block: `keep` stands in.
    ProfileRt wanted_profile(const ProfileRt& keep) const noexcept {
        const Table& t = table();
        if (t.count == 0) return ProfileRt{};
        const auto index = modern() ? modern_index()
                                    : std::min<std::uint32_t>(static_cast<std::uint32_t>(value(kProfile) + 0.5f), t.count - 1);
        ProfileRt p = t.profiles[index];
        add_learn_bias(p);
        // Target on File with no file loaded steers to the profile, not to
        // the slot's neutral (pink) shape: a session saved on File with an
        // empty slot sounded unlike its profile (owner report, 2026-12-08).
        if (value(kTarget) > 0.5f && has_file_.load(std::memory_order_acquire)) {
            finisher::BandArray shape;
            if (target_slot_.read(shape)) p.target_db = shape;
            else p.target_db = keep.target_db;
        }
        return p;
    }

    // Learn's bias (Modern, Track): added to the profile's target before the
    // glide, so a change of a slot is as gentle as a change of profile. Zero
    // slots add exactly 0.0, and Classic never reads them.
    void add_learn_bias(ProfileRt& p) const noexcept {
        if (master() || !modern()) return;
        std::array<float, finisher::modern::kLearnBands> bias{};
        for (std::uint32_t i = 0; i < bias.size(); ++i) bias[i] = value(kTrackLearnSub + i);
        std::array<double, finisher::kBands> db{};
        finisher::modern::bias_to_bands(bias, band_centres_, db);
        for (std::uint32_t b = 0; b < finisher::kBands; ++b) p.target_db[b] += db[b];
    }

    static bool same(const ProfileRt& a, const ProfileRt& b) noexcept {
        return a.target_db == b.target_db && a.side_db == b.side_db && a.low_hz == b.low_hz &&
               a.high_hz == b.high_hz && a.tonal_weight == b.tonal_weight && a.air_max_db == b.air_max_db &&
               a.dynamics.threshold_db == b.dynamics.threshold_db && a.dynamics.ratio == b.dynamics.ratio &&
               a.dynamics.attack_ms == b.dynamics.attack_ms && a.dynamics.release_ms == b.dynamics.release_ms &&
               a.dynamics.max_gr_db == b.dynamics.max_gr_db;
    }

    void advance_profile(std::uint32_t frames) noexcept {
        const ProfileRt want = wanted_profile(goal_);
        if (!same(want, goal_)) {
            // From where the glide is now, so a second change mid-glide
            // does not jump either.
            from_ = cur_;
            goal_ = want;
            morph_.reset(0.0);
            morph_.set_target(1.0);
        }
        const double m = morph_.advance(frames);
        cur_ = m >= 1.0 ? goal_ : lerp(from_, goal_, m);
    }

    finisher::Params current_params() noexcept {
        finisher::Params p;
        p.depth = smoother(kDepth).current() * 0.01;
        p.range_db = smoother(kRange).current();
        p.speed = smoother(kSpeed).current();
        p.low_hz = smoother(kLow).current();
        p.high_hz = smoother(kHigh).current();
        p.open = smoother(kOpen).current() * 0.01;
        p.dynamics = smoother(kDynamics).current() * 0.01;
        if (master()) {
            p.width = smoother(kWidth).current() * 0.01;
            p.ambience = smoother(kAmbience).current() * 0.01;
            p.balance = smoother(kBalance).current() * 0.01;
        } else {
            p.width = p.ambience = p.balance = 0.0;
        }
        p.profile = cur_;
        return p;
    }

    // The Finisher's own running compensation (ADR-0356 decision 1). The
    // meters run when it is off, so switching on finds a settled gain; the
    // switch is a 50 ms crossfade between no gain and the gain.
    void apply_level_match(const float* const* in, float* const* out, std::uint32_t frames) noexcept {
        level_.process(in, out, frames);
        const std::uint32_t chs = channels();
        // Under Analyze nothing rides the level: none while it measures,
        // then the held correction's own static figure.
        const bool held = core_.hold().mode() != finisher::Hold::Mode::Follow;
        if (core_.held_level_gain() != held_goal_) {
            held_goal_ = core_.held_level_gain();
            held_gain_.set_target(held_goal_);
        }
        const double m0 = level_mix_;
        const double m1 = smoother(level_match_index()).advance(frames);
        level_mix_ = m1;
        if (m0 <= 0.0 && m1 <= 0.0) return;
        const double step = (m1 - m0) / static_cast<double>(frames);
        const float* g = level_.gains();
        double m = m0;
        for (std::uint32_t i = 0; i < frames; ++i) {
            m += step;
            const double gain = held ? held_gain_.advance(1) : static_cast<double>(g[i]);
            const float k = static_cast<float>(1.0 + m * (gain - 1.0));
            for (std::uint32_t c = 0; c < chs; ++c) out[c][i] *= k;
        }
    }

    std::uint32_t level_match_index() const noexcept { return master() ? kLevelMatch : kTrackLevelMatch; }
    // The switch; its frequency is the next index in both tables.
    std::uint32_t low_cut_index() const noexcept { return master() ? kLowCut : kTrackLowCut; }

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

    finisher::MasterTail::Asks tail_asks() noexcept {
        return finisher::read_master_asks(modern(), value_fn(), smoother(kCeilingDbtp).current());
    }

    static double mean_square(const float* const* x, std::uint32_t i, std::uint32_t chs) noexcept {
        double s = 0.0;
        for (std::uint32_t c = 0; c < chs; ++c) s += static_cast<double>(x[c][i]) * x[c][i];
        return s / static_cast<double>(chs);
    }

    const Variant variant_;
    finisher::FinisherCore core_;
    ui::Frame frame_;
    LevelMatch match_;
    double match_mix_ = 0.0;
    finisher::LoudnessMatch level_;
    double level_mix_ = 0.0;
    finisher::LowCut low_cut_;
    std::unique_ptr<finisher::PathFactory> path_factory_ = finisher::modern::make_native_path_factory();
    finisher::modern::PathBank paths_;
    std::vector<finisher::modern::TonalDesign> tonal_designs_;
    finisher::modern::TasteLayer tonal_;
    finisher::modern::GlueSpec glue_spec_;
    finisher::MasterTail tail_;
    finisher::TrackTail track_tail_;
    std::array<std::vector<float>, 2> cut_;  // the cut input, max_frames each

    tonaltrim::TargetSlot target_slot_;
    std::atomic<bool> has_file_{false};  // set by load() (control thread), read in render()
    Table classic_, modern_;
    std::uint32_t modern_generic_ = 0;
    std::array<double, finisher::kBands> band_centres_ = tonaltrim::band_centres();
    ProfileRt from_, goal_, cur_;
    dsp::LinearSmoother morph_;

    // Analyze (hold.h): the measurement in and out, and the press counter.
    mutable std::mutex hold_mutex_;  // control threads
    HoldSlot hold_in_, hold_out_;
    std::uint32_t seen_hold_in_ = 0, seen_hold_gen_ = 0xFFFFFFFFu, out_at_load_ = 0;
    float take_seen_ = 0.0f;
    bool take_armed_ = false;
    dsp::LinearSmoother held_gain_;
    double held_goal_ = 1.0;
};

}  // namespace

}  // namespace sonora::native

namespace sonora::finisher {

std::unique_ptr<native::Processor> make_processor(Variant variant) {
    return std::make_unique<native::Finisher>(variant);
}

}  // namespace sonora::finisher

namespace sonora::native {

std::unique_ptr<Processor> make_finisher() { return finisher::make_processor(finisher::Variant::Master); }

}  // namespace sonora::native
