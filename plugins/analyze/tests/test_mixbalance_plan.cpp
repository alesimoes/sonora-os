// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Balance planner on a real History (ADR-0038/0045, ADR-0315 §4): the
// proposal becomes AddInsert steps appended after what each strip holds, the
// bus chain on the Master before a mastering console, the preview is what
// accept applies, and ONE undo gives the session back unchanged (the session
// compares equal to the original). The operator's own plugins are never
// touched; a stale track or a full strip is refused or noted, not guessed.
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/analyze/mix_balance_plan.h"
#include "sonora/model/history.h"
#include "sonora/model/plan.h"

using namespace sonora;
using namespace sonora::analyze;

namespace {

int g_failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                                                 \
        }                                                                                 \
    } while (0)

model::Id add_track(model::History& h, const char* name) {
    model::AddTrack t;
    t.track = h.current().next_id;
    t.playlist = t.track + 1;
    t.name = name;
    t.playlist_name = std::string(name) + ".01";
    t.channels = 1;
    t.mix.input.push_back(0);
    std::string err;
    CHECK(h.apply(model::Operation{t}, err));
    return t.track;
}

void add_insert(model::History& h, model::Id strip, std::uint8_t slot, const char* uri, const char* name) {
    model::AddInsert op;
    op.track = strip;
    op.insert = h.current().next_id;
    op.slot = slot;
    op.plugin = model::PluginRef{model::PluginFormat::Lv2, uri, name, "1"};
    std::string err;
    CHECK(h.apply(model::Operation{op}, err));
}

ProposalStep eq_step(double gain) {
    ProposalStep s;
    s.plugin_id = "eq";
    s.params = {{"bell1_freq", 220.0}, {"bell1_gain", gain}, {"bell1_q", 1.4}};
    return s;
}

ProposalStep mb_step() {
    ProposalStep s;
    s.plugin_id = "multiband";
    s.params = {{"b2_threshold", -24.0}, {"b2_ratio", 1.8}};
    return s;
}

struct Session {
    model::History h{model::new_session(model::SessionSettings{})};
    model::Id bass = 0, pad = 0;
    Session() {
        bass = add_track(h, "Bass");
        pad = add_track(h, "Pad");
    }
};

MixBalanceProposal proposal_for(const Session& s) {
    MixBalanceProposal p;
    p.leader = std::to_string(s.bass);
    TrackChain t;
    t.track_id = std::to_string(s.pad);
    t.chain.steps.push_back(eq_step(-4.0));
    p.tracks.push_back(t);
    p.bus.steps = {eq_step(-2.0), mb_step()};
    p.diff = {"Track " + t.track_id + ": EQ -4.0 dB @ 220 Hz Q 1.40 - unmasks " + p.leader, "Bus: EQ -2.0 dB @ 220 Hz Q 1.40"};
    return p;
}

const model::TrackEdit* track_of(const model::Snapshot& s, model::Id id) {
    for (const auto& t : s.edit->tracks)
        if (t->id == id) return t.get();
    return nullptr;
}

void test_plan_applies_and_one_undo_restores() {
    Session s;
    add_insert(s.h, s.pad, 0, "http://example.org/some-comp", "Some Comp");  // the operator's own
    const model::Snapshot original = s.h.current();
    MixBalancePlanner planner(proposal_for(s));
    model::Plan plan;
    std::string err;
    CHECK(planner.propose(s.h.current(), plan, err));
    CHECK(plan.label == "Mix Balance");
    CHECK(plan.base_revision == s.h.current().revision);
    CHECK(model::plan_problem(plan).empty());
    CHECK(plan.steps.size() == 3);  // pad eq, bus eq, bus multiband
    if (plan.steps.size() != 3) return;
    const auto* pad = model::get_if<model::AddInsert>(&plan.steps[0].op);
    const auto* bus_eq = model::get_if<model::AddInsert>(&plan.steps[1].op);
    const auto* bus_mb = model::get_if<model::AddInsert>(&plan.steps[2].op);
    CHECK(pad && pad->track == s.pad && pad->slot == 1 && pad->plugin.id == MixBalancePlanner::kEqUri);  // after the operator's
    CHECK(bus_eq && bus_eq->track == model::kMasterOutput && bus_eq->slot == 0 && bus_eq->plugin.id == MixBalancePlanner::kEqUri);
    CHECK(bus_mb && bus_mb->track == model::kMasterOutput && bus_mb->slot == 1 && bus_mb->plugin.id == MixBalancePlanner::kMultibandUri);
    CHECK(pad && !pad->params.empty() && pad->params[1].key == "bell1_gain" && pad->params[1].value == -4.0f);
    CHECK(plan.steps[0].reason.find("unmasks") != std::string::npos);

    model::PlanPreview pv;
    CHECK(model::preview(s.h.current(), plan, model::Selection::all(plan), pv, err));
    bool added = false;
    for (const auto& l : pv.lines) added = added || l.kind == model::DiffKind::Added;
    CHECK(added);

    model::PlanReceipt receipt;
    CHECK(model::accept_plan(s.h, plan, model::Selection::all(plan), receipt, err));
    CHECK(track_of(s.h.current(), s.pad)->inserts.size() == 2);
    CHECK(s.h.current().edit->master_inserts.size() == 2);
    CHECK(track_of(s.h.current(), s.bass)->inserts.empty());  // the leader got nothing
    CHECK(track_of(s.h.current(), s.pad)->inserts[0].plugin.id == "http://example.org/some-comp");  // untouched

    CHECK(model::undo_plan(s.h, receipt, err));
    CHECK(*s.h.current().edit == *original.edit);  // one undo: the session is the original again
}

