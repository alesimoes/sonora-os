// SPDX-License-Identifier: GPL-3.0-or-later
//
// Vocal Glue's Seat report as a PlanSource on a real History (ADR-0038,
// ADR-0312 §3): Apply is one plan and ONE undo step, and the edit state after
// Undo equals the one before it; each block (a send, its aux) is a step the
// operator may untick, a send needs its aux; a re-run replaces the inserts an
// earlier run added and keeps the others; every value of the proposal is the
// value on the insert; refusals name their reason.
#include <cstdio>
#include <string>

#include "seat_space.h"
#include "sonora/analyze/vocal_glue_planner.h"
#include "sonora/model/history.h"
#include "sonora/model/insert_key.h"
#include "sonora/model/plan.h"

using namespace sonora::analyze;
using namespace sonora::model;
namespace vg = sonora::analyze::vocalglue;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
        ++g_failures;
    }
}

struct Session {
    History h;
    Id vox = 0, gtr = 0, keys = 0, bed = 0, bus = 0;
    Session() : h(make()) {}

    static Snapshot make() {
        SessionSettings s;
        s.name = "seat plan";
        return new_session(s);
    }
    Id add_track(const char* name) {
        AddTrack op;
        op.track = h.current().next_id;
        op.playlist = op.track + 1;
        op.name = name;
        op.playlist_name = std::string(name) + ".01";
        op.channels = 1;
        op.mix.input.push_back(0);
        std::string err;
        check(h.apply(Operation{op}, err), std::string("add track ") + name + ": " + err);
        return op.track;
    }
    void build() {
        vox = add_track("Vox");
        gtr = add_track("Gtr");
        keys = add_track("Keys");
        bed = add_track("Bed");
        AddBus b;
        b.bus = h.current().next_id;
        b.name = "Instruments";
        std::string err;
        check(h.apply(Operation{b}, err), "add bus: " + err);
        bus = b.bus;
    }
};

SeatReport make_report(const Session& s, bool with_ducking = true) {
    vg::SeatSpaceOptions o;
    o.cut_tracks = 2;
    o.ducking = with_ducking;
    o.duck_bus = "Bed";  // a track: the model keys a track's insert, not a bus's (ADR-0058)
    o.vocal_rms_db = -20.0;
    o.bed_rms_db = -22.0;
    const vg::SeatSpace space(o);
    vg::SeatPoint p = space.seed();
    p[vg::kDimDeessThr] = -12.0;
    p[vg::kDimSatDrive] = 4.0;
    p[vg::kDimVbDepth] = 30.0;
    p[vg::kDimLevel] = 5.0;
    p[vg::kDimCutGain1] = -2.0;
    p[vg::kDimCutGain2] = -1.5;
    SeatReport r;
    r.track_id = std::to_string(s.vox);
    r.region_end_s = 30.0;
    r.budget = 300;
    r.evaluations = 120;
    r.proposal.chain = space.chain(p);
    r.proposal.bed_cuts = space.cuts(p, {std::to_string(s.gtr), std::to_string(s.keys)});
    VocalSeatFeatures after;
    after.vocal_to_bed_lu = {2.2, true};
    after.masking_loss_db = {5.5, true};  // amber: shows up in the notes
    r.proposal.chain.residuals = seat_residuals(after, VocalSeatTolerances{});
    return r;
}

const TrackEdit* track(const Snapshot& s, Id id) {
    for (const auto& t : s.edit->tracks)
        if (t->id == id) return t.get();
    return nullptr;
}

const Bus* bus_of(const Snapshot& s, Id id) {
    for (const auto& b : s.edit->buses)
        if (b.id == id) return &b;
    return nullptr;
}

float param_of(const Snapshot& s, Id insert, const char* key, float fallback = -1e9f) {
    const InsertMix* m = s.mix.find_insert(insert);
    if (m)
        for (const auto& p : m->params)
            if (p.key == key) return p.value;
    return fallback;
}

