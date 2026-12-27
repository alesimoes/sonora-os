// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master Assistant window end to end on the fake engine (ADR-0318): the
// controller over a real insert chain and a scripted analyzer, from a mix file
// to Apply as one undo step on the Master; the refusal that leaves the Master
// as it was; the Bounce window's loudness rule read from the session; and the
// QML of the window and of the Bounce loudness block.
#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QSignalSpy>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>

#include "insert_controller.h"
#include "master_assistant_controller.h"
#include "register_types.h"
#include "sonora/api/fake_engine.h"
#include "sonora/ui_master_assistant/master_assistant_fakes.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
namespace um = sonora::ui_master;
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

std::string write_wav(const char* name, double seconds, int rate = 48000) {
    const fs::path p = fs::temp_directory_path() / (std::string("sonora-ma-qt-") + name);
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
    p.inputs = p.outputs = 2;
    for (const auto& k : keys) {
        api::PluginParam q;
        q.index = static_cast<uint32_t>(p.params.size());
        q.key = k;
        q.name = k;
        q.min = -100.0f;
        q.max = 100.0f;
        p.params.push_back(q);
    }
    return p;
}

struct Rig {
    ModelDocument doc{make_empty_session(2, 48000)};
    InsertController inserts{doc};
    std::unique_ptr<MasterAssistantController> c;
    analyze::MasterReport report = um::testing::matched_report();

    explicit Rig(bool with_console = true) {
        api::PluginCatalog cat;
        cat.plugins = api::testing::fake_catalog();
        cat.plugins.push_back(native("eq", {"bell1_on", "bell1_freq", "bell1_gain", "bell1_q", "output"}));
        cat.plugins.push_back(native("multiband", {"bands", "b1_threshold", "b1_ratio", "b2_ratio"}));
        cat.plugins.push_back(native("imager", {"low_xover", "width_low", "width_mid", "width_high"}));
        if (with_console)
            cat.plugins.push_back(native("mastering", {"gain", "ceiling", "target_lufs", "auto_level", "low_gain",
                                                         "high_gain", "sat_mix", "comp_ratio"}));
        inserts.set_catalog(cat);
        c = std::make_unique<MasterAssistantController>(
            inserts, [this](std::string&) -> std::unique_ptr<um::MasterRunner> {
                auto r = std::make_unique<um::testing::FakeRunner>();
                um::RunProgress step;
                step.known = true;
                step.evaluation = 7;
                step.budget = 300;
                r->steps.push_back(step);
                r->outcome = um::testing::report_outcome(report);
                return r;
            });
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
        c->open();
        c->chooseSource(QString::fromStdString(write_wav("mix.wav", 12.0)));
        wait_probe();
    }
    size_t master_inserts() const { return doc.snapshot().edit->master_inserts.size(); }
};

void the_window_walks_from_a_file_to_a_match() {
    Rig r;
    r.c->open();
    CHECK(r.state() == "no_source");
    r.c->chooseSource(QStringLiteral("/no/such/file.wav"));
    CHECK(r.wait_probe());
    CHECK(r.state() == "no_audio");  // a file that cannot be read is said so, not analysed
    r.c->chooseSource(QString::fromStdString(write_wav("mix.wav", 12.0)));
    CHECK(r.wait_probe());
    CHECK(r.state() == "empty");
    CHECK(r.c->view().value("sourceName").toString() == "sonora-ma-qt-mix.wav");  // verbatim
    r.c->analyse();
    CHECK(r.state() == "analysing");
    CHECK(r.run_to_end());
    CHECK(r.state() == "matched");
    CHECK(r.c->selectedStep() == 0 && !r.c->sections().isEmpty());
    CHECK(r.c->view().value("cards").toList().size() == 4);
}

void apply_is_one_undo_step_on_the_master_and_undo_restores_it() {
    Rig r;
    r.get_ready();
    r.c->analyse();
    CHECK(r.run_to_end());
    CHECK(r.master_inserts() == 0);
    r.c->apply();
    CHECK(r.state() == "applied");
    CHECK(r.master_inserts() == 4);  // eq, multiband, imager, console
    CHECK(r.c->view().value("appliedLabel").toString() == "Master Assistant: Sonora -12");
    std::string why;
    CHECK(r.doc.undo(why));
    CHECK(r.master_inserts() == 0);  // one Undo, the whole chain
}

