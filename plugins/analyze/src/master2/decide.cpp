// SPDX-License-Identifier: GPL-3.0-or-later
//
// The rules of the Master button, stage by stage in the order of the flow
// (ADR-0389 section 10). Every threshold is in Rules below, so what is a
// matter of taste is in one place; every stage says why it is on or that it
// found nothing to do. The limits are a mastering engineer's, not a mixer's:
// what would need more goes to the "fix in the mix" list.
#include <algorithm>
#include <cmath>

#include "sonora/analyze/master2.h"

namespace sonora::analyze::master2 {

namespace {

struct Rules {
    double working_lufs = -18.0;   // where the stages' thresholds are reckoned
    double trim_max_db = 18.0;
    double sub_db = -9.0;          // rumble: below 25 Hz against 40-80 Hz
    double notch_from_db = 4.0, notch_share = 0.5, notch_max_db = 3.0;
    double mud_from_db = 2.5, mud_max_db = 2.0;
    double harsh_from_db = 3.0, harsh_max_db = 6.0;
    double low_spread_db = 1.2, low_worst_db = 2.0, low_range_db = 4.0;
    double hit_wanted_db = 9.0, hit_max_db = 3.0;
    double low_side_db = -14.0, mono_hz = 110.0;
    double small_speaker_db = -3.0;  // 100-250 Hz against 40-100 Hz
    double air_from_db = -2.0, air_max_db = 2.5;
    double glue_from_db = 11.0, glue_db = 1.5;  // peak to loudness
    double band_spread_db = 4.0;     // over the mean of the other bands
    double dull_from_db = -2.5;
    double flat_attack_db = 9.0;     // peak to loudness of a flattened mix
    double narrow = 0.95, unsafe = 0.2, mono_loss_db = 3.0;
    double clip_from_db = 3.0, clip_max_db = 2.0;
    double cost_db = 6.0;            // limiting that costs punch
    double fix_band_db = 6.0;
};
constexpr Rules kRules;

double round_to(double v, double step) { return std::round(v / step) * step; }

class Planner {
public:
    Planner(const Figures& f, const Request& r) : f_(f), r_(r) {}

    Plan make() {
        input();
        analysis();
        corrective();
        deess();
        low_end();
        tonal();
        glue();
        multiband();
        colour();
        transient();
        image();
        loudness();
        output();
        fixes();
        finish();
        return std::move(p_);
    }

private:
    StagePlan& at(std::uint32_t s) { return p_.stage[s]; }
    void set(std::uint32_t s, const char* id, double v) { at(s).set.push_back({id, v}); }
    void why(std::uint32_t s, const char* code, std::vector<double> figures) {
        at(s).on = true;
        at(s).reasons.push_back({s, code, std::move(figures)});
    }
    void fix(const char* code, std::vector<double> figures) {
        p_.fix_in_mix.push_back({m2::kStageAnalysis, code, std::move(figures)});
    }

    void input() {
        constexpr std::uint32_t s = m2::kStageInput;
        // The clipper and the compressors need headroom to work in, so the
        // mix is brought to one level before them, whatever it came at.
        trim_ = std::clamp(round_to(kRules.working_lufs - f_.integrated_lufs, 0.1), -kRules.trim_max_db,
                           kRules.trim_max_db);
        if (r_.manual[s]) {
            trim_ = 0.0;
            for (const Setting& v : r_.present)
                if (v.id == "s01_trim") trim_ = v.value;
        }
        if (f_.input == m2::kInputClipped) why(s, "input_clipped", {f_.true_peak_dbtp});
        if (f_.input == m2::kInputLimited) why(s, "input_limited", {f_.true_peak_dbtp, f_.peak_to_loudness});
        why(s, "input_trim", {f_.integrated_lufs, trim_});
        set(s, "s01_trim", trim_);
    }

    void analysis() { why(m2::kStageAnalysis, "measured", {f_.seconds, f_.integrated_lufs, f_.true_peak_dbtp}); }

