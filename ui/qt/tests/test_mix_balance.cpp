// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Balance window end to end on the fake engine (ADR-0315): the
// controller over a real insert chain, a scripted track render and a scripted
// analyzer, from Analyse to Apply, with Apply undone in one step; the
// refusals that leave the strips as they were; and the window's own QML
// loading and showing what the controller says.
#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <cstdio>

#include "insert_controller.h"
#include "mix_balance_controller.h"
#include "register_types.h"
#include "sonora/api/fake_engine.h"
#include "sonora/ui_mix_balance/mix_balance_fakes.h"
#include "timeline_document.h"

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

api::PluginInfo native(const std::string& id, std::vector<std::string> keys) {
    api::PluginInfo p;
    p.format = api::PluginFormat::Lv2;
    p.id = "urn:sonora:native:" + id;
    p.name = "Sonora " + id;
    p.inputs = p.outputs = 1;
    for (const auto& k : keys) {
        api::PluginParam q;
        q.index = static_cast<uint32_t>(p.params.size());
        q.key = k;
        q.name = k;
        p.params.push_back(q);
    }
    return p;
}

analyze::ProposalStep eq_step(std::initializer_list<analyze::ProposalParam> params) {
    analyze::ProposalStep s;
    s.plugin_id = "eq";
    s.params = params;
    return s;
}

analyze::FeatureResidual green(const char* family, const char* value) {
    analyze::FeatureResidual r;
    r.family = family;
    r.value = value;
    r.distance = 0.1;
    r.tolerance = 2.0;
    r.verdict = analyze::Verdict::Green;
    return r;
}

struct Rig {
    ModelDocument doc{make_empty_session(2, 48000)};
    InsertController inserts{doc};
    std::shared_ptr<mb::RunOutcome> outcome = std::make_shared<mb::RunOutcome>();
    std::shared_ptr<mb::FakeTrackRenderer> renderer_state;
    bool render_fails = false;
    std::unique_ptr<MixBalanceController> c;

    explicit Rig(bool with_eq = true, bool with_render = true) {
        api::PluginCatalog cat;
        cat.plugins = api::testing::fake_catalog();
        if (with_eq)
            for (const char* id : {"eq", "eq-mono"})
                cat.plugins.push_back(native(id, {"bell1_freq", "bell1_gain", "bell1_q", "bell2_freq", "bell2_gain",
                                                  "bell2_q", "bell2_on", "hpf_on", "hpf_freq"}));
        inserts.set_catalog(cat);
        outcome->kind = mb::RunOutcome::Kind::Report;
        outcome->report = make_report();
        auto out = outcome;
        auto* fails = &render_fails;
        MixBalanceController::RenderFactory render;
        if (with_render)
            render = [fails](std::string&) -> std::unique_ptr<mb::TrackRenderer> {
                auto r = std::make_unique<mb::FakeTrackRenderer>();
                r->fail = *fails;
                return r;
            };
        c = std::make_unique<MixBalanceController>(
            inserts,
            [out](std::string&) -> std::unique_ptr<mb::MixRunner> {
                auto r = std::make_unique<mb::FakeMixRunner>();
                mb::RunProgress step;
                step.known = true;
                step.step = 7;
                r->steps.push_back(step);
                r->outcome = *out;
                return r;
            },
            render);
    }

    // A balanced result: a bus EQ cut and one track EQ, for the real first track.
    analyze::MixBalanceReport make_report() const {
        analyze::MixBalanceReport r;
        r.target = "rock";
        r.region_end_s = 10.0;
        r.proposal.bus.steps.push_back(
            eq_step({{"bell2_on", 1}, {"bell2_freq", 220}, {"bell2_gain", -3.0}, {"bell2_q", 1.4}}));
        analyze::TrackChain t;
        t.track_id = std::to_string(doc.snapshot().edit->tracks[0]->id);
        t.chain.steps.push_back(eq_step({{"hpf_on", 1}, {"hpf_freq", 30}, {"bell1_gain", -2.0}, {"bell1_freq", 2800}}));
        r.proposal.tracks.push_back(std::move(t));
        r.proposal.residuals = {green("band_balance", "bus"), green("loudness", "bus")};
        r.proposal.diff = {"Bus: EQ -3.0 dB @ 220 Hz Q 1.4 - less low-mid build-up"};
        return r;
    }

    // A window opens without a target: the operator picks one.
    void open() {
        c->open();
        CHECK(!c->view().value("enabled").toMap().value("analyse").toBool());
        c->setGenre("rock");
    }
    QString state() const { return c->view().value("state").toString(); }
    bool run_to_end() {
        for (int i = 0; i < 1000 && state() == "analysing"; ++i) c->pollNow();
        return state() != "analysing";
    }
    size_t track_inserts() const { return doc.snapshot().edit->tracks[0]->inserts.size(); }
    size_t master_inserts() const { return doc.snapshot().edit->master_inserts.size(); }
};