void an_edit_is_what_apply_writes() {
    Rig r;
    r.get_ready();
    r.c->analyse();
    r.run_to_end();
    r.c->selectStep(0);
    CHECK(r.c->panelValues().contains("bell1_gain"));
    r.c->paramPosition("bell1_gain", 1.0);
    CHECK(r.state() == "edited");
    r.c->apply();
    CHECK(r.state() == "applied");
    const model::Insert& eq = r.doc.snapshot().edit->master_inserts[0];
    const model::InsertMix* mix = r.doc.snapshot().mix.find_insert(eq.id);
    CHECK(mix != nullptr);
    bool found = false;
    for (const auto& p : mix->params) found = found || (p.key == "bell1_gain" && p.value == 100.0f);
    CHECK(found);
}

void a_missing_plugin_refuses_the_whole_apply() {
    Rig r(false);  // no console in the catalog
    r.get_ready();
    r.c->analyse();
    r.run_to_end();
    r.c->apply();
    CHECK(r.master_inserts() == 0);  // nothing half applied
    CHECK(r.c->notice().contains("not installed"));
    CHECK(r.state() == "matched");
}

void stop_keeps_nothing() {
    Rig r;
    r.get_ready();
    r.c->analyse();
    r.c->stop();
    CHECK(r.run_to_end());
    CHECK(r.state() == "cancelled");
    CHECK(r.c->view().value("cards").toList().isEmpty());
}

void a_new_window_session_starts_empty() {
    Rig r;
    r.get_ready();
    r.c->analyse();
    r.run_to_end();
    r.c->open();
    CHECK(r.state() == "no_source");
    CHECK(r.c->notice().isEmpty() && r.c->sections().isEmpty());
}

void the_session_decides_who_owns_loudness() {
    Rig r;
    CHECK(!r.c->bounceLoudness(false, -12.0).value("owned").toBool());  // no chain: today's block
    r.get_ready();
    r.c->analyse();
    r.run_to_end();
    r.c->apply();
    QVariantMap v = r.c->bounceLoudness(false, -12.0);
    CHECK(v.value("owned").toBool() && !v.value("normaliseDefault").toBool());
    CHECK(v.value("line").toString() == "Loudness set by the master chain (target -12 LUFS, -2 dBTP).");
    v = r.c->bounceLoudness(true, -10.0);  // the chain landed at -12.1 LUFS
    CHECK(v.value("hasGain").toBool() && std::fabs(v.value("gainDb").toDouble() - 2.1) < 1e-6);
    CHECK(v.value("warn").toBool());
    CHECK(r.c->lastChainLufs() == -12.1);
    std::string why;
    CHECK(r.doc.undo(why));
    CHECK(!r.c->bounceLoudness(false, -12.0).value("owned").toBool());  // the chain is gone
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

void the_window_qml_shows_what_the_controller_says() {
    Rig r;
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/MasterAssistantWindow.qml")));
    QVariantMap props;
    props.insert("controller", QVariant::fromValue(static_cast<QObject*>(r.c.get())));
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(o != nullptr);
    if (o == nullptr) return;
    QMetaObject::invokeMethod(o, "show");
    QObject* status = find(o, "masterStatus");
    CHECK(status != nullptr);
    if (status) CHECK(status->property("text").toString().startsWith("Choose the mix to analyse"));
    CHECK(find(o, "masterCost_7") != nullptr);  // the cost panel is there before any analysis
    r.c->chooseSource(QString::fromStdString(write_wav("mix.wav", 12.0)));
    r.wait_probe();
    r.c->analyse();
    r.run_to_end();
    CHECK(find(o, "masterTile_3") != nullptr && find(o, "masterBand_26") != nullptr);
    CHECK(find(o, "masterCard_3") != nullptr);  // the console's card
    CHECK(find(o, "masterApply") != nullptr && find(o, "masterAbAfter") != nullptr);
    if (status) CHECK(status->property("text").toString() == "Matched: every measure within tolerance.");
    QObject* after = find(o, "masterAbAfter");
    if (after) CHECK(!after->property("available").toBool());  // no matched preview: off, never unmatched
    QObject* open_balance = find(o, "masterOpenMixBalance");
    CHECK(open_balance != nullptr);
    QSignalSpy wanted(o, SIGNAL(mixBalanceRequested()));
    CHECK(wanted.isValid());
    if (open_balance) QMetaObject::invokeMethod(open_balance, "clicked", Q_ARG(QVariant, QVariant()));
    CHECK(wanted.count() == 1);   // AiWindows opens Mix Balance on it
    // The window exists, so nothing says otherwise and the states that offer it can.
    CHECK(r.c->view().value("mixBalanceTip").toString().isEmpty());
    delete o;
}

// The Bounce LOUDNESS block over a stub owner: the rule's visible half.
QObject* bounce_block(QQmlEngine& engine, bool owned) {
    QQmlComponent comp(&engine);
    const QString line = QStringLiteral("Loudness set by the master chain (target -12 LUFS, -2 dBTP).");
    comp.setData(QString(R"(
import QtQuick
import Sonora
Item {
    id: o
    width: 420; height: 300
    property bool eachOn: false
    property bool normalise: %1
    property int targetLufs: -12
    property bool loudOverride: false
    property string loudNotice: ""
    property var loud: ({ owned: %2, chainTarget: -12, line: "%3", sumLine: "Chain -11.8 LUFS  +  override +1.8 dB  =  bounce -10.0 LUFS",
                          warn: true, warnLine: "Peaks may exceed" })
    readonly property bool loudOwned: loud.owned === true && !loudOverride
    function setOverride(on) { loudOverride = on; normalise = on }
    BounceLoudnessBlock { owner: o; width: 420 }
}
)").arg(owned ? QStringLiteral("false") : QStringLiteral("true"),
            owned ? QStringLiteral("true") : QStringLiteral("false"), line)
                     .toUtf8(), QUrl(QStringLiteral("qrc:/sonora/qml/BounceLoudnessStub.qml")));
    QObject* o = comp.create();
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    return o;
}