    void corrective() {
        constexpr std::uint32_t s = m2::kStageEq;
        const bool rumble = f_.sub_db > kRules.sub_db;
        set(s, "s03_hpf_on", rumble ? 1.0 : 0.0);
        if (rumble) {
            set(s, "s03_hpf_freq", 25.0);
            why(s, "rumble", {f_.sub_db});
        }
        static const char* const kFreq[] = {"s03_bell1_freq", "s03_bell2_freq", "s03_bell3_freq", "s03_bell4_freq"};
        static const char* const kGain[] = {"s03_bell1_gain", "s03_bell2_gain", "s03_bell3_gain", "s03_bell4_gain"};
        static const char* const kQ[] = {"s03_bell1_q", "s03_bell2_q", "s03_bell3_q", "s03_bell4_q"};
        std::uint32_t bell = 0;
        auto cut = [&](double hz, double db, double q) {
            set(s, kFreq[bell], round_to(hz, 1.0));
            set(s, kGain[bell], round_to(-db, 0.1));
            set(s, kQ[bell], q);
            ++bell;
        };
        if (f_.tone_mud_db > kRules.mud_from_db) {
            const double db = std::min(0.5 * f_.tone_mud_db, kRules.mud_max_db);
            cut(350.0, db, 0.9);
            why(s, "mud", {f_.tone_mud_db, db});
        }
        // Above 2 kHz a peak comes and goes with the cymbals: stage 4's work.
        for (const m2::Resonance& r : f_.resonances) {
            if (bell == 4 || r.hz >= 2000.0 || r.excess_db < kRules.notch_from_db) continue;
            const double db = std::min(kRules.notch_share * r.excess_db, kRules.notch_max_db);
            cut(r.hz, db, 5.0);
            why(s, "resonance", {r.hz, r.excess_db, db});
        }
        // A bell left from an earlier run would stay in the sound.
        while (bell < 4) set(s, kGain[bell++], 0.0);
    }

    void deess() {
        constexpr std::uint32_t s = m2::kStageDeess;
        for (const m2::Resonance& r : f_.resonances) {
            if (r.hz < 2000.0 || r.excess_db < kRules.harsh_from_db) continue;
            const double db = std::min(r.excess_db, kRules.harsh_max_db);
            // Only the loud tenth of the time, when the peak is heard.
            const double threshold = std::clamp(f_.harsh_p90_db + 3.0 + trim_, -60.0, 0.0);
            set(s, "s04_freq", round_to(r.hz, 1.0));
            set(s, "s04_q", 3.0);
            set(s, "s04_threshold", round_to(threshold, 0.1));
            set(s, "s04_ratio", 3.0);
            set(s, "s04_range", round_to(db, 0.1));
            why(s, "harsh_peak", {r.hz, r.excess_db, db});
            return;
        }
    }

    void low_end() {
        constexpr std::uint32_t s = m2::kStageLowEnd;
        double level = 0.0, hit = 0.0, harmonics = 0.0, width = 100.0;
        if (f_.low_spread_db > kRules.low_spread_db || std::fabs(f_.low_worst_db) > kRules.low_worst_db) {
            level = std::clamp(round_to(40.0 + 15.0 * f_.low_spread_db, 5.0), 40.0, 85.0);
            const double moved = std::min(std::fabs(f_.low_worst_db) * level * 0.01, kRules.low_range_db);
            why(s, "low_end_uneven", {f_.low_worst_hz, f_.low_worst_db, moved});
        }
        const bool drums = f_.kick_hz > 0.0 || f_.tom_hz > 0.0;
        if (drums && f_.hit_db < kRules.hit_wanted_db) {
            hit = std::clamp(round_to(0.7 * (kRules.hit_wanted_db - f_.hit_db), 0.5), 0.5, kRules.hit_max_db);
            why(s, "hits_weak", {f_.hit_db, hit, f_.kick_hz});
        }
        if (f_.upper_low_db < kRules.small_speaker_db) {
            harmonics = 30.0;
            why(s, "low_end_small_speaker", {f_.upper_low_db, harmonics});
        }
        if (f_.low_side_db > kRules.low_side_db) {
            width = 0.0;
            set(s, "s05_mono_freq", kRules.mono_hz);
            why(s, "low_end_wide", {f_.low_side_db, kRules.mono_hz});
        }
        set(s, "s05_level", level);
        set(s, "s05_hit", hit);
        set(s, "s05_harmonics", harmonics);
        set(s, "s05_mono_width", width);
    }

