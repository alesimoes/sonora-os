// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Guitar Rebuild window end to end on a fake analyser (ADR-0379): the
// controller over a real document and insert chain. Analyse to Apply, one
// mix.plan.apply carrying the proposal's members on the session revision it
// was measured on, "applied" only after the engine's Ok, Undo only while that
// step is the last one, and the refusals that send nothing: a take recording,
// a missing plugin, a session that moved on. And the window's own QML.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <cstdio>

#include "edit_controller.h"
#include "guitar_rebuild_controller.h"
#include "insert_controller.h"
#include "register_types.h"
#include "sonora/api/fake_engine.h"
#include "sonora/api/fake_guitar_rebuild.h"
#include "sonora/api/mix_assist.h"
#include "sonora/ui_guitar_rebuild/rebuild_fakes.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
namespace gr = sonora::ui_guitar_rebuild;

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
    p.name = "AS " + id;
    p.inputs = p.outputs = 2;
    for (const auto& k : keys) {
        api::PluginParam q;
        q.index = static_cast<uint32_t>(p.params.size());
        q.key = k;
        q.name = k;
        p.params.push_back(q);
    }
    return p;
}

ui_tone_match::ReferenceInfo reference() {
    ui_tone_match::ReferenceInfo r;
    r.path = "/refs/ref.wav";
    r.name = "ref.wav";
    r.ok = true;
    r.length_s = 40.0;
    r.sample_rate = 48000.0;
    r.block_energy.assign(400, 0.01);
    return r;
}

struct Rig {
    ModelDocument doc{make_empty_session(2, 48000)};
    InsertController inserts{doc};
    std::vector<std::pair<std::string, std::string>> sent;   // command, argument
    std::uint64_t next_seq = 40;
    bool recording = false;
    std::size_t depth = 0;   // what the history says, scripted
    int undos = 0;
    int strip = -1;
    std::unique_ptr<GuitarRebuildController> c;

    explicit Rig(bool with_imager = true) {
        api::PluginCatalog cat;
        cat.plugins = api::testing::fake_catalog();
        std::vector<std::string> eq = {"hpf_on", "hpf_freq", "lpf_on", "lpf_freq", "high_shelf_on", "high_shelf_freq",
                                       "high_shelf_gain", "high_shelf_q", "bell1_on", "bell1_freq", "bell1_gain",
                                       "bell1_q"};
        cat.plugins.push_back(native("eq", eq));
        cat.plugins.push_back(native("saturator", {"drive"}));
        if (with_imager) cat.plugins.push_back(native("imager", {"width_mid", "width_high"}));
        inserts.set_catalog(cat);
        model::AddBus ab;
        ab.bus = doc.reserve_id();
        ab.name = "Guitars";
        std::string why;
        CHECK(doc.submit(ab, why));
        strip = inserts.track_count();   // the first bus strip, before the Master

        GuitarRebuildController::Hooks h;
        h.send = [this](const std::string& cmd, const std::string& arg) {
            sent.push_back({cmd, arg});
            return ++next_seq;
        };
        h.recording = [this] { return recording; };
        h.undo_depth = [this] { return depth; };
        h.undo = [this](std::string&) { ++undos; return true; };
        h.probe = [](const std::string&) { return reference(); };
        h.probe_render = [](const std::string&, sonora::AudioInfo& out, std::string&) {
            out.channels = 2;
            out.sample_rate = 48000;
            out.frames = 1920000;
            out.floating = true;
            return true;
        };
        h.session_folder = [] { return std::string("/session"); };
        h.language = "en";
        c = std::make_unique<GuitarRebuildController>(
            inserts, h, [](std::string&) -> std::unique_ptr<gr::RebuildRunner> {
                auto r = std::make_unique<gr::FakeRebuildRunner>();
                gr::RunProgress p;
                p.step = 3;
                p.iteration = 4;
                p.has_residual = true;
                p.residual_db = 1.5;
                r->steps.push_back(p);
                r->outcome.kind = gr::RunOutcome::Kind::Proposal;
                r->outcome.proposal_json = api::encode_rebuild_proposal(api::testing::fake_rebuild_proposal());
                return r;
            });
    }

