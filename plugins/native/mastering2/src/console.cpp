// SPDX-License-Identifier: GPL-3.0-or-later
//
// The console (ADR-0389): the stages in a row on a fixed hop grid, the macros
// and the destination turned into stage parameters, and the readings.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "audition.h"
#include "low_end.h"
#include "routes.h"
#include "sonora/dsp/math.h"
#include "sonora/mastering2/input_check.h"
#include "sonora/mastering2/profile.h"
#include "sonora/mastering2/stage.h"
#include "sonora/native/files.h"
#include "sonora/native/passiveeq.h"
#include "sonora/native/processor_base.h"
#include "two_band_limiter.h"

namespace sonora::native {

namespace mastering2 {
namespace {

// About 2.7 ms at every rate, as ADR-0333 section 1.
std::uint32_t hop_for(double rate) { return rate >= 176400.0 ? 512u : (rate >= 88200.0 ? 256u : 128u); }

const FileSlotInfo kProfileSlot = {"profile", "Mastering profile", "json"};

// Control threads. Bounded, so a wrong file is not read into memory whole.
bool read_whole(const std::string& path, std::string& text, std::string& error) {
    constexpr std::size_t kMaxBytes = std::size_t{1} << 20;
    std::ifstream f(path, std::ios::binary);
    std::string all(kMaxBytes + 1, '\0');
    if (f) f.read(&all[0], static_cast<std::streamsize>(all.size()));
    const auto got = static_cast<std::size_t>(f.gcount());
    if (got == 0 || got > kMaxBytes) {
        error = got == 0 ? "the mastering profile cannot be read, or is empty" : "the file is too large for a mastering profile";
        return false;
    }
    all.resize(got);
    text = std::move(all);
    return true;
}

// The profile is offered twice: as learned state, for a host that calls the
// processor directly, and as a file slot, which is what the plug-in formats
// and the session carry.
class Console final : public ProcessorBase, public StateData, public FileSlots {
public:
    Console() : ProcessorBase(console_descriptor()), hints_(console_hints()) {
        stages_.reserve(kStages);
        for (std::uint32_t s = 0; s < kStages; ++s) stages_.emplace_back(make_stage_processor(s));
        sent_.assign(kRouteCount, 0.0f);
        owner_.assign(kRouteBase + kRouteCount, kNobody);
        for (std::uint32_t s = 0; s < kStages; ++s) owner_[stage_on(s)] = s;
        for (std::uint32_t i = 0; i < kRouteCount; ++i) {
            owner_[kRouteBase + i] = kRoutes[i].stage;
            // A macro moves one stage; every route that names it is there.
            if (kRoutes[i].macro != 0) owner_[kRoutes[i].macro] = kRoutes[i].stage;
        }
        owner_[kGlueAuto] = kStageGlue;
        owner_[kDestination] = owner_[kCeilingDbtp] = kStageLimiter;
        low_end_ = dynamic_cast<LowEndSide*>(stages_[kStageLowEnd].processor());
        for (auto& c : corridor_) c.store(0.0f, std::memory_order_relaxed);
        publish_levels(kMeterIn, kMeterOut);
    }

    const UiHints* ui_hints() const noexcept override { return &hints_; }
    StateData* state_data() noexcept override { return this; }
    const StateData* state_data() const noexcept override { return this; }
    std::string save_data() const override { return write_profile(profile_); }
    bool load_data(const std::string& text, std::string& error) override {
        if (!read_profile(text, profile_, error)) return false;
        // A hop that reads between two of these stores steers for 3 ms by a
        // mix of two corridors, and the leveller moves over a second.
        for (std::uint32_t b = 0; b < kCorridorBands; ++b) {
            corridor_[b].store(static_cast<float>(profile_.corridor_db[b]), std::memory_order_relaxed);
        }
        has_corridor_.store(profile_.measured && profile_.has_corridor, std::memory_order_release);
        return true;
    }

    FileSlots* files() noexcept override { return this; }
    const FileSlots* files() const noexcept override { return this; }
    std::uint32_t slot_count() const noexcept override { return 1; }
    const FileSlotInfo& slot(std::uint32_t) const noexcept override { return kProfileSlot; }
    bool load(std::uint32_t index, const std::string& path, std::string& error) override {
        std::string text;
        if (index != 0) {
            error = "no such file slot";
            return false;
        }
        if (!path.empty() && !read_whole(path, text, error)) return false;
        if (!load_data(text, error)) return false;
        path_ = path;
        return true;
    }
    std::string path(std::uint32_t) const override { return path_; }

protected:
    bool on_prepare() override {
        ready_ = false;
        const bool high = value(kQuality) >= 0.5f;
        hop_ = hop_for(sample_rate());
        std::uint32_t chain = 0;
        for (std::uint32_t s = 0; s < kStages; ++s) {
            if (Processor* p = stages_[s].processor()) configure_stage(s, *p, high);
            send_parameters(s, true);
            if (!stages_[s].prepare(sample_rate(), hop_, channels())) return false;
            stages_[s].set_on(wanted_on(s), true);
            chain += stages_[s].latency();
        }
        if (!audition_.prepare(sample_rate(), hop_, channels(), chain)) return false;
        for (std::uint32_t c = 0; c < channels(); ++c) {
            in_[c].assign(hop_, 0.0f);
            out_[c].assign(hop_, 0.0f);
        }
        set_latency(hop_ + chain);
        std::fill(std::begin(dirty_), std::end(dirty_), false);
        ready_ = true;
        return true;
    }