    void tonal() {
        if (f_.tone_air_db >= kRules.air_from_db) return;
        constexpr std::uint32_t s = m2::kStageTonal;
        const double db = std::min(round_to(-0.5 * f_.tone_air_db, 0.1), kRules.air_max_db);
        set(s, "s06_lf_boost", 0.0);
        set(s, "s06_lf_cut", 0.0);
        set(s, "s06_hf_boost", db);
        set(s, "s06_hf_q", 0.5);
        set(s, "s06_hf_freq", kAirChoice);
        set(s, "s06_hf_cut", 0.0);
        why(s, "dull_top", {f_.tone_air_db, db});
    }

    void glue() {
        if (f_.peak_to_loudness < kRules.glue_from_db || f_.input != m2::kInputOk) return;
        constexpr std::uint32_t s = m2::kStageGlue;
        // At the softest ratio, 2:1, half of what is over comes off.
        const double threshold = std::clamp(f_.level_p90_db + trim_ - 2.0 * kRules.glue_db, -40.0, 0.0);
        set(s, "s07_threshold", round_to(threshold, 0.1));
        set(s, "s07_ratio", 0.0);
        set(s, "s07_attack", 30.0);
        set(s, "s07_auto_release", 1.0);
        set(s, "s07_makeup", 0.0);
        set(s, "s07_auto", 1.0);
        why(s, "glue", {f_.peak_to_loudness, kRules.glue_db});
    }

    void multiband() {
        constexpr std::uint32_t s = m2::kStageMultiband;
        static const char* const kThreshold[] = {"s08_b1_threshold", "s08_b2_threshold", "s08_b3_threshold",
                                                 "s08_b4_threshold"};
        static const char* const kRatio[] = {"s08_b1_ratio", "s08_b2_ratio", "s08_b3_ratio", "s08_b4_ratio"};
        static const char* const kMakeup[] = {"s08_b1_makeup", "s08_b2_makeup", "s08_b3_makeup", "s08_b4_makeup"};
        double total = 0.0;
        for (const double v : f_.band_spread_db) total += v;
        for (std::uint32_t b = 0; b < kWideBands; ++b) {
            const double others = (total - f_.band_spread_db[b]) / (kWideBands - 1);
            const double excess = f_.band_spread_db[b] - others;
            const bool moves = excess > kRules.band_spread_db;
            set(s, kRatio[b], moves ? 2.0 : 1.0);
            set(s, kMakeup[b], 0.0);
            if (!moves) continue;
            set(s, kThreshold[b], round_to(std::clamp(f_.band_p90_db[b] + trim_ - 4.0, -60.0, 0.0), 0.1));
            why(s, "band_uneven", {double(b + 1), f_.band_spread_db[b], others});
        }
    }

    void colour() {
        if (f_.tone_mid_db >= kRules.dull_from_db || f_.input != m2::kInputOk) return;
        constexpr std::uint32_t s = m2::kStageColour;
        set(s, "s09_drive", 6.0);
        set(s, "s09_mix", 20.0);
        why(s, "thin_mids", {f_.tone_mid_db, 20.0});
    }

    void transient() {
        if (f_.peak_to_loudness >= kRules.flat_attack_db) return;
        constexpr std::uint32_t s = m2::kStageTransient;
        set(s, "s10_attack", 2.0);
        set(s, "s10_sustain", 0.0);
        why(s, "flat_attacks", {f_.peak_to_loudness, 2.0});
    }

    void image() {
        constexpr std::uint32_t s = m2::kStageImage;
        double mid = 100.0, high = 100.0;
        if (f_.correlation < kRules.unsafe || f_.worst_mono_loss_db > kRules.mono_loss_db) {
            mid = high = 80.0;
            why(s, "mono_unsafe", {f_.correlation, f_.worst_mono_loss_db, f_.worst_mono_hz, mid});
        } else if (f_.correlation > kRules.narrow) {
            mid = 115.0;
            high = 125.0;
            why(s, "narrow", {f_.correlation, mid, high});
        }
        set(s, "s11_width_low", 100.0);  // stage 5 holds the low end
        set(s, "s11_width_mid", mid);
        set(s, "s11_width_high", high);
    }