void the_window_walks_from_analyse_to_a_result() {
    Rig r;
    r.open();
    CHECK(r.state() == "ready");
    CHECK(r.c->view().value("tracks").toList().size() == 2);
    r.c->analyse();
    CHECK(r.state() == "analysing");
    CHECK(r.c->view().value("progressText").toString() == "Rendering tracks");
    CHECK(r.run_to_end());
    CHECK(r.state() == "balanced");
    CHECK(r.c->view().value("cards").toList().size() == 2);  // the bus first, then the track
    CHECK(r.c->view().value("cards").toList()[0].toMap().value("key").toString() == "bus");
    CHECK(!r.c->panelValues().isEmpty());  // every card's cells are readable at once
}

void apply_all_is_one_undo_step_and_undo_restores_every_strip() {
    Rig r;
    r.open();
    r.c->analyse();
    r.run_to_end();
    CHECK(r.track_inserts() == 0 && r.master_inserts() == 0);
    r.c->apply();
    CHECK(r.state() == "applied");
    CHECK(r.track_inserts() == 1 && r.master_inserts() == 1);
    CHECK(r.doc.snapshot().edit->tracks[0]->inserts[0].plugin.id.rfind("urn:sonora:native:eq", 0) == 0);
    std::string why;
    CHECK(r.doc.undo(why));
    CHECK(r.track_inserts() == 0 && r.master_inserts() == 0);  // one Undo, every strip
}

void a_scope_writes_only_its_strips() {
    Rig r;
    r.open();
    r.c->analyse();
    r.run_to_end();
    r.c->setApplyScope("tracks");
    r.c->apply();
    CHECK(r.track_inserts() == 1 && r.master_inserts() == 0);
}

void an_edit_is_held_at_its_limit_and_is_what_apply_writes() {
    Rig r;
    r.open();
    r.c->analyse();
    r.run_to_end();
    const QString key = QStringLiteral("bus#0:bell2_gain");
    CHECK(r.c->panelValues().contains(key));
    r.c->paramPosition(key, 1.0);  // the top of the cell is the bus limit, +3 dB
    CHECK(r.state() == "edited");
    CHECK(r.c->model().proposal().bus.steps[0].params[2].value == 3.0);
    r.c->setApplyScope("bus");
    r.c->apply();
    CHECK(r.master_inserts() == 1);
    const model::Insert& ins = r.doc.snapshot().edit->master_inserts[0];
    const model::InsertMix* mix = r.doc.snapshot().mix.find_insert(ins.id);
    CHECK(mix != nullptr);
    bool found = false;
    if (mix)
        for (const auto& p : mix->params) found = found || (p.key == "bell2_gain" && p.value == 3.0f);
    CHECK(found);
}

void too_few_slots_refuses_and_changes_nothing() {
    Rig r;
    std::string why;
    for (int s = 0; s < 10; ++s) CHECK(r.inserts.add(0, s, 0, why));  // every slot of the track taken
    r.open();
    r.c->analyse();
    r.run_to_end();
    CHECK(r.state() == "not_enough_slots");
    CHECK(!r.c->view().value("enabled").toMap().value("apply").toBool());
    const size_t before = r.track_inserts();
    r.c->apply();
    CHECK(r.track_inserts() == before && r.master_inserts() == 0);
    r.c->setApplyScope("bus");  // the bus fits: that scope can go
    CHECK(r.state() == "balanced");
}

void a_missing_plugin_refuses_the_whole_apply() {
    Rig r(false);  // no eq in the catalog
    r.open();
    r.c->analyse();
    r.run_to_end();
    r.c->apply();
    CHECK(r.track_inserts() == 0 && r.master_inserts() == 0);
    CHECK(r.c->notice().contains("not installed"));
    CHECK(r.state() != "applied");
}

void without_a_render_path_analyse_is_off_and_says_so() {
    Rig r(true, false);
    r.open();
    CHECK(r.state() == "no_render");
    CHECK(!r.c->view().value("enabled").toMap().value("analyse").toBool());
    r.c->analyse();
    CHECK(r.state() == "no_render");  // it did not start anything
    CHECK(r.c->view().value("status").toString().contains("not available"));
}

void a_failed_render_is_an_error_and_keeps_nothing() {
    Rig r;
    r.render_fails = true;
    r.open();
    r.c->analyse();
    CHECK(r.run_to_end());
    CHECK(r.state() == "error");
    CHECK(r.c->view().value("status").toString() == "Analysis failed: the render ran out of disk space");
    CHECK(r.c->view().value("cards").toList().isEmpty());
}

