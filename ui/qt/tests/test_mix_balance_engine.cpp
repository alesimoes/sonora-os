// SPDX-License-Identifier: GPL-3.0-or-later
//
// Mix Balance's Apply over a ReplicaDocument and an engine that can refuse
// (ADR-0315): the replica shows an edit at once and takes it back if the
// engine refuses, so the window may say "applied" only after the engine's Ok.
// A refusal stays on the window as a held notice with the engine's words,
// nothing is applied and nothing is on the Undo stack; the engine's Ok gives
// one Undo step with the mono twin of the eq on the mono tracks.
#include <QGuiApplication>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "insert_controller.h"
#include "mix_balance_controller.h"
#include "register_types.h"
#include "replica_document.h"
#include "sonora/api/fake_engine.h"
#include "sonora/ui_mix_balance/mix_balance_fakes.h"

using namespace sonora;
using namespace sonora::ui;
namespace mb = sonora::ui_mix_balance;

namespace {

int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

api::PluginInfo native(const std::string& id, uint32_t channels) {
    api::PluginInfo p;
    p.format = api::PluginFormat::Lv2;
    p.id = "urn:sonora:native:" + id;
    p.name = "AS " + id;
    p.inputs = p.outputs = channels;
    for (const char* k : {"hpf_on", "hpf_freq", "bell1_gain", "bell1_freq"}) {
        api::PluginParam q;
        q.index = static_cast<uint32_t>(p.params.size());
        q.key = k;
        q.name = k;
        p.params.push_back(q);
    }
    return p;
}

constexpr int kTracks = 2;

struct Rig {
    api::testing::FakeEngine fake;
    ControlAdapter engine{fake};
    ReplicaDocument doc;
    InsertController inserts{doc};
    std::vector<std::string> status_line;   // what the 2.5 s status line was told
    std::unique_ptr<MixBalanceController> c;

    static api::testing::FakeEngine::Config config(bool engine_has_mono) {
        api::testing::FakeEngine::Config cfg;
        cfg.tracks = kTracks;
        cfg.plugins = {native("eq", 2)};
        if (engine_has_mono) cfg.plugins.push_back(native("eq-mono", 1));
        return cfg;
    }

    // `engine_has_mono` false: the interface lists eq-mono but the engine does
    // not host it, a refusal the interface cannot foresee.
    explicit Rig(bool engine_has_mono)
        : fake(config(engine_has_mono)),
          doc([this](const api::ModelRequest& r) { return engine.submitModel(r); },
              make_empty_session(kTracks, 48000)) {
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) { doc.receive(u, r); });
        doc.on_refused = [this](const std::string& why) { status_line.push_back(why); };
        std::string error;
        CHECK(engine.connect(error));
        settle();
        api::PluginCatalog cat;
        cat.plugins = {native("eq", 2), native("eq-mono", 1)};
        inserts.set_catalog(cat);
        auto outcome = std::make_shared<mb::RunOutcome>();
        outcome->kind = mb::RunOutcome::Kind::Report;
        outcome->report = make_report();
        c = std::make_unique<MixBalanceController>(
            inserts,
            [outcome](std::string&) -> std::unique_ptr<mb::MixRunner> {
                auto r = std::make_unique<mb::FakeMixRunner>();
                r->outcome = *outcome;
                return r;
            },
            [](std::string&) -> std::unique_ptr<mb::TrackRenderer> {
                return std::make_unique<mb::FakeTrackRenderer>();
            });
    }

    void settle() {
        // The engine answers on its own turns; the replica sees reply and update.
        std::vector<CommandOutcome> replies;
        for (int i = 0; i < 8; ++i) engine.poll(replies);
    }

    analyze::MixBalanceReport make_report() const {
        analyze::MixBalanceReport r;
        r.target = "rock";
        r.region_end_s = 10.0;
        analyze::TrackChain t;
        t.track_id = std::to_string(doc.snapshot().edit->tracks[0]->id);
        analyze::ProposalStep s;
        s.plugin_id = "eq";
        s.params = {{"hpf_on", 1}, {"hpf_freq", 30}, {"bell1_gain", -2.0}, {"bell1_freq", 2800}};
        t.chain.steps.push_back(s);
        r.proposal.tracks.push_back(std::move(t));
        return r;
    }

    QString state() const { return c->view().value("state").toString(); }
    void analysed() {
        c->open();
        c->setGenre("rock");  // a window opens without a target
        c->analyse();
        for (int i = 0; i < 1000 && state() == "analysing"; ++i) c->pollNow();
    }
    size_t track_inserts() const { return doc.snapshot().edit->tracks[0]->inserts.size(); }
};