void test_only_bus_and_only_tracks() {
    Session s;
    model::Plan plan;
    std::string err;
    MixBalancePlanner bus_only(proposal_for(s), {false, true});
    CHECK(bus_only.propose(s.h.current(), plan, err));
    CHECK(plan.steps.size() == 2);
    for (const auto& st : plan.steps) CHECK(model::get_if<model::AddInsert>(&st.op)->track == model::kMasterOutput);
    MixBalancePlanner tracks_only(proposal_for(s), {true, false});
    CHECK(tracks_only.propose(s.h.current(), plan, err));
    CHECK(plan.steps.size() == 1 && model::get_if<model::AddInsert>(&plan.steps[0].op)->track == s.pad);
}

void test_refusals() {
    Session s;
    model::Plan plan;
    std::string err;
    MixBalanceProposal stale = proposal_for(s);
    stale.tracks[0].track_id = "9999";
    CHECK(!MixBalancePlanner(stale).propose(s.h.current(), plan, err));
    CHECK(err.find("9999") != std::string::npos);

    CHECK(!MixBalancePlanner(MixBalanceProposal{}).propose(s.h.current(), plan, err));
    CHECK(err.find("nothing to apply") != std::string::npos);

    // A strip with every insert slot taken: noted, never overwritten.
    for (std::uint8_t slot = 0; slot < model::kInsertSlots; ++slot)
        add_insert(s.h, s.pad, slot, "http://example.org/x", "X");
    MixBalanceProposal one_track;
    one_track.tracks = proposal_for(s).tracks;
    CHECK(!MixBalancePlanner(one_track).propose(s.h.current(), plan, err));
    CHECK(err.find("no free insert slot") != std::string::npos);
    CHECK(track_of(s.h.current(), s.pad)->inserts.size() == model::kInsertSlots);
}

void test_master_console_boundary() {
    Session s;
    model::Plan plan;
    std::string err;
    // A mastering console in slot 5: the bus chain goes in front of it.
    add_insert(s.h, model::kMasterOutput, 5, MixBalancePlanner::kMasteringUri, "Mastering");
    CHECK(MixBalancePlanner(proposal_for(s), {false, true}).propose(s.h.current(), plan, err));
    CHECK(plan.steps.size() == 2);
    CHECK(model::get_if<model::AddInsert>(&plan.steps[0].op)->slot == 0);
    CHECK(model::get_if<model::AddInsert>(&plan.steps[1].op)->slot == 1);
    // A console in slot 1 leaves room for one: the multiband is noted, not added.
    Session t;
    add_insert(t.h, model::kMasterOutput, 1, MixBalancePlanner::kMasteringUri, "Mastering");
    CHECK(MixBalancePlanner(proposal_for(t), {false, true}).propose(t.h.current(), plan, err));
    CHECK(plan.steps.size() == 1 && !plan.notes.empty());
    // A console in slot 0: no room at all.
    Session u;
    add_insert(u.h, model::kMasterOutput, 0, MixBalancePlanner::kMasteringUri, "Mastering");
    CHECK(!MixBalancePlanner(proposal_for(u), {false, true}).propose(u.h.current(), plan, err));
}

}  // namespace

int main() {
    test_plan_applies_and_one_undo_restores();
    test_only_bus_and_only_tracks();
    test_refusals();
    test_master_console_boundary();
    if (g_failures == 0) std::puts("test_analyze_mixbalance_plan: ok");
    return g_failures == 0 ? 0 : 1;
}
