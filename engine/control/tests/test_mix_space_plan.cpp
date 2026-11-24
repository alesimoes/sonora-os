// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ambience planner (plan ai.mix_space PR C, ADR-0335/0336) on synthetic
// sessions: the bus list of the full band, the styles, the hard limits
// refusing (never clamping), the skips named in notes, and the contract
// follow-ups (a doubled guitar is not a backing vocal, a send without a
// track is flagged).
#include <map>
#include <set>
#include <string>

#include "mix_planner_rig.h"
#include "sonora/mix_space.h"
#include "sonora/mix_space_plan.h"
#include "sonora/ref_style.h"

using namespace mix_rig;

namespace {

bool mentions(const std::string& text, const char* word) {
    return text.find(word) != std::string::npos;
}

bool note_has(const Plan& p, const char* subject, const char* word) {
    for (const PlanNote& n : p.notes)
        if (n.subject == subject && mentions(n.text, word)) return true;
    return false;
}

std::set<std::string> bus_names(const Plan& p) {
    std::set<std::string> v;
    for (const PlanStep& s : p.steps)
        if (const auto* b = model::get_if<AddBus>(&s.op)) v.insert(b->name);
    return v;
}

// Send level per (track name, bus name).
std::map<std::pair<std::string, std::string>, float> sends_of(const Snapshot& at, const Plan& p) {
    std::map<Id, std::string> bus, track;
    for (const auto& t : at.edit->tracks) track[t->id] = t->name;
    for (const PlanStep& s : p.steps)
        if (const auto* b = model::get_if<AddBus>(&s.op)) bus[b->bus] = b->name;
    std::map<std::pair<std::string, std::string>, float> out;
    for (const PlanStep& s : p.steps)
        if (const auto* a = model::get_if<AddSend>(&s.op))
            out[{track[a->strip], bus[a->bus]}] = a->mix.level_db;
    return out;
}

float insert_param(const Plan& p, const std::string& bus_name, const char* key) {
    Id bus = 0;
    for (const PlanStep& s : p.steps)
        if (const auto* b = model::get_if<AddBus>(&s.op))
            if (b->name == bus_name) bus = b->bus;
    for (const PlanStep& s : p.steps)
        if (const auto* ai = model::get_if<AddInsert>(&s.op))
            if (ai->track == bus)
                for (const ParamValue& v : ai->params)
                    if (v.key == key) return v.value;
    return -1000.0f;
}

struct Band {
    Rig r{"_space"};
    MixAnalysis a;
    std::string error;
    bool ok = false;
    Band() {
        // Sparse hits: six kit tracks hitting together power-sum their RMS
        // (+7.8 dB), so at 1200/24000 the kit's crest is about 7 dB and the
        // parallel planner rightly calls it dense. 600/48000 keeps it near
        // 13 dB, over the 10 dB the crush needs.
        const Signal hit = bursts(200, 0.9, 600, 48000);
        for (const char* n : {"Kick", "Snare", "Tom 1", "OH L", "OH R", "Drums Room"})
            if (r.add(n, hit) == 0) return;
        for (const char* n : {"Bass", "Gtr L", "Gtr R", "Gtr Solo", "Piano", "Lead Vox", "BV 1",
                              "BV 2"})
            if (r.add(n, tone(330, 0.1)) == 0) return;
        ok = analyse_session(r.h.current(), r.dir.string(), AnalysisHooks{}, a, error);
    }
};

int test_full_band() {
    Band b;
    CHECK(b.ok);
    const Snapshot& at = b.r.h.current();
    Plan space;
    CHECK(propose_mix_plan(MixPlanKind::Space, at, b.a, space, b.error));
    const std::set<std::string> want = {"Vocal Reverb", "Vocal Delay",    "Drum Room",
                                        "Guitar Space", "Keys Space",     "Drum Plate",
                                        "Drum Big Space", "Vocal Double"};
    CHECK(bus_names(space) == want);
    const auto sends = sends_of(at, space);
    // Bass and kick never reach a plate, a big space or a guitar/keys hall.
    for (const auto& [key, level] : sends) {
        if (key.first == "Bass") CHECK(false);
        if (key.first == "Kick") CHECK(key.second == "Drum Room");
        if (key.first == "Drums Room") CHECK(key.second == "Drum Room");
    }
    CHECK(sends.count({"Snare", "Drum Plate"}) == 1 && sends.count({"Tom 1", "Drum Plate"}) == 0);
    CHECK(sends.at({"Gtr Solo", "Guitar Space"}) > sends.at({"Gtr L", "Guitar Space"}));
    CHECK(sends.at({"OH L", "Drum Big Space"}) < sends.at({"Snare", "Drum Big Space"}));
    CHECK(sends.count({"BV 1", "Vocal Double"}) == 1 && sends.count({"Lead Vox", "Vocal Double"}) == 0);
    CHECK(sends.count({"Piano", "Keys Space"}) == 1);
    CHECK(note_has(space, "Track Bass", "dry") && note_has(space, "Track Kick", "kept out"));
    CHECK(check_apply_and_undo(b.r, space, true) == 0);

    // Parallel: overheads lower in the crush than kick, snare and room.
    Plan par;
    CHECK(propose_mix_plan(MixPlanKind::Parallel, b.r.h.current(), b.a, par, b.error));
    CHECK(bus_names(par) == (std::set<std::string>{"Drums Parallel", "Bass Saturation"}));
    const auto ps = sends_of(b.r.h.current(), par);
    const float kick = ps.at({"Kick", "Drums Parallel"});
    CHECK(ps.at({"Snare", "Drums Parallel"}) == kick && ps.at({"Drums Room", "Drums Parallel"}) == kick);
    CHECK(ps.at({"OH L", "Drums Parallel"}) < kick);
    return 0;
}

int test_styles() {
    Band b;
    CHECK(b.ok);
    const LibrarySpaceStyles lib;
    CHECK(lib.styles().size() == 5);
    for (const SpaceStyle& st : lib.styles()) {
        CHECK(st.kind != SpaceKind::Unset);   // ADR-0335 follow-up
        AmbienceOptions o;
        o.style_id = st.id;
        AmbiencePlanner ap(b.a, o);
        Plan plan;
        CHECK(ap.propose(b.r.h.current(), plan, b.error));
        CHECK(validate_space(ap.proposal(), o.limits, &lib).empty());
        CHECK(std::fabs(insert_param(plan, "Guitar Space", "decay") - st.decay_s) < 1e-4);
        CHECK(std::fabs(insert_param(plan, "Keys Space", "low_cut") - st.low_cut_hz) < 1e-3);
        // The plate stays a plate unless the chosen style is one.
        const double plate = st.kind == SpaceKind::Plate ? st.decay_s : 1.6;
        CHECK(std::fabs(insert_param(plan, "Drum Plate", "decay") - plate) < 1e-4);
        for (const SpaceReturn& r : ap.proposal().returns) {
            CHECK(r.low_cut_hz >= o.limits.min_low_cut_hz);
            for (const SpaceSend& s : r.sends) CHECK(s.level_db <= o.limits.max_send_db);
        }
    }
    // Through the joined plan too, so the Mix Assistant's style reaches it.
    AmbienceOptions hall;
    hall.style_id = "wide_hall";
    Plan all;
    CHECK(propose_mix_plan(MixPlanKind::All, b.r.h.current(), b.a, all, b.error, nullptr, nullptr,
                           &hall));
    CHECK(std::fabs(insert_param(all, "Guitar Space", "decay") - 2.4f) < 1e-4);
    CHECK(check_apply_and_undo(b.r, all, true) == 0);

    AmbienceOptions bad;
    bad.style_id = "concert_hall";
    AmbiencePlanner ap(b.a, bad);
    Plan plan;
    CHECK(!ap.propose(b.r.h.current(), plan, b.error) && mentions(b.error, "not in the library"));
    CHECK(space_style_known("", lib) && !space_style_known("concert_hall", lib));
    return 0;
}

// ADR-0346: a style measured from a reference plans like a library style,
// through the same limits; a bad value or tag never registers.
int test_ref_style() {
    Band b;
    CHECK(b.ok);
    RefStyleStore store;
    const RefAwareStyles styles(store);
    std::string why;
    RefStyleValues v;
    v.decay_s = 2.7;
    v.predelay_ms = 33.0;
    v.low_cut_hz = 220.0;
    v.high_cut_hz = 6500.0;
    v.width = 0.7;
    v.wet_db = -15.0;
    CHECK(store.put("mix_a1", v, why));
    SpaceStyle st;
    CHECK(styles.find("refx:mix_a1", st) && st.kind == SpaceKind::BigSpace && st.decay_s == 2.7);
    CHECK(styles.styles().size() == 6 && space_style_known("refx:mix_a1", styles));
    CHECK(!space_style_known("refx:other", styles));

    AmbienceOptions o;
    o.style_id = "refx:mix_a1";
    o.styles = &styles;
    AmbiencePlanner ap(b.a, o);
    Plan plan;
    CHECK(ap.propose(b.r.h.current(), plan, b.error));
    CHECK(std::fabs(insert_param(plan, "Guitar Space", "decay") - 2.7f) < 1e-4);
    CHECK(std::fabs(insert_param(plan, "Guitar Space", "predelay") - 33.0f) < 1e-4);
    CHECK(std::fabs(insert_param(plan, "Keys Space", "low_cut") - 220.0f) < 1e-3);
    // Plate stays the library plate: this style is a Big Space.
    CHECK(std::fabs(insert_param(plan, "Drum Plate", "decay") - 1.6f) < 1e-4);
    CHECK(validate_space(ap.proposal(), o.limits, &styles).empty());
    for (const SpaceSend& s : ap.proposal().returns.front().sends) CHECK(s.level_db <= o.limits.max_send_db);
    for (const SpaceReturn& r : ap.proposal().returns)
        if (r.kind == SpaceKind::BigSpace)
            for (const SpaceSend& s : r.sends) CHECK(!sub_role_keeps_dry(s.role, s.sub));
    CHECK(check_apply_and_undo(b.r, plan, true) == 0);

    // A style the planner was not given is an unknown id, never a guess.
    AmbienceOptions lib_only;
    lib_only.style_id = "refx:mix_a1";
    AmbiencePlanner none(b.a, lib_only);
    Plan p2;
    CHECK(!none.propose(b.r.h.current(), p2, b.error) && mentions(b.error, "not in the library"));

    // Refused, never clamped: tag alphabet, range, non-finite.
    RefStyleValues bad = v;
    bad.decay_s = 25.0;
    CHECK(!store.put("ok", bad, why) && mentions(why, "decay_s"));
    bad = v;
    bad.width = std::nan("");
    CHECK(!store.put("ok", bad, why) && mentions(why, "width"));
    bad = v;
    bad.low_cut_hz = 5.0;
    CHECK(!store.put("ok", bad, why));
    for (const char* tag : {"", "A", "a/b", "a.wav", "a:b", "../x"}) CHECK(!store.put(tag, v, why));
    CHECK(!styles.find("refx:ok", st));
    // A short tail is Other, a middle one a Plate; a replaced tag keeps one entry.
    v.decay_s = 0.8;
    CHECK(store.put("mix_a1", v, why) && store.all().size() == 1 && store.all()[0].kind == SpaceKind::Other);
    v.decay_s = 1.5;
    CHECK(store.put("mix_a1", v, why) && store.all()[0].kind == SpaceKind::Plate);
    store.clear();
    CHECK(!styles.find("refx:mix_a1", st));
    return 0;
}

// A limit is a refusal: the return goes, with the rule in a note; no level
// is pulled into range.
int test_limits_refuse() {
    Band b;
    CHECK(b.ok);
    AmbienceOptions o;
    o.limits.max_send_db = -19.0;   // under Warm Plate's -18 dB, over Wide Hall's -20
    AmbiencePlanner ap(b.a, o);
    Plan plan;
    CHECK(ap.propose(b.r.h.current(), plan, b.error));
    const std::set<std::string> names = bus_names(plan);
    CHECK(names.count("Guitar Space") == 0 && names.count("Drum Plate") == 0);
    CHECK(names.count("Keys Space") == 1);
    CHECK(note_has(plan, "Guitar Space", "send_too_wet"));
    for (const SpaceReturn& r : ap.proposal().returns)
        for (const SpaceSend& s : r.sends) CHECK(s.level_db <= -19.0);

    // A source over the summed limit loses its last send, not a clamp.
    AmbienceOptions sum;
    sum.limits.max_source_sum_db = -17.0;   // snare: plate -18 and hall -20 sum to -15.9
    AmbiencePlanner sp(b.a, sum);
    CHECK(sp.propose(b.r.h.current(), plan, b.error));
    CHECK(note_has(plan, "Snare", "source_sum_too_wet"));
    const auto sends = sends_of(b.r.h.current(), plan);
    CHECK(sends.count({"Snare", "Drum Plate"}) == 1 && sends.count({"Snare", "Drum Big Space"}) == 0);
    return 0;
}

int test_missing_roles() {
    {
        Rig r{"_space_gtr"};
        CHECK(r.add("Gtr L", tone(330, 0.1)) != 0);
        MixAnalysis a;
        std::string error;
        CHECK(analyse_session(r.h.current(), r.dir.string(), AnalysisHooks{}, a, error));
        AmbiencePlanner ap(a);
        Plan plan;
        CHECK(ap.propose(r.h.current(), plan, error));
        CHECK(bus_names(plan) == std::set<std::string>{"Guitar Space"});
        CHECK(note_has(plan, "Keys Space", "no keys") && note_has(plan, "Drum Plate", "no snare"));
        CHECK(note_has(plan, "Drum Big Space", "no snare") && note_has(plan, "Vocal Double", "no backing"));
    }
    {
        // A low-end track among the guitars loses only its own send.
        Rig r{"_space_bassgtr"};
        CHECK(r.add("Gtr L", tone(330, 0.1)) != 0);
        CHECK(r.add("Bass Gtr", tone(330, 0.1)) != 0);
        MixAnalysis a;
        std::string error;
        CHECK(analyse_session(r.h.current(), r.dir.string(), AnalysisHooks{}, a, error));
        AmbiencePlanner ap(a);
        Plan plan;
        CHECK(ap.propose(r.h.current(), plan, error));
        const auto sends = sends_of(r.h.current(), plan);
        CHECK(sends.count({"Gtr L", "Guitar Space"}) == 1);
        CHECK(sends.count({"Bass Gtr", "Guitar Space"}) == 0);
        CHECK(note_has(plan, "Guitar Space", "low_end_to_reverb"));
    }
    Rig empty{"_space_empty"};
    const MixAnalysis a;   // no tracks, nothing measured
    std::string error;
    AmbiencePlanner ap(a);
    Plan plan;
    CHECK(!ap.propose(empty.h.current(), plan, error) && mentions(error, "give space to"));
    return 0;
}

int test_contract_follow_ups() {
    CHECK(sub_role_of("Gtr Dbl") == SubRole::RhythmGuitar);
    CHECK(sub_role_of("Guitar Double") == SubRole::RhythmGuitar);
    CHECK(sub_role_of("Vox Dbl") == SubRole::BackingVocal);
    CHECK(sub_role_of("Gtr Solo") == SubRole::LeadGuitar);
    SpaceProposal p;
    SpaceReturn r;
    r.bus_name = "Guitar Space";
    r.style_id = "warm_plate";
    r.low_cut_hz = 200.0;
    r.sends = {{0, "ghost", Role::Guitars, SubRole::RhythmGuitar, -20.0}};
    p.returns.push_back(r);
    const LibrarySpaceStyles lib;
    const auto v = validate_space(p, SpaceLimits{}, &lib);
    CHECK(v.size() == 1 && v[0].rule == SpaceRule::NoTrack);
    return 0;
}

}  // namespace

int main() {
    if (test_contract_follow_ups() != 0) return 1;
    if (test_full_band() != 0) return 1;
    if (test_styles() != 0) return 1;
    if (test_ref_style() != 0) return 1;
    if (test_limits_refuse() != 0) return 1;
    if (test_missing_roles() != 0) return 1;
    std::printf("test_mix_space_plan OK\n");
    return 0;
}