    QString state() const { return c->view().value("state").toString(); }
    QVariantMap en() const { return c->view().value("enabled").toMap(); }

    // Opens on the bus, loads the reference, confirms the region and runs the analysis to its result.
    void analysed() {
        c->open(strip);
        c->loadReference("/refs/ref.wav");
        c->useRegion();
        c->analyse();
        for (int i = 0; i < 100 && state() == "analysing"; ++i) c->pollNow();
    }
};

void analyse_shows_progress_then_the_proposal() {
    Rig r;
    r.c->open(r.strip);
    CHECK(r.state() == "idle_no_reference");
    CHECK(r.c->view().value("busIndex").toInt() == 0);   // opened from the bus: preselected
    r.c->loadReference("/refs/ref.wav");
    CHECK(r.state() == "idle_no_region");
    r.c->useRegion();
    CHECK(r.state() == "idle_ready" && r.en().value("analyse").toBool());
    r.c->analyse();
    CHECK(r.state() == "analysing" && r.en().value("stop").toBool());
    r.c->pollNow();   // the scripted progress: iteration 4, residual 1.5
    CHECK(r.c->view().value("status").toString() == "Analysing: iteration 4, residual 1.5 dB.");
    r.c->pollNow();
    CHECK(r.state() == "result_matched");
    CHECK(r.c->view().value("withinTolerance").toBool() && r.c->view().value("iterationsText").toString().startsWith("37"));
    CHECK(r.c->view().value("meters").toList().size() == 6);
    CHECK(r.c->view().value("layers").toList().size() == 2);
    CHECK(r.sent.empty());   // analysing sends nothing to the engine
}

void apply_sends_one_plan_and_waits_for_the_engine() {
    Rig r;
    r.analysed();
    const std::uint64_t revision = r.doc.snapshot().revision;
    r.c->apply();
    CHECK(r.sent.size() == 1 && r.sent[0].first == api::kCommandApplyMixPlan);
    api::MixPlanApply req;
    std::string why;
    CHECK(api::decode_mix_plan_apply(r.sent[0].second, req, why));
    CHECK(req.base_revision == revision);
    // The rendered track (track, source, region, output) and two layers: 2 x (bus, send, eq, saturator) and one
    // imager, and the guitar bus muted under the match. The bells are in the render, so no EQ goes on the bus.
    CHECK(req.members.size() == 14);
    CHECK(r.state() == "result_matched");   // not applied until the engine says Ok
    r.c->onApplyReply(999, true, "");      // another command's answer is not ours
    CHECK(r.state() == "result_matched");
    r.c->onApplyReply(41, true, "");
    CHECK(r.state() == "applied" && r.en().value("undo").toBool());
    r.c->apply();
    CHECK(r.sent.size() == 1);   // no second plan from the applied state
}

void undo_only_while_the_step_is_the_last() {
    Rig r;
    r.analysed();
    r.depth = 3;
    r.c->apply();
    r.c->onApplyReply(41, true, "");
    r.depth = 5;   // something else was edited after the step
    r.c->undo();
    CHECK(r.undos == 0 && r.state() == "undo_refused");
    CHECK(r.c->notice().startsWith("Undo is no longer this step"));

    Rig q;
    q.analysed();
    q.depth = 3;
    q.c->apply();
    q.c->onApplyReply(41, true, "");
    q.depth = 4;   // the step itself
    q.c->undo();
    CHECK(q.undos == 1 && q.state() == "result_matched");
}