    void on_reset() noexcept override {
        for (Stage& s : stages_) s.reset();
        audition_.reset();
        check_.reset();
        for (std::uint32_t c = 0; c < 2; ++c) {
            for (float& v : in_[c]) v = 0.0f;
            for (float& v : out_[c]) v = 0.0f;
        }
        fill_ = 0;
        for (float& g : reduction_) g = 0.0f;
    }

    void on_param(std::uint32_t index, bool jump) noexcept override {
        // Before prepare() there is nothing to send to: it reads every value.
        if (!ready_ || owner_[index] == kNobody) return;
        const std::uint32_t s = owner_[index];
        if (jump) {
            send_parameters(s, true);
            stages_[s].set_on(wanted_on(s), true);
        } else {
            dirty_[s] = true;
        }
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        std::uint32_t done = 0;
        while (done < frames) {
            const std::uint32_t n = std::min(frames - done, hop_ - fill_);
            for (std::uint32_t c = 0; c < channels(); ++c) {
                for (std::uint32_t i = 0; i < n; ++i) {
                    out[c][done + i] = out_[c][fill_ + i];
                    in_[c][fill_ + i] = in[c][done + i];
                }
            }
            fill_ += n;
            done += n;
            if (fill_ == hop_) {
                process_hop();
                fill_ = 0;
            }
        }
    }

    void on_publish(Telemetry& t) noexcept override {
        const double integrated = audition_.master().integrated_lufs();
        const double seconds = static_cast<double>(audition_.input().steps()) * 0.01;
        t.meter(kMeterGr, reduction_[kStageLimiter]);
        t.meter(kMeterIntegrated, reading(integrated));
        t.meter(kMeterShortTerm, reading(audition_.master().short_term_lufs()));
        t.meter(kMeterTruePeak, reading(audition_.master().true_peak_dbtp()));
        t.meter(kMeterToTarget, integrated > -70.0 ? static_cast<float>(target_lufs() - integrated) : 0.0f);
        t.meter(kMeterInputState,
                static_cast<float>(check_.state(audition_.input().integrated_lufs(), seconds)));
        float change[kStages], level[kStages];
        for (std::uint32_t s = 0; s < kStages; ++s) {
            const StageMeter m = stages_[s].meter();
            change[s] = m.change_db;
            level[s] = m.out_db;
        }
        t.curve(kCurveChange, change, kStages);
        t.curve(kCurveReduction, reduction_, kStages);
        t.curve(kCurveLevel, level, kStages);
        float low[low_end::kBands] = {};
        if (low_end_ != nullptr && stages_[kStageLowEnd].running()) low_end_->level_gains(low);
        t.curve(kCurveLowEnd, low, low_end::kBands);
        for (float& g : reduction_) g = 0.0f;
    }

private:
    static constexpr std::uint32_t kNobody = kStages;

    static float reading(double db) noexcept { return static_cast<float>(db < -120.0 ? -120.0 : db); }
    bool is_on(std::uint32_t s) const noexcept { return value(stage_on(s)) >= 0.5f; }

    bool macro_wakes(std::uint32_t s) const noexcept {
        for (std::uint32_t m = kMacroBass; m <= kMacroLoud; ++m) {
            if (owner_[m] == s && value(m) != 0.0f) return true;
        }
        return false;
    }
    bool wanted_on(std::uint32_t s) const noexcept { return is_on(s) || macro_wakes(s); }

    Preset preset() const noexcept {
        const auto d = static_cast<std::uint32_t>(std::lround(value(kDestination)));
        return d < kDestCustom ? kPresets[d] : Preset{value(kTargetLufs), value(kCeilingDbtp)};
    }
    double target_lufs() const noexcept { return preset().target_lufs; }

    float route_value(std::uint32_t i, bool macro_only) const noexcept {
        const Route& r = kRoutes[i];
        float v = value(kRouteBase + i);
        if (macro_only && !std::isnan(r.neutral)) v = r.neutral;
        if (r.macro != 0) v += r.macro_range * value(r.macro) * 0.01f;
        const ParamInfo& p = descriptor().params[kRouteBase + i];
        return dsp::clamp(v, p.min, p.max);
    }