void stop_then_the_window_keeps_nothing() {
    Rig r;
    r.open();
    r.c->analyse();
    r.c->stop();
    CHECK(r.run_to_end());
    CHECK(r.state() == "cancelled");
    CHECK(r.c->view().value("cards").toList().isEmpty());
}

void a_new_session_of_the_window_starts_fresh() {
    Rig r;
    r.open();
    r.c->toggleLeader(r.c->view().value("tracks").toList()[0].toMap().value("id").toString());
    r.c->analyse();
    r.run_to_end();
    r.open();
    CHECK(r.state() == "ready");
    CHECK(r.c->notice().isEmpty() && r.c->panelValues().isEmpty());
    CHECK(r.c->model().leader().empty());
}

float fader(const Rig& r, int track) {
    const auto& snap = r.doc.snapshot();
    const model::TrackMix* m = snap.mix.find(snap.edit->tracks[size_t(track)]->id);
    return m ? m->gain_db : -999.0f;
}

void accepted_faders_move_and_go_back() {
    Rig r;
    const std::string a = std::to_string(r.doc.snapshot().edit->tracks[0]->id);
    const std::string b = std::to_string(r.doc.snapshot().edit->tracks[1]->id);
    r.outcome->report.proposal.levels = {{a, 3.0, "too quiet around 80 Hz against the reference"},
                                         {b, -2.0, "too loud around 400 Hz against the reference"}};
    const float a0 = fader(r, 0), b0 = fader(r, 1);
    r.open();
    r.c->analyse();
    r.run_to_end();
    CHECK(r.c->view().value("levels").toList().size() == 2);
    r.c->acceptLevel(QString::fromStdString(b), false);
    r.c->setApplyScope("levels");
    r.c->apply();
    CHECK(r.state() == "applied");
    CHECK(fader(r, 0) == a0 + 3.0f && fader(r, 1) == b0);  // the one accepted
    CHECK(r.track_inserts() == 0 && r.master_inserts() == 0);
    CHECK(!r.c->view().value("insertsApplied").toBool());
    CHECK(r.c->view().value("canRestoreFaders").toBool());
    r.c->restoreFaders();
    CHECK(fader(r, 0) == a0 && !r.c->view().value("canRestoreFaders").toBool());
    CHECK(r.c->notice().contains("back where they were"));
}

// Visual children, so Repeater delegates and Flickable contents are reached.
QObject* find_item(QQuickItem* it, const QString& name) {
    if (it->objectName() == name) return it;
    for (QQuickItem* c : it->childItems())
        if (QObject* hit = find_item(c, name)) return hit;
    return nullptr;
}
QObject* find(QObject* root, const char* name) {
    auto* item = qobject_cast<QQuickItem*>(root);
    return item ? find_item(item, QString::fromLatin1(name)) : nullptr;
}

void the_qml_shows_what_the_controller_says() {
    Rig r;
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/MixBalanceWindow.qml")));
    QVariantMap props;
    props.insert("controller", QVariant::fromValue(static_cast<QObject*>(r.c.get())));
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(o != nullptr);
    if (o == nullptr) return;
    QMetaObject::invokeMethod(o, "show");
    QObject* status = find(o, "mixStatus");
    CHECK(status != nullptr);
    if (status) CHECK(status->property("text").toString() == "Choose a reference file, or pick a genre.");
    r.c->setGenre("rock");
    if (status) CHECK(status->property("text").toString() == "Ready. Analysis runs offline; no network.");
    CHECK(find(o, "mixProvisional") != nullptr && find(o, "mixAnalyse") != nullptr);
    r.c->analyse();
    r.run_to_end();
    CHECK(find(o, "mixCard_bus") != nullptr);
    CHECK(find(o, "mixBand_150-400 Hz") != nullptr && find(o, "mixMetric_Loudness") != nullptr);
    CHECK(find(o, "mixLimit_Bus EQ 3 dB") != nullptr);
    CHECK(find(o, "mixApply") != nullptr);
    if (status) CHECK(status->property("text").toString() == "Balanced: every band and metric within tolerance.");
    delete o;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    the_window_walks_from_analyse_to_a_result();
    apply_all_is_one_undo_step_and_undo_restores_every_strip();
    a_scope_writes_only_its_strips();
    an_edit_is_held_at_its_limit_and_is_what_apply_writes();
    too_few_slots_refuses_and_changes_nothing();
    a_missing_plugin_refuses_the_whole_apply();
    without_a_render_path_analyse_is_off_and_says_so();
    a_failed_render_is_an_error_and_keeps_nothing();
    stop_then_the_window_keeps_nothing();
    a_new_session_of_the_window_starts_fresh();
    accepted_faders_move_and_go_back();
    the_qml_shows_what_the_controller_says();
    if (failures == 0) std::printf("test_ui_mix_balance: all passed\n");
    return failures == 0 ? 0 : 1;
}
