// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdio>
#include <string>

#include "sonora/ui_vocal_glue/harmony_model.h"
#include "sonora/ui_vocal_glue/seat_model.h"
#include "sonora/ui_vocal_glue/vocal_glue_fakes.h"

#define CHECK(c)                                                             \
    do {                                                                     \
        if (!(c)) {                                                          \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            return 1;                                                        \
        }                                                                    \
    } while (0)

#define CHECK_EQ_STR(a, b)                                                                   \
    do {                                                                                     \
        const std::string a_ = (a), b_ = (b);                                                \
        if (a_ != b_) {                                                                      \
            std::fprintf(stderr, "FAIL %s:%d\n  got:  %s\n  want: %s\n", __FILE__, __LINE__, \
                         a_.c_str(), b_.c_str());                                            \
            return 1;                                                                        \
        }                                                                                    \
    } while (0)

namespace sonora::ui_vocal_glue::test {

inline KeyDetection key_of(int tonic, bool minor, double confidence) {
    KeyDetection k;
    k.key.tonic = tonic;
    k.key.mode = minor ? analyze::ScaleMode::Minor : analyze::ScaleMode::Major;
    k.key.confidence = confidence;
    k.needs_confirmation = confidence < analyze::kKeyConfirmBelow;
    return k;
}

inline analyze::HarmonyReport harmony_report(const analyze::HarmonySpec& spec, int out_of_scale = 3) {
    analyze::HarmonyReport r;
    r.spec = spec;
    for (std::size_t i = 0; i < spec.voices.size(); ++i)
        r.files.push_back({"vocal_harmony_" + std::to_string(i + 1) + ".wav", spec.voices[i].degree_offset});
    r.out_of_scale_notes = out_of_scale;
    return r;
}

inline analyze::ProposalStep step(analyze::StepTarget t, const std::string& plugin,
                                  std::vector<analyze::ProposalParam> params, const std::string& target_id = {}) {
    analyze::ProposalStep s;
    s.target = t;
    s.plugin_id = plugin;
    s.params = std::move(params);
    s.target_id = target_id;
    return s;
}

// The spec's example: the vocal chain, a room and a slap send, two bed cuts.
inline analyze::VocalGlueProposal proposal() {
    using analyze::StepTarget;
    analyze::VocalGlueProposal p;
    p.chain.steps = {
        step(StepTarget::Track, "eq", {{"hpf_freq", 80}, {"bell1_freq", 250}, {"bell1_gain", -2.0}, {"high_shelf_gain", 1.5}}),
        step(StepTarget::Track, "deesser", {{"frequency", 6500}, {"threshold", -30}, {"range", 6}}),
        step(StepTarget::Track, "compressor", {{"threshold", -20}, {"ratio", 4}, {"attack", 10}, {"release", 150}}),
        step(StepTarget::Track, "saturator", {{"drive", 4}, {"mix", 100}}),
        step(StepTarget::Track, "vocal_balance", {}),
        step(StepTarget::NewAux, "reverb", {{"predelay", 10}, {"decay", 1.1}}, "room"),
        step(StepTarget::NewAux, "delay", {{"feedback", 25}}, "slap"),
    };
    p.chain.steps[5].send_db = -18.0;
    p.chain.steps[6].send_db = -20.0;
    p.bed_cuts = {{"11", 2800, -2.0, 1.4}, {"12", 3200, -1.5, 1.0}};
    return p;
}

inline analyze::VocalSeatFeatures within_features() {
    analyze::VocalSeatFeatures f;
    auto set = [](analyze::SeatValue& v, double x) {
        v.value = x;
        v.valid = true;
    };
    set(f.vocal_to_bed_lu, 2.4);
    set(f.level_iqr_lu, 2.1);
    set(f.masking_loss_db, 3.0);
    set(f.tonal_rms_db, 1.0);
    set(f.sibilance_db, 5.0);
    set(f.crest_db, 11.0);
    set(f.direct_to_reverb_db, 12.0);
    set(f.reverb_rt60_s, 1.0);
    return f;
}

inline analyze::SeatReport seat_report(bool within = true) {
    analyze::SeatReport r;
    r.track_id = "7";
    r.region_start_s = 41.0;
    r.region_end_s = 71.0;
    r.evaluations = 120;
    r.budget = 300;
    r.before = within_features();
    r.after = within_features();
    if (!within) r.after.masking_loss_db.value = 5.2;  // CLOSE: above 4 dB, up to 8
    r.proposal = proposal();
    return r;
}

inline JobOutcome seat_outcome(const analyze::SeatReport& r) {
    JobOutcome o;
    o.kind = JobOutcome::Kind::Done;
    o.seat = r;
    return o;
}

inline ui_tone_match::ReferenceInfo make_ref(double length_s = 60.0, double rate = 48000.0, double level = 0.01) {
    ui_tone_match::ReferenceInfo r;
    r.path = "/refs/my-reference-file.wav";
    r.name = "my-reference-file.wav";
    r.ok = true;
    r.length_s = length_s;
    r.sample_rate = rate;
    r.block_energy.assign(static_cast<std::size_t>(length_s / ui_tone_match::kBlockSeconds), level);
    return r;
}

}  // namespace sonora::ui_vocal_glue::test
