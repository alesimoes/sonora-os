// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master button's rules on given figures (ADR-0389 section 10): what each
// measure turns on, that every stage says why, that a manual stage is left
// alone, and that the words carry the figures.
#include <cmath>
#include <cstdio>
#include <string>

#include "sonora/analyze/master2.h"

using namespace sonora::analyze;
namespace mst = sonora::analyze::master2;
namespace con = sonora::native::mastering2;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", what.c_str());
    ++g_failures;
}

// A mix with nothing wrong: only what measures and what reaches the level.
mst::Figures clean() {
    mst::Figures f;
    f.seconds = 200.0;
    f.integrated_lufs = -18.0;
    f.true_peak_dbtp = -8.0;
    f.peak_to_loudness = 10.0;
    f.correlation = 0.7;
    f.sub_db = -25.0;
    f.low_side_db = -30.0;
    f.hit_db = 12.0;
    f.upper_low_db = 0.0;
    f.level_p90_db = -14.0;
    return f;
}

double value_of(const mst::StagePlan& s, const std::string& id, double missing = -999.0) {
    for (const mst::Setting& v : s.set)
        if (v.id == id) return v.value;
    return missing;
}

bool has(const std::vector<con::Reason>& list, const std::string& code) {
    for (const con::Reason& r : list)
        if (r.code == code) return true;
    return false;
}

void test_clean_mix() {
    const mst::Plan p = mst::decide(clean(), {});
    for (std::uint32_t s = 0; s < con::kStages; ++s) {
        const bool always = s == con::kStageInput || s == con::kStageAnalysis || s == con::kStageLimiter ||
                            s == con::kStageOutput;
        const std::string name = "stage " + std::to_string(s + 1);
        check(p.stage[s].on == always, name + (always ? " is on" : " is off in a clean mix"));
        check(!p.stage[s].reasons.empty(), name + " says why");
        if (!always) check(has(p.stage[s].reasons, "nothing_to_do"), name + " says there is nothing to do");
    }
    check(p.fix_in_mix.empty(), "nothing to fix in a clean mix");
    check(p.profile.measured && p.profile.has_corridor, "the profile is learned");
}

void test_each_measure() {
    struct Case {
        const char* name;
        std::uint32_t stage;
        const char* code;
        void (*spoil)(mst::Figures&);
    };
    const Case cases[] = {
        {"rumble", con::kStageEq, "rumble", [](mst::Figures& f) { f.sub_db = -3.0; }},
        {"mud", con::kStageEq, "mud", [](mst::Figures& f) { f.tone_mud_db = 4.0; }},
        {"resonance", con::kStageEq, "resonance", [](mst::Figures& f) { f.resonances = {{640.0, 5.5}}; }},
        {"harsh", con::kStageDeess, "harsh_peak",
         [](mst::Figures& f) { f.resonances = {{9200.0, 4.5}}; f.harsh_p90_db = -40.0; }},
        {"low end", con::kStageLowEnd, "low_end_uneven",
         [](mst::Figures& f) { f.low_spread_db = 2.3; f.low_worst_hz = 85.0; f.low_worst_db = 4.7; }},
        {"hits", con::kStageLowEnd, "hits_weak", [](mst::Figures& f) { f.hit_db = 5.0; f.kick_hz = 62.0; }},
        {"phone", con::kStageLowEnd, "low_end_small_speaker", [](mst::Figures& f) { f.upper_low_db = -6.0; }},
        {"wide lows", con::kStageLowEnd, "low_end_wide", [](mst::Figures& f) { f.low_side_db = -6.0; }},
        {"dull", con::kStageTonal, "dull_top", [](mst::Figures& f) { f.tone_air_db = -4.0; }},
        {"glue", con::kStageGlue, "glue", [](mst::Figures& f) { f.peak_to_loudness = 14.0; }},
        {"band", con::kStageMultiband, "band_uneven", [](mst::Figures& f) { f.band_spread_db = {9.0, 2.0, 2.0, 2.0}; }},
        {"mids", con::kStageColour, "thin_mids", [](mst::Figures& f) { f.tone_mid_db = -4.0; }},
        {"attacks", con::kStageTransient, "flat_attacks", [](mst::Figures& f) { f.peak_to_loudness = 7.0; }},
        {"mono", con::kStageImage, "mono_unsafe", [](mst::Figures& f) { f.correlation = 0.1; }},
        {"narrow", con::kStageImage, "narrow", [](mst::Figures& f) { f.correlation = 0.99; }},
        {"peaks", con::kStageClip, "tall_peaks", [](mst::Figures& f) { f.true_peak_dbtp = -2.0; }},
        {"clipped", con::kStageInput, "input_clipped", [](mst::Figures& f) { f.input = con::kInputClipped; }},
        {"limited", con::kStageInput, "input_limited", [](mst::Figures& f) { f.input = con::kInputLimited; }},
    };
    for (const Case& c : cases) {
        mst::Figures f = clean();
        c.spoil(f);
        const mst::Plan p = mst::decide(f, {});
        const mst::StagePlan& s = p.stage[c.stage];
        check(s.on && has(s.reasons, c.code), std::string(c.name) + ": turns its stage on with its reason");
        for (const con::Reason& r : s.reasons) {
            const std::string text = mst::reason_text(r);
            check(text != r.code && text.find('?') == std::string::npos, std::string(c.name) + ": words for " + r.code);
        }
    }
}

