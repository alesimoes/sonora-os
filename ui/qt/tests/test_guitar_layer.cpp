// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS Guitar Layer window end to end on a fake analyser (ADR-0381): the
// controller over a real document. Analyze, mute a note, Render, one
// mix.plan.apply placing the layer's track and bus on the current revision,
// "placed" only after the engine's Ok, Undo only while that step is the last
// one; a refused apply and a recording take send nothing placed; a sidecar
// reopens the review; and the window's own QML loads and follows.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <cstdio>
#include <map>

#include "guitar_layer_controller.h"
#include "insert_controller.h"
#include "register_types.h"
#include "sonora/api/fake_engine.h"
#include "sonora/api/fake_guitar_layer.h"
#include "sonora/api/mix_assist.h"
#include "sonora/ui_guitar_layer/layer_apply.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
namespace gl = sonora::ui_guitar_layer;

namespace {

int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

gl::LayerOutcome doc(const api::LayerAnalysis& a) {
    gl::LayerOutcome o;
    o.kind = gl::LayerOutcome::Kind::Document;
    o.document_json = api::encode_layer_analysis(a);
    return o;
}

struct Rig {
    ModelDocument document{make_empty_session(2, 48000)};
    InsertController inserts{document};
    std::vector<std::pair<std::string, std::string>> sent;
    std::uint64_t next_seq = 70;
    bool recording = false;
    std::size_t depth = 0;
    int undos = 0;
    int strip = -1;
    std::string sidecar;   // what read_text finds; empty: none
    std::map<std::string, std::string> files;   // by path, when set: a session folder
    int runs = 0;          // the first run analyses, the later ones render
    gl::FakeLayerRunner* runner = nullptr;
    std::unique_ptr<GuitarLayerController> c;

    Rig() {
        model::AddBus ab;
        ab.bus = document.reserve_id();
        ab.name = "Gtr Bus";
        std::string why;
        CHECK(document.submit(ab, why));
        strip = inserts.track_count();   // the first bus strip
        GuitarLayerController::Hooks h;
        h.send = [this](const std::string& cmd, const std::string& arg) {
            sent.push_back({cmd, arg});
            return ++next_seq;
        };
        h.recording = [this] { return recording; };
        h.undo_depth = [this] { return depth; };
        h.undo = [this](std::string&) { ++undos; return true; };
        h.probe_render = [](const std::string&, sonora::AudioInfo& out, std::string&) {
            out.channels = 1;
            out.sample_rate = 48000;
            out.frames = 96000;
            out.floating = true;
            out.time_reference = 48000;
            return true;
        };
        h.read_text = [this](const std::string& p, std::string& out) {
            if (!files.empty()) {
                const auto it = files.find(p);
                if (it == files.end()) return false;
                out = it->second;
                return true;
            }
            out = sidecar;
            return !sidecar.empty();
        };
        h.session_folder = [] { return std::string("/session"); };
        c = std::make_unique<GuitarLayerController>(inserts, h, [this](std::string&) {
            auto r = std::make_unique<gl::FakeLayerRunner>();
            r->outcomes.push_back(runs++ == 0 ? doc(api::testing::fake_layer_analysis())
                                              : doc(api::testing::fake_rendered_layer()));
            runner = r.get();
            return std::unique_ptr<gl::LayerRunner>(std::move(r));
        });
    }