    // Stages 12 and 13 share the gain that is still missing.
    void loudness() {
        const double gain = r_.target_lufs - (f_.integrated_lufs + trim_);
        const double peak = f_.true_peak_dbtp + trim_;
        const double over = peak + gain - r_.ceiling_dbtp;
        double before = 0.0;
        if (over > kRules.clip_from_db && f_.input != m2::kInputClipped) {
            constexpr std::uint32_t s = m2::kStageClip;
            const double taken = std::min(over - kRules.clip_from_db, kRules.clip_max_db);
            // Drive the tallest peak `taken` dB over the clipper's ceiling;
            // where it is over by more already, the drive stays at 0.
            before = std::clamp(round_to(r_.ceiling_dbtp + taken - peak, 0.1), 0.0, std::min(18.0, std::max(gain, 0.0)));
            set(s, "s12_drive", before);
            set(s, "s12_ceiling", std::clamp(r_.ceiling_dbtp, -12.0, 0.0));
            set(s, "s12_output", 0.0);
            why(s, "tall_peaks", {over, taken});
        }
        constexpr std::uint32_t s = m2::kStageLimiter;
        const double drive = std::clamp(round_to(gain - before, 0.1), 0.0, 24.0);
        set(s, "s13_drive", drive);
        why(s, "reach_target", {f_.integrated_lufs, r_.target_lufs, drive});
        if (over - kRules.clip_max_db > kRules.cost_db) fix("target_costs_punch", {r_.target_lufs, over});
    }

    void output() {
        constexpr std::uint32_t s = m2::kStageOutput;
        set(s, "destination", r_.destination);
        if (r_.destination == m2::kDestCustom) {
            set(s, "target_lufs", r_.target_lufs);
            set(s, "ceiling_dbtp", r_.ceiling_dbtp);
        }
        why(s, "destination", {r_.target_lufs, r_.ceiling_dbtp});
    }

    void fixes() {
        if (f_.input == m2::kInputClipped) fix("mix_clipped", {f_.true_peak_dbtp});
        if (f_.input == m2::kInputLimited) fix("mix_limited", {f_.peak_to_loudness});
        if (std::fabs(f_.low_worst_db) > kRules.fix_band_db) fix("mix_low_band", {f_.low_worst_hz, f_.low_worst_db});
        for (const m2::Resonance& r : f_.resonances)
            if (r.excess_db > 2.0 * kRules.notch_max_db) fix("mix_resonance", {r.hz, r.excess_db});
        if (f_.worst_mono_loss_db > 2.0 * kRules.mono_loss_db)
            fix("mix_phase", {f_.worst_mono_hz, f_.worst_mono_loss_db});
    }

    void finish() {
        // The macros and the auditions sit on top of the stages: left as they
        // were, the loudness found here would not be the one heard.
        for (const char* id : {"m_bass", "m_bright", "m_width", "m_loud", "ab", "delta", "check"})
            p_.console.push_back({id, 0.0});
        m2::Profile& q = p_.profile;
        q.measured = true;
        q.integrated_lufs = f_.integrated_lufs;
        q.true_peak_dbtp = f_.true_peak_dbtp;
        double mean = 0.0;
        for (const double v : f_.low_line_db) mean += v / kLowBands;
        q.has_corridor = true;
        for (std::uint32_t b = 0; b < kLowBands; ++b) q.corridor_db[b] = f_.low_line_db[b] - mean;
        q.kick_hz = f_.kick_hz;
        q.tom_hz = f_.tom_hz;
        q.resonances = f_.resonances;
        for (std::uint32_t s = 0; s < m2::kStages; ++s) {
            StagePlan& stage = p_.stage[s];
            if (r_.manual[s]) {
                stage = StagePlan{};
                stage.manual = true;
                stage.reasons.push_back({s, "manual", {}});
            } else if (stage.reasons.empty()) {
                stage.set.clear();
                stage.reasons.push_back({s, "nothing_to_do", {}});
            }
            q.reasons.insert(q.reasons.end(), stage.reasons.begin(), stage.reasons.end());
        }
    }

    static constexpr double kAirChoice = 5.0;  // 12 kHz, the Tube EQ's sixth position

    const Figures& f_;
    const Request& r_;
    Plan p_;
    double trim_ = 0.0;
};

}  // namespace

Plan decide(const Figures& f, const Request& r) { return Planner(f, r).make(); }

}  // namespace sonora::analyze::master2