void test_apply_is_one_undo() {
    Session s;
    s.build();
    VocalGluePlanner planner(make_report(s));
    Plan plan;
    std::string err;
    check(planner.propose(s.h.current(), plan, err), "propose: " + err);
    // 5 vocal inserts, 2 auxes of 3 steps, 2 cuts, ducking's 4 (key aux, send, compressor, key).
    check(plan.steps.size() == 17, "the plan has 17 steps: " + std::to_string(plan.steps.size()));
    check(plan.label.find("Vocal Glue") != std::string::npos, "the undo label names the pass");

    const Snapshot before = s.h.current();
    PlanPreview prev;
    check(preview(before, plan, Selection::all(plan), prev, err), "preview: " + err);
    PlanReceipt receipt;
    check(accept_plan(s.h, plan, Selection::all(plan), receipt, err), "accept: " + err);
    check(receipt.pushed_step, "applying made an undo step");
    const Snapshot after = s.h.current();
    check(after.edit == prev.result.edit || *after.edit == *prev.result.edit, "the preview is what accept left");

    const TrackEdit* vox = track(after, s.vox);
    check(vox && vox->inserts.size() == 5, "the vocal holds 5 inserts");
    if (vox) {
        const char* want[] = {"eq", "deesser", "compressor", "saturator", "vocal_balance"};
        for (std::size_t i = 0; i < vox->inserts.size() && i < 5; ++i)
            check(vox->inserts[i].plugin.id == std::string("urn:sonora:native:") + want[i] &&
                      vox->inserts[i].plugin.name.find(kVocalGlueTag) != std::string::npos,
                  std::string("insert ") + std::to_string(i + 1) + " is " + want[i] + ", tagged");
        check(param_of(after, vox->inserts[2].id, "makeup") == 5.0f, "the compressor's make-up is the proposal's, 5 dB");
        check(vox->sends.size() == 3, "the vocal has 3 sends: reverb, delay, the ducking key");
    }
    check(after.edit->buses.size() == before.edit->buses.size() + 3, "three new aux buses");
    for (Id t : {s.gtr, s.keys}) {
        const TrackEdit* g = track(after, t);
        check(g && g->inserts.size() == 1 && g->inserts[0].plugin.id == "urn:sonora:native:eq", "a bed track holds one eq cut");
        if (g && !g->inserts.empty()) check(param_of(after, g->inserts[0].id, "bell1_gain") < 0.0f, "the cut is a cut");
    }
    const TrackEdit* ins = track(after, s.bed);
    check(ins && ins->inserts.size() == 1 && ins->inserts[0].plugin.id == "urn:sonora:native:compressor",
          "the compressor sits on the named bed track");
    if (ins && !ins->inserts.empty()) {
        const Bus* key = bus_of(after, ins->inserts[0].key_bus);
        check(key && key->name == "Vox Key", "it is keyed by the vocal's key aux");
    }

    // One Undo gives back the edit state it found.
    check(s.h.undo(), "undo");
    check(*s.h.current().edit == *before.edit, "after one Undo the edit state equals the original");
}

void test_unticked_blocks_drop_their_dependents() {
    Session s;
    s.build();
    VocalGluePlanner planner(make_report(s, false));
    Plan plan;
    std::string err;
    check(planner.propose(s.h.current(), plan, err), "propose: " + err);
    std::size_t reverb_bus = plan.steps.size();
    for (std::size_t i = 0; i < plan.steps.size(); ++i)
        if (plan.steps[i].title.find("Reverb return") != std::string::npos) reverb_bus = i;
    check(reverb_bus < plan.steps.size(), "the reverb aux is a step of its own");
    Selection sel = Selection::all(plan);
    sel.accepted[reverb_bus] = false;
    const Resolved r = resolve(plan, sel);
    check(r.dropped.size() == 2, "its plugin and its send go with it: " + std::to_string(r.dropped.size()));
    PlanReceipt receipt;
    const Snapshot before = s.h.current();
    check(accept_plan(s.h, plan, sel, receipt, err), "accept the rest: " + err);
    check(s.h.current().edit->buses.size() == before.edit->buses.size() + 1, "only the delay aux was added");
    check(track(s.h.current(), s.vox)->sends.size() == 1, "and only its send");
}