    QString state() const { return c->view().value("state").toString(); }
    void run() {
        for (int i = 0; i < 10 && c->view().value("canStop").toBool(); ++i) c->pollNow();
    }
    void analysed() {
        c->open(strip);
        c->analyze();
        run();
    }
};

void analyze_mute_render_place() {
    Rig r;
    r.analysed();
    CHECK(r.state() == "reviewed");
    CHECK(r.c->notes().size() == 6);
    r.c->select(0, false);
    r.c->toggleMute();
    CHECK(r.c->notes()[0].toMap().value("muted").toBool());
    r.depth = 3;
    r.c->render();
    CHECK(r.runner != nullptr);
    if (r.runner) {
        api::LayerAnalysis asked;
        std::string why;
        CHECK(api::decode_layer_analysis(r.runner->last_render.document_json, asked, why));
        CHECK(asked.notes[0].muted);   // the edit went to the render
    }
    r.run();
    CHECK(r.state() == "placing");
    CHECK(r.sent.size() == 1 && r.sent[0].first == api::kCommandApplyMixPlan);
    api::MixPlanApply a;
    std::string why;
    CHECK(api::decode_mix_plan_apply(r.sent[0].second, a, why));
    CHECK(a.members.size() == 5);   // track, source, region, bus, track into bus
    CHECK(a.base_revision == r.inserts.snapshot().revision);
    CHECK(!r.c->view().value("canUndo").toBool());
    r.c->onApplyReply(r.next_seq, true, "");
    CHECK(r.state() == "rendered");
    CHECK(r.c->view().value("canUndo").toBool());
    r.depth = 4;
    r.c->undo();
    CHECK(r.undos == 1);
    CHECK(r.state() == "reviewed");
}

void undo_only_while_last_and_refusals() {
    Rig r;
    r.analysed();
    r.depth = 1;
    r.c->render();
    r.run();
    r.c->onApplyReply(r.next_seq, true, "");
    r.depth = 3;   // another edit came after the layer
    r.c->undo();
    CHECK(r.undos == 0);
    CHECK(!r.c->view().value("notice").toString().isEmpty());

    Rig s;
    s.analysed();
    s.c->render();
    s.run();
    s.c->onApplyReply(s.next_seq, false, api::kMixPlanStale);
    CHECK(s.state() == "reviewed");
    CHECK(s.c->view().value("notice").toString().contains("not placed"));

    Rig t;
    t.analysed();
    t.recording = true;
    t.c->render();
    CHECK(t.sent.empty() && t.state() == "reviewed");
    CHECK(t.c->view().value("notice").toString().contains("recording"));
}

void a_sidecar_reopens_the_review() {
    Rig r;
    r.sidecar = api::encode_layer_analysis(api::testing::fake_rendered_layer());
    r.c->open(r.strip);
    CHECK(r.state() == "rendered");
    CHECK(r.c->notes().size() == 6);
    CHECK(r.c->view().value("canRender").toBool());
    Rig fresh;
    fresh.c->open(fresh.strip);
    CHECK(fresh.state() == "empty" && fresh.c->notes().isEmpty());
}

// A mute made before a re-render lives only in the "Layer 2" sidecar.
void a_mute_survives_a_rerender_and_reopen() {
    Rig r;
    api::LayerAnalysis first = api::testing::fake_rendered_layer();
    for (api::LayerNote& n : first.notes) n.muted = false;
    api::LayerAnalysis second = first;
    second.notes[2].muted = true;
    r.files["/session/Audio Files/Gtr Bus Layer.guitarlayer.json"] = api::encode_layer_analysis(first);
    r.files["/session/Audio Files/Gtr Bus Layer 2.guitarlayer.json"] = api::encode_layer_analysis(second);
    r.c->open(r.strip);
    CHECK(r.state() == "rendered");
    CHECK(r.c->notes().size() == 6);
    CHECK(r.c->notes()[2].toMap().value("muted").toBool());
}

QObject* find_item(QQuickItem* it, const QString& name) {
    if (it->objectName() == name) return it;
    for (QQuickItem* c : it->childItems())
        if (QObject* hit = find_item(c, name)) return hit;
    return nullptr;
}

void the_qml_follows_the_controller() {
    Rig r;
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/GuitarLayerWindow.qml")));
    QVariantMap props;
    props.insert("controller", QVariant::fromValue(static_cast<QObject*>(r.c.get())));
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(o != nullptr);
    if (o == nullptr) return;
    QMetaObject::invokeMethod(o, "show", Q_ARG(QVariant, QVariant(r.strip)));
    auto* root = qobject_cast<QQuickItem*>(o);
    QObject* render = find_item(root, "guitarLayerRender");
    CHECK(render && !render->property("available").toBool());
    r.c->analyze();
    r.run();
    CHECK(render && render->property("available").toBool());
    CHECK(find_item(root, "guitarLayerKnob_level") != nullptr);
    CHECK(find_item(root, "guitarLayerAudition") == nullptr);   // no preview player: no dead button
    QObject* status = find_item(root, "guitarLayerStatus");
    CHECK(status && status->property("text").toString() == "6 notes, 5 sounding, 1 muted");
    delete o;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    analyze_mute_render_place();
    a_mute_survives_a_rerender_and_reopen();
    undo_only_while_last_and_refusals();
    a_sidecar_reopens_the_review();
    the_qml_follows_the_controller();
    if (failures == 0) std::printf("test_ui_guitar_layer: all passed\n");
    return failures == 0 ? 0 : 1;
}