void recording_stale_and_missing_plugin_refuse() {
    Rig r;
    r.analysed();
    r.recording = true;
    r.c->apply();
    CHECK(r.sent.empty() && r.state() == "refused_recording");
    CHECK(r.c->notice().startsWith("Stop the recording first"));   // held, not a status line
    r.recording = false;
    r.c->dismissNotice();
    r.c->analyse();
    for (int i = 0; i < 100 && r.state() == "analysing"; ++i) r.c->pollNow();
    CHECK(r.state() == "result_matched" && r.c->notice().isEmpty());

    r.c->apply();
    r.c->onApplyReply(41, false, api::kMixPlanStale);
    CHECK(r.state() == "stale" && !r.en().value("apply").toBool());
    CHECK(r.c->notice().startsWith("The session changed after the analysis"));

    Rig m(false);   // no AS Imager installed
    m.analysed();
    m.c->apply();
    CHECK(m.sent.empty() && m.state() == "apply_refused");
    CHECK(m.c->notice().contains("imager"));
}

void tolerance_goes_to_the_analyser_and_clears_a_result() {
    Rig r;
    r.c->open(r.strip);
    CHECK(r.c->view().value("toleranceDb").toDouble() == 1.5);
    r.c->setTolerance(3.0);
    CHECK(r.c->view().value("toleranceText").toString() == "3.00 dB");
    r.c->loadReference("/refs/ref.wav");
    r.c->useRegion();
    r.c->setTolerance(99.0);   // out of the contract's range: kept as it was
    CHECK(r.c->view().value("toleranceDb").toDouble() == 3.0);
    r.c->analyse();
    for (int i = 0; i < 100 && r.state() == "analysing"; ++i) r.c->pollNow();
    CHECK(r.c->view().value("hasResult").toBool());
    r.c->setTolerance(2.0);
    CHECK(!r.c->view().value("hasResult").toBool());
}

void a_new_window_starts_empty() {
    Rig r;
    r.analysed();
    r.c->open(r.strip);
    CHECK(r.state() == "idle_no_reference" && !r.c->view().value("hasResult").toBool());
    CHECK(r.c->notice().isEmpty());
}

void no_analyser_says_so() {
    Rig r;
    GuitarRebuildController none(r.inserts, {}, {});
    none.open(r.strip);
    none.loadReference("/nonexistent");   // the real reader on a worker thread
    while (none.probing()) none.pollNow();
    CHECK(none.view().value("state").toString() == "reference_invalid");
}

QObject* find_item(QQuickItem* it, const QString& name) {
    if (it->objectName() == name) return it;
    for (QQuickItem* c : it->childItems())
        if (QObject* hit = find_item(c, name)) return hit;
    return nullptr;
}

void the_qml_shows_what_the_controller_says() {
    Rig r;
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/GuitarRebuildWindow.qml")));
    QVariantMap props;
    props.insert("controller", QVariant::fromValue(static_cast<QObject*>(r.c.get())));
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(o != nullptr);
    if (o == nullptr) return;
    QMetaObject::invokeMethod(o, "show", Q_ARG(QVariant, QVariant(r.strip)));
    auto* root = qobject_cast<QQuickItem*>(o);
    QObject* status = find_item(root, "guitarStatus");
    CHECK(status && status->property("text").toString() == "Drop a reference audio file here, or choose a file.");
    QObject* apply = find_item(root, "guitarApply");
    CHECK(apply && !apply->property("available").toBool());
    r.analysed();
    CHECK(find_item(root, "guitarMeter_Presence") != nullptr && find_item(root, "guitarCurve") != nullptr);
    CHECK(apply && apply->property("available").toBool());
    delete o;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    analyse_shows_progress_then_the_proposal();
    apply_sends_one_plan_and_waits_for_the_engine();
    undo_only_while_the_step_is_the_last();
    recording_stale_and_missing_plugin_refuse();
    tolerance_goes_to_the_analyser_and_clears_a_result();
    a_new_window_starts_empty();
    no_analyser_says_so();
    the_qml_shows_what_the_controller_says();
    if (failures == 0) std::printf("test_ui_guitar_rebuild: all passed\n");
    return failures == 0 ? 0 : 1;
}