void the_bounce_block_follows_the_ownership_rule() {
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QObject* owned = bounce_block(engine, true);
    CHECK(owned != nullptr);
    if (owned == nullptr) return;
    CHECK(find(owned, "bounceNormalise")->property("available").toBool() == false);  // off and disabled
    CHECK(find(owned, "bounceLoudnessOwned")->property("visible").toBool());
    CHECK(find(owned, "bounceLoudnessOwned")->property("text").toString() ==
          "Loudness set by the master chain (target -12 LUFS, -2 dBTP).");
    CHECK(find(owned, "bounceOverride")->property("visible").toBool());
    CHECK(!find(owned, "bounceNormaliseHint")->property("visible").toBool());
    CHECK(!find(owned, "bounceLoudnessSum")->property("visible").toBool());
    QMetaObject::invokeMethod(owned, "setOverride", Q_ARG(QVariant, QVariant(true)));
    CHECK(find(owned, "bounceNormalise")->property("available").toBool());  // Override turns it on
    CHECK(find(owned, "bounceLoudnessSum")->property("visible").toBool());
    CHECK(find(owned, "bounceLoudnessPeak")->property("visible").toBool());
    CHECK(find(owned, "bounceRemoveOverride")->property("visible").toBool());
    QMetaObject::invokeMethod(owned, "setOverride", Q_ARG(QVariant, QVariant(false)));
    CHECK(!owned->property("normalise").toBool());  // Remove override: back to the owner state
    delete owned;

    QObject* plain = bounce_block(engine, false);  // no assistant chain: today's block
    CHECK(plain != nullptr);
    if (plain == nullptr) return;
    CHECK(find(plain, "bounceNormalise")->property("available").toBool());
    CHECK(!find(plain, "bounceOverride")->property("visible").toBool());
    CHECK(!find(plain, "bounceLoudnessOwned")->property("visible").toBool());
    CHECK(find(plain, "bounceNormaliseHint")->property("visible").toBool());
    delete plain;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    the_window_walks_from_a_file_to_a_match();
    apply_is_one_undo_step_on_the_master_and_undo_restores_it();
    an_edit_is_what_apply_writes();
    a_missing_plugin_refuses_the_whole_apply();
    stop_keeps_nothing();
    a_new_window_session_starts_empty();
    the_session_decides_who_owns_loudness();
    the_window_qml_shows_what_the_controller_says();
    the_bounce_block_follows_the_ownership_rule();
    if (failures == 0) std::printf("test_ui_master_assistant: all passed\n");
    return failures == 0 ? 0 : 1;
}