void test_the_owners_sentence() {
    const std::string text = mst::reason_text({con::kStageLowEnd, "low_end_uneven", {85.0, 4.7, 3.0}});
    check(text == "Low end: 85 Hz is +4.7 dB off its neighbours' line; levelled by 3.0 dB", "words: " + text);
    check(mst::reason_text({0, "from_the_future", {}}) == "from_the_future", "an unknown code is shown as it is");
    check(mst::reason_text({con::kStageGlue, "glue", {}}).find('?') != std::string::npos, "a missing figure is not read");
}

void test_limits() {
    mst::Figures f = clean();
    f.low_spread_db = 20.0;
    f.low_worst_db = -20.0;
    f.hit_db = -20.0;
    f.kick_hz = 60.0;
    f.resonances = {{300.0, 30.0}, {500.0, 30.0}, {700.0, 30.0}, {900.0, 30.0}, {1200.0, 30.0}, {8000.0, 30.0}};
    f.tone_mud_db = 30.0;
    f.tone_air_db = -30.0;
    f.integrated_lufs = -60.0;
    const mst::Plan p = mst::decide(f, {});
    const auto& d = sonora::native::mastering2_descriptor();
    for (const mst::StagePlan& s : p.stage)
        for (const mst::Setting& v : s.set) {
            bool inside = false;
            for (std::uint32_t i = 0; i < d.param_count; ++i)
                if (v.id == d.params[i].id) inside = v.value >= d.params[i].min && v.value <= d.params[i].max;
            check(inside, v.id + " exists and stays in its range");
        }
    check(value_of(p.stage[con::kStageLowEnd], "s05_level") <= 85.0, "the leveller is never all the way up");
    check(value_of(p.stage[con::kStageEq], "s03_bell1_gain") >= -3.0, "a corrective cut is at most 3 dB");
    check(has(p.fix_in_mix, "mix_resonance") && has(p.fix_in_mix, "mix_low_band"), "what is too much goes to the mix");
}

void test_manual() {
    mst::Figures f = clean();
    f.low_spread_db = 3.0;
    f.tone_mud_db = 5.0;
    mst::Request r;
    r.manual[con::kStageLowEnd] = r.manual[con::kStageInput] = true;
    r.present = {{"s05_level", 20.0}, {"s01_trim", 3.0}};
    const mst::Plan p = mst::decide(f, r);
    check(p.stage[con::kStageLowEnd].manual && p.stage[con::kStageLowEnd].set.empty(), "a manual stage gets no settings");
    check(p.stage[con::kStageEq].on, "the others are still decided");
    // The operator's 3 dB of trim leaves 1 dB to -14, not the rules' 4.
    check(std::fabs(value_of(p.stage[con::kStageLimiter], "s13_drive") - 1.0) < 1e-6, "the drive counts his trim");
}

}  // namespace

int main() {
    test_clean_mix();
    test_each_measure();
    test_the_owners_sentence();
    test_limits();
    test_manual();
    if (g_failures == 0) std::puts("master2 rules: ok");
    return g_failures == 0 ? 0 : 1;
}