void test_rerun_replaces_its_own() {
    Session s;
    s.build();
    // A foreign insert stays.
    AddInsert foreign;
    foreign.track = s.vox;
    foreign.insert = s.h.current().next_id;
    foreign.slot = 0;
    foreign.plugin = PluginRef{PluginFormat::Lv2, "urn:sonora:native:limiter", "Sonora Limiter", "1"};
    std::string err;
    check(s.h.apply(Operation{foreign}, err), "foreign insert: " + err);
    for (int run = 0; run < 2; ++run) {
        VocalGluePlanner planner(make_report(s, false));
        Plan plan;
        check(planner.propose(s.h.current(), plan, err), "propose: " + err);
        PlanReceipt receipt;
        check(accept_plan(s.h, plan, Selection::all(plan), receipt, err), "accept: " + err);
    }
    const TrackEdit* vox = track(s.h.current(), s.vox);
    std::size_t tagged = 0, other = 0;
    for (const Insert& i : vox->inserts) (i.plugin.name.find(kVocalGlueTag) != std::string::npos ? tagged : other)++;
    check(tagged == 5 && other == 1, "after a second run the vocal holds 5 of ours and the 1 foreign: " + std::to_string(tagged) + "+" + std::to_string(other));
    check(vox->inserts[0].plugin.id == "urn:sonora:native:limiter", "the foreign insert kept its slot");
}

void test_refusals() {
    Session s;
    s.build();
    std::string err;
    Plan plan;
    SeatReport r = make_report(s);
    r.track_id = "999999";
    check(!VocalGluePlanner(r).propose(s.h.current(), plan, err) && err.find("not in the session") != std::string::npos,
          "an unknown vocal track is refused: " + err);
    r = make_report(s);
    r.proposal.bed_cuts[0].gain_db = -5.0;
    check(!VocalGluePlanner(r).propose(s.h.current(), plan, err) && err.find("bed cut") != std::string::npos,
          "a cut over 3 dB is refused: " + err);
    History empty(Session::make());
    Snapshot none = empty.current();
    none.edit = nullptr;
    check(!VocalGluePlanner(make_report(s)).propose(none, plan, err), "no session, no plan");

    // A stale plan: another edit came first.
    VocalGluePlanner planner(make_report(s));
    check(planner.propose(s.h.current(), plan, err), "propose: " + err);
    AddBus other;
    other.bus = s.h.current().next_id;
    other.name = "Other";
    check(s.h.apply(Operation{other}, err), "another edit");
    PlanReceipt receipt;
    check(!accept_plan(s.h, plan, Selection::all(plan), receipt, err), "a stale plan is refused");

    // A bed cut on a track the session does not have: said, not applied.
    r = make_report(s);
    r.proposal.bed_cuts[0].track_id = "424242";
    VocalGluePlanner p2(r);
    check(p2.propose(s.h.current(), plan, err), "propose with a stranger: " + err);
    bool said = false;
    for (const auto& n : plan.notes) said = said || n.subject.find("424242") != std::string::npos;
    check(said, "the missing track is named in the plan's notes");

    // Ducking aimed at an aux bus: the model cannot key a bus's insert (ADR-0058),
    // so it is said and not placed, never an unkeyed compressor on the bus.
    r = make_report(s);
    for (auto& st : r.proposal.chain.steps)
        if (st.target_id == "Bed") st.target_id = "Instruments";
    VocalGluePlanner p3(r);
    check(p3.propose(s.h.current(), plan, err), "propose with a bus target: " + err);
    bool said_bus = false;
    for (const auto& n : plan.notes) said_bus = said_bus || n.text.find("aux bus") != std::string::npos;
    check(said_bus, "a bus as the ducking target is refused in the notes");
    PlanReceipt r3;
    check(accept_plan(s.h, plan, Selection::all(plan), r3, err), "the rest of the plan applies: " + err);
    const Bus* ib = bus_of(s.h.current(), s.bus);
    check(ib && ib->inserts.empty(), "no compressor was put on the bus");
}

}  // namespace

int main() {
    test_apply_is_one_undo();
    test_unticked_blocks_drop_their_dependents();
    test_rerun_replaces_its_own();
    test_refusals();
    if (g_failures) std::fprintf(stderr, "%d check(s) failed\n", g_failures);
    return g_failures ? 1 : 0;
}