void the_engines_ok_makes_it_applied_with_the_mono_twin_and_one_undo_step() {
    Rig r(true);
    r.analysed();
    CHECK(r.state() == "balanced");
    r.c->apply();
    CHECK(r.state() != "applied");   // not before the engine has answered
    r.settle();
    CHECK(r.state() == "applied");
    CHECK(r.track_inserts() == 1);
    CHECK(r.doc.snapshot().edit->tracks[0]->inserts[0].plugin.id == "urn:sonora:native:eq-mono");
    CHECK(r.c->notice().isEmpty() && r.status_line.empty());
    std::string why;
    CHECK(r.doc.undo(why));
    r.settle();
    CHECK(r.track_inserts() == 0);   // one Undo step takes it back
}

void an_engine_refusal_is_a_held_notice_and_nothing_is_applied() {
    Rig r(false);
    r.analysed();
    r.c->apply();
    r.settle();
    CHECK(r.state() != "applied");
    CHECK(r.track_inserts() == 0);
    CHECK(r.c->notice().contains("eq-mono"));              // the engine's own words
    CHECK(r.c->notice().contains("Nothing was applied"));
    CHECK(r.status_line.empty());                          // not the 2.5 s line
    CHECK(!r.doc.can_undo());                              // nothing on the Undo stack
    // A held notice stays through further ticks until dismissed.
    r.settle();
    CHECK(r.c->notice().contains("eq-mono"));
    r.c->dismissNotice();
    CHECK(r.c->notice().isEmpty());
}

void a_second_apply_while_waiting_sends_nothing() {
    Rig r(true);
    r.analysed();
    r.c->apply();
    r.c->apply();
    r.settle();
    CHECK(r.track_inserts() == 1);
}

// The link goes before the engine answers: it may already hold the inserts,
// so the window says so instead of "Nothing was applied", and the same
// proposal is not sent a second time.
void a_lost_link_is_unsure_and_the_same_proposal_is_not_sent_again() {
    Rig r(true);
    r.analysed();
    r.c->apply();
    CHECK(r.doc.set_link(false));
    CHECK(r.state() != "applied");
    CHECK(r.c->notice().contains("may have been applied"));
    CHECK(!r.c->notice().contains("Nothing was applied"));
    r.doc.set_link(true);
    r.c->dismissNotice();
    r.c->apply();
    CHECK(r.c->notice().contains("run Analyse again"));
    r.settle();
    CHECK(r.track_inserts() <= 1);
}

// An Ok that arrives after the operator ran Analyse again is about the old
// proposal: it is said, and the new one is not marked Applied.
void a_late_ok_does_not_mark_a_newer_run_applied() {
    Rig r(true);
    r.analysed();
    r.c->apply();
    r.analysed();
    r.settle();
    CHECK(r.state() == "balanced");
    CHECK(r.c->notice().contains("earlier Mix Balance was applied"));
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    the_engines_ok_makes_it_applied_with_the_mono_twin_and_one_undo_step();
    an_engine_refusal_is_a_held_notice_and_nothing_is_applied();
    a_second_apply_while_waiting_sends_nothing();
    a_lost_link_is_unsure_and_the_same_proposal_is_not_sent_again();
    a_late_ok_does_not_mark_a_newer_run_applied();
    if (failures == 0) std::printf("test_ui_mix_balance_engine: all passed\n");
    return failures == 0 ? 0 : 1;
}
