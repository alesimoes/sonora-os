// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match window end to end on the fake engine (ADR-0309): the
// controller over a real insert chain and a scripted analyzer, from a
// reference file to Apply, with Apply undone in one step; the refusals that
// leave the strip as it was; and the window's own QML loading and showing
// what the controller says.
#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>

#include "insert_controller.h"
#include "register_types.h"
#include "sonora/api/fake_engine.h"
#include "sonora/ui_tone_match/tone_match_fakes.h"
#include "timeline_document.h"
#include "tone_match_controller.h"

using namespace sonora;
using namespace sonora::ui;
namespace tmn = sonora::ui_tone_match;
namespace fs = std::filesystem;

namespace {

int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

// A mono 16-bit WAV of a quiet tone, `seconds` long.
std::string write_wav(const char* name, double seconds, int rate = 48000) {
    const fs::path p = fs::temp_directory_path() / (std::string("sonora-tm-qt-") + name);
    const uint32_t frames = static_cast<uint32_t>(seconds * rate);
    std::ofstream f(p, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    f.write("RIFF", 4);
    u32(36 + frames * 2);
    f.write("WAVEfmt ", 8);
    u32(16);
    u16(1);
    u16(1);
    u32(rate);
    u32(rate * 2);
    u16(2);
    u16(16);
    f.write("data", 4);
    u32(frames * 2);
    for (uint32_t i = 0; i < frames; ++i) u16(static_cast<uint16_t>(int16_t(8000.0 * std::sin(i * 0.05))));
    return p.string();
}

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

struct Rig {
    ModelDocument doc{make_empty_session(2, 48000)};
    InsertController inserts{doc};
    std::shared_ptr<tmn::RunOutcome> outcome = std::make_shared<tmn::RunOutcome>();
    std::unique_ptr<ToneMatchController> c;

    explicit Rig(bool with_saturator = true) {
        api::PluginCatalog cat;
        cat.plugins = api::testing::fake_catalog();
        cat.plugins.push_back(native("eq", {"bell1_freq", "bell1_gain", "bell2_freq", "bell2_gain"}));
        if (with_saturator) cat.plugins.push_back(native("saturator", {"drive", "shape", "mode", "focus", "tone"}));
        cat.plugins.push_back(native("amp", {"input"}));
        cat.plugins.push_back(native("cab", {}));
        inserts.set_catalog(cat);
        auto out = outcome;
        c = std::make_unique<ToneMatchController>(
            inserts, [out](std::string&) -> std::unique_ptr<tmn::ToneMatchRunner> {
                auto r = std::make_unique<tmn::FakeToneMatchRunner>();
                tmn::RunProgress step;
                step.known = true;
                step.evaluation = 7;
                step.budget = 400;
                r->steps.push_back(step);
                r->outcome = *out;
                return r;
            });
        outcome->kind = tmn::RunOutcome::Kind::Report;
        outcome->report = tmn::make_report(tmn::guitar_residuals(0.5), false);
    }

    QString state() const { return c->view().value("state").toString(); }
    bool wait_probe() {
        for (int i = 0; i < 20'000'000 && c->probing(); ++i) {
            c->pollNow();
            std::this_thread::yield();
        }
        return !c->probing();
    }
    bool run_to_end() {
        for (int i = 0; i < 1000 && state() == "analysing"; ++i) c->pollNow();
        return state() != "analysing";
    }
    void get_ready() {
        c->open(0);
        c->loadReference(QString::fromStdString(write_wav("ref.wav", 8.0)));
        wait_probe();
        c->useRegion();
        c->chooseDi(QString::fromStdString(write_wav("di.wav", 6.0)));
    }
    size_t inserts_on_track() const { return doc.snapshot().edit->tracks[0]->inserts.size(); }
};

void the_window_walks_from_a_file_to_a_match() {
    Rig r;
    r.c->open(0);
    CHECK(r.state() == "empty");
    r.c->loadReference(QString::fromStdString(write_wav("ref.wav", 8.0)));
    CHECK(r.wait_probe());
    CHECK(r.state() == "no_region");
    CHECK(r.c->minPeaks().size() == 1024);
    CHECK(r.c->view().value("referenceName").toString() == "sonora-tm-qt-ref.wav");  // verbatim
    r.c->useRegion();
    CHECK(r.state() == "no_di");
    r.c->chooseDi(QStringLiteral("/no/such/file.wav"));
    CHECK(!r.c->notice().isEmpty());  // held, and the state did not move
    CHECK(r.state() == "no_di");
    r.c->chooseDi(QString::fromStdString(write_wav("di.wav", 6.0)));
    CHECK(r.state() == "ready");
    r.c->match();
    CHECK(r.state() == "analysing");
    CHECK(r.run_to_end());
    CHECK(r.state() == "no_captures");
}

void apply_is_one_undo_step_and_undo_restores_the_strip() {
    Rig r;
    r.get_ready();
    r.c->match();
    CHECK(r.run_to_end());
    CHECK(r.c->selectedStep() == 0);  // the first real step's cells show
    CHECK(r.c->sections().size() == 2);  // the pre-EQ's two bells
    CHECK(r.inserts_on_track() == 0);
    r.c->apply();
    CHECK(r.state() == "applied");
    CHECK(r.inserts_on_track() == 3);  // eq, saturator, eq: no amp without captures
    const auto first = r.doc.snapshot().edit->tracks[0]->inserts[0];
    CHECK(first.plugin.id == "urn:sonora:native:eq" && first.slot == 0);
    std::string why;
    CHECK(r.doc.undo(why));
    CHECK(r.inserts_on_track() == 0);  // one Undo, whole chain
}

void an_edit_is_what_apply_writes() {
    Rig r;
    r.get_ready();
    r.c->match();
    r.run_to_end();
    r.c->selectStep(1);
    CHECK(r.c->panelValues().contains("drive"));
    r.c->paramPosition("drive", 1.0);
    CHECK(r.state() == "edited");
    r.c->apply();
    CHECK(r.state() == "applied");
    const model::Insert& sat = r.doc.snapshot().edit->tracks[0]->inserts[1];
    const model::InsertMix* mix = r.doc.snapshot().mix.find_insert(sat.id);
    CHECK(mix != nullptr);
    bool found = false;
    for (const auto& p : mix->params) found = found || (p.key == "drive" && p.value == 36.0f);
    CHECK(found);
}

void too_few_slots_refuses_and_changes_nothing() {
    Rig r;
    std::string why;
    for (int s = 0; s < 8; ++s) CHECK(r.inserts.add(0, s, 0, why));  // eight slots taken
    r.get_ready();
    r.c->match();
    r.run_to_end();
    CHECK(r.state() == "not_enough_slots");
    CHECK(!r.c->view().value("enabled").toMap().value("apply").toBool());
    const size_t before = r.inserts_on_track();
    r.c->apply();
    CHECK(r.inserts_on_track() == before);
}

void a_missing_plugin_refuses_the_whole_apply() {
    Rig r(false);  // no saturator in the catalog
    r.get_ready();
    r.c->match();
    r.run_to_end();
    r.c->apply();
    CHECK(r.inserts_on_track() == 0);  // nothing half applied
    CHECK(r.c->notice().contains("not installed"));
    CHECK(r.state() != "applied");
}

// The "?" text is where the operator learns the neural flow and what it
// needs on this machine: the modes, where a kept model goes, the trainer's
// setup step and the variable that points Sonora at it.
void the_help_explains_the_neural_fit() {
    Rig r;
    const QString help = r.c->helpText();
    for (const char* said : {"Paired capture", "Isolated stem", "Mix", "Match", "assets/tonematch",
                             "tools/train.sh setup", "SONORA_TRAIN_SH", "Native chain instead"})
        CHECK(help.contains(QLatin1String(said)));
}

void stop_then_the_window_keeps_nothing() {
    Rig r;
    r.get_ready();
    r.outcome->kind = tmn::RunOutcome::Kind::Cancelled;
    r.c->match();
    r.c->stop();
    CHECK(r.run_to_end());
    CHECK(r.state() == "cancelled");
    CHECK(r.c->view().value("cards").toList().isEmpty());
}

void a_new_session_of_the_window_starts_empty() {
    Rig r;
    r.get_ready();
    r.c->match();
    r.run_to_end();
    r.c->open(0);
    CHECK(r.state() == "empty");
    CHECK(r.c->notice().isEmpty() && r.c->sections().isEmpty());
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
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/ToneMatchWindow.qml")));
    QVariantMap props;
    props.insert("controller", QVariant::fromValue(static_cast<QObject*>(r.c.get())));
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(o != nullptr);
    if (o == nullptr) return;
    QMetaObject::invokeMethod(o, "show", Q_ARG(QVariant, QVariant(0)));
    CHECK(r.c->track() == 0);  // show() ran: the window opened on track 1
    QObject* status = find(o, "toneStatus");
    CHECK(status != nullptr);
    if (status) CHECK(status->property("text").toString() == "Drop a reference audio file here, or choose a file.");
    r.get_ready();
    r.c->match();
    r.run_to_end();
    CHECK(find(o, "toneMeter_Distortion") != nullptr);
    CHECK(find(o, "toneChip_Spectrum") != nullptr);
    CHECK(find(o, "chainCard_ghost") != nullptr);  // no captures: the ghost amp
    CHECK(find(o, "toneApply") != nullptr && find(o, "toneMatch") != nullptr);
    if (status) CHECK(status->property("text").toString().startsWith("no captures installed"));
    delete o;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    the_window_walks_from_a_file_to_a_match();
    apply_is_one_undo_step_and_undo_restores_the_strip();
    an_edit_is_what_apply_writes();
    too_few_slots_refuses_and_changes_nothing();
    a_missing_plugin_refuses_the_whole_apply();
    the_help_explains_the_neural_fit();
    stop_then_the_window_keeps_nothing();
    a_new_session_of_the_window_starts_empty();
    the_qml_shows_what_the_controller_says();
    if (failures == 0) std::printf("test_ui_tone_match: all passed\n");
    return failures == 0 ? 0 : 1;
}