    // What the operator, the macros and the destination ask of stage s.
    void send_parameters(std::uint32_t s, bool jump) noexcept SONORA_RT {
        Stage& stage = stages_[s];
        const bool macro_only = !is_on(s) && macro_wakes(s);
        bool selector = false;
        for (std::uint32_t i = 0; i < kRouteCount; ++i) {
            const Route& r = kRoutes[i];
            if (r.stage != s) continue;
            const float v = route_value(i, macro_only);
            if (!jump && v == sent_[i]) continue;
            sent_[i] = v;
            stage.set(r.sub, v, jump);
            selector = selector || (s == kStageTonal && (r.sub == passiveeq::kLfFreq || r.sub == passiveeq::kHfFreq ||
                                                         r.sub == passiveeq::kHfAttenFreq));
        }
        if (selector && !jump) nudge_tonal();
        if (s == kStageLimiter) stage.set(two_band::kCeiling, preset().ceiling_dbtp, jump);
        if (s == kStageGlue) stage.set_level_match(value(kGlueAuto) >= 0.5f);
    }

    // The Tube EQ reads its selectors only when one of its knobs moves
    // (ADR-0389 section 3): 0.001 dB on the low boost is that move.
    void nudge_tonal() noexcept SONORA_RT {
        nudged_ = !nudged_;
        for (std::uint32_t i = 0; i < kRouteCount; ++i) {
            if (kRoutes[i].stage == kStageTonal && kRoutes[i].sub == passiveeq::kLfBoost) {
                stages_[kStageTonal].set(passiveeq::kLfBoost, sent_[i] + (nudged_ ? 1e-3f : 0.0f), false);
            }
        }
    }

    void pass_corridor() noexcept SONORA_RT {
        if (low_end_ == nullptr) return;
        if (!has_corridor_.load(std::memory_order_acquire)) {
            low_end_->set_corridor(nullptr);
            return;
        }
        float db[kCorridorBands];
        for (std::uint32_t b = 0; b < kCorridorBands; ++b) db[b] = corridor_[b].load(std::memory_order_relaxed);
        low_end_->set_corridor(db);
    }

    void process_hop() noexcept SONORA_RT {
        pass_corridor();
        for (std::uint32_t s = 0; s < kStages; ++s) {
            if (!dirty_[s]) continue;
            dirty_[s] = false;
            send_parameters(s, false);
            stages_[s].set_on(wanted_on(s), false);
        }
        const float* in[2] = {in_[0].data(), channels() > 1 ? in_[1].data() : nullptr};
        // out_ has been read to its end, so the chain works in it.
        float* io[2] = {out_[0].data(), channels() > 1 ? out_[1].data() : nullptr};
        for (std::uint32_t c = 0; c < channels(); ++c) {
            for (std::uint32_t i = 0; i < hop_; ++i) io[c][i] = in[c][i];
        }
        if (is_on(kStageAnalysis)) check_.process(in, channels(), hop_);
        for (std::uint32_t s = 0; s < kStages; ++s) {
            stages_[s].process(io, hop_, transport());
            reduction_[s] = std::fmax(reduction_[s], stages_[s].gain_reduction_db());
        }
        AuditionModes modes;
        if (is_on(kStageOutput)) {
            modes.ab = value(kAb) >= 0.5f;
            modes.delta = value(kDelta) >= 0.5f;
            modes.check = static_cast<std::uint32_t>(std::lround(value(kCheck)));
        }
        modes.offline = transport().offline;
        audition_.process(io, in, hop_, modes);
    }

    const UiHints& hints_;
    std::vector<Stage> stages_;
    std::vector<float> sent_;           // per route, what the stage holds
    std::vector<std::uint32_t> owner_;  // per parameter, the stage it moves
    bool dirty_[kStages] = {};
    bool ready_ = false;
    bool nudged_ = false;

    std::uint32_t hop_ = 128, fill_ = 0;
    std::vector<float> in_[2], out_[2];
    Audition audition_;
    InputCheck check_;
    float reduction_[kStages] = {};  // the deepest since the last frame
    static_assert(kCorridorBands == low_end::kBands, "the profile has one value per leveller band");
    LowEndSide* low_end_ = nullptr;  // stage 5's processor, owned by its Stage
    std::atomic<float> corridor_[kCorridorBands];
    std::atomic<bool> has_corridor_{false};
    Profile profile_;   // control threads
    std::string path_;  // too: the file it came from
};

}  // namespace
}  // namespace mastering2

std::unique_ptr<Processor> make_mastering2() { return std::make_unique<mastering2::Console>(); }
const Descriptor& mastering2_descriptor() { return mastering2::console_descriptor(); }

}  // namespace sonora::native
