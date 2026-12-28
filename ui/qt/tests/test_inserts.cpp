// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window's insert slots (ADR-0012 checklist 6) on FakeEngine, wired
// as main() wires them: ControlAdapter, ReplicaDocument, SessionModel,
// ShellModel's tick and its plugin sinks, InsertModel. Every check goes
// through the engine's answer, never a stand-in that agrees with the UI:
//
//   - the catalog arrives, and the chooser groups, searches and refuses;
//   - add, move, copy (state flushed first), bypass, active, remove;
//   - undo and redo follow owner decision O1's default: structure is an
//     undo step, bypass and values are not;
//   - a fault shows on its slot with the engine's words, and clears;
//   - a parameter drag sends PluginParameterChange, its end one
//     SetInsertParams; value text and positions from the catalog;
//   - the chain's latency and the session's compensation from the block;
//   - File > Save sends FlushPluginState and writes only after its reply;
//   - the QML: slots on the strips, the chooser with typing that does not
//     reach the key map, Escape, a drag between strips, the panel.
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include "control_adapter.h"
#include "insert_controller.h"
#include "insert_model.h"
#include "mix_model.h"
#include "key_router.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "sonora/model/session_file.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

const std::string kSha(64, 'a');

// Catalog indices in fake_catalog().
constexpr int kGain = 0, kLimiter = 1, kComp = 2, kRefused = 3, kEq = 4;

struct Rig {
    api::testing::FakeEngine fake{config()};
    ControlAdapter engine{fake};
    ReplicaDocument doc{[this](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(4, 48000)};
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     }};
    ShellModel shell{engine, router};
    InsertModel inserts{doc, session};
    MixModel mixer{session, MixModel::GainSender(), []() { return 0u; }, true};
    std::vector<std::string> refused;
    std::vector<std::string> notices;
    QTemporaryDir dir;

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = 4;
        return c;
    }

    Rig() {
        session.setSessionsDir(dir.path());
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        doc.on_refused = [this](const std::string& why) { refused.push_back(why); };
        QObject::connect(&session, &SessionModel::refused,
                         [this](const QString& why) { refused.push_back(why.toStdString()); });
        QObject::connect(&session, &SessionModel::notice,
                         [this](const QString& n) { notices.push_back(n.toStdString()); });
        inserts.controller().set_param_sender(
            [this](model::Id insert, const std::string& key, float value) {
                engine.send_plugin_parameter(insert, key, value);
            });
        ShellModel::PluginSinks sinks;
        sinks.catalog = [this](const api::PluginCatalog& c) { inserts.onCatalog(c); };
        sinks.fault = [this](uint64_t insert, const std::string& text) { inserts.onFault(insert, text); };
        sinks.frame = [this](const EngineFrame& f, bool alive) { inserts.onFrame(f, alive); };
        sinks.telemetry = [this](const api::PluginTelemetry& t) { inserts.onTelemetry(t); };
        shell.setPluginSinks(std::move(sinks));
        session.installCommands(router.local());
        router.prepare({});
    }

    bool connect() {
        std::string error;
        if (!engine.connect(error)) {
            std::fprintf(stderr, "connect: %s\n", error.c_str());
            return false;
        }
        settle();
        return doc.synced();
    }
    // Enough ticks for a request, its reply and its update, and one state
    // frame (a quarter of the ticks) after them.
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    InsertController& ctl() { return inserts.controller(); }
    SlotView slot(int t, int s) { return ctl().slot(t, s); }
    const model::InsertMix* values(model::Id id) { return doc.snapshot().mix.find_insert(id); }
};

int catalog_and_chooser() {
    Rig r;
    CHECK(r.connect());
    CHECK(r.ctl().has_catalog());
    CHECK(r.ctl().plugins().size() == 7);
    const auto cats = r.ctl().categories(0, true);
    CHECK(std::find(cats.begin(), cats.end(), "Dynamics") != cats.end());
    CHECK(std::find(cats.begin(), cats.end(), "Utility/Analysis") != cats.end());
    CHECK(std::find(cats.begin(), cats.end(), "Fx") == cats.end());
    // Search over name and vendor, any case; a group narrows it. Track 0 is
    // mono: the stereo limiter is not offered unless every format is.
    auto found = r.ctl().browse("", "COMP", 0, false);
    CHECK(found.size() == 1 && found[0] == kComp);
    found = r.ctl().browse("Dynamics", "", 0, false);
    CHECK(found.size() == 1 && found[0] == kComp);
    found = r.ctl().browse("Dynamics", "", 0, true);
    CHECK(found.size() == 2);
    CHECK(r.ctl().browse("", "sonora", 0, true).size() == 7);
    // Shown with the reason under "Show all formats".
    CHECK(r.ctl().refusal(kLimiter, 0).find("stereo") != std::string::npos);
    CHECK(r.ctl().refusal(kRefused, 0).find("instance-access") != std::string::npos);
    CHECK(r.ctl().refusal(kGain, 0).empty());
    r.inserts.openBrowser(0, 0);
    CHECK(r.inserts.browse(QString(), QString()).size() == 5);
    r.inserts.setShowAllFormats(true);
    const QVariantList rows = r.inserts.browse(QString(), QString());
    CHECK(rows.size() == 7);
    // Reopening starts with the filter on again.
    r.inserts.closeBrowser();
    r.inserts.openBrowser(0, 0);
    CHECK(!r.inserts.showAllFormats());
    r.inserts.closeBrowser();
    // ADR-0017 Y2: the fake's compressor is a Windows build through
    // yabridge, and says so; the others are native and say nothing.
    for (const QVariant& row : rows) {
        const QVariantMap m = row.toMap();
        const bool comp = m[QStringLiteral("name")].toString() == QStringLiteral("Fake Compressor");
        CHECK(m[QStringLiteral("host")].toString() == (comp ? QStringLiteral("Windows (Wine)") : QString()));
    }
    std::printf("  catalog and chooser: ok\n");
    return 0;
}

// ADR-0249: the chooser lists what fits the track, grouped by kind, and the
// refusal is the negation of the same rule.
int chooser_fits_and_groups() {
    Rig r;
    CHECK(r.connect());
    const auto in_order = [&](int t, bool all) { return r.ctl().browse("", "", t, all); };
    // Mono track 0: the five usable mono plugins, not the stereo limiter or
    // the one the scan refused.
    const std::vector<int> mono = in_order(0, false);
    CHECK(mono.size() == 5);
    for (const int i : mono) CHECK(r.ctl().refusal(i, 0).empty());
    CHECK(std::find(mono.begin(), mono.end(), kLimiter) == mono.end());
    CHECK(std::find(mono.begin(), mono.end(), kRefused) == mono.end());
    // Group order, then name: Dynamics (comp), EQ, Reverb, Utility (gain),
    // and the cabinet, whose class "Amp" the table does not know: Other.
    const auto& cat = r.ctl().plugins();
    std::vector<std::string> names;
    for (const int i : mono) names.push_back(cat[static_cast<std::size_t>(i)].name);
    CHECK((names == std::vector<std::string>{"Fake Compressor", "Fake EQ", "Fake Reverb",
                                              "Fake Gain", "Fake Cabinet"}));
    const auto groups = r.ctl().categories(0, false);
    CHECK((groups == std::vector<std::string>{"Dynamics", "EQ", "Reverb",
                                               "Utility/Analysis", "Other"}));
    // Every format: the rest come too, each still refused with its reason.
    const std::vector<int> all = in_order(0, true);
    CHECK(all.size() == 7);
    CHECK(!r.ctl().refusal(kLimiter, 0).empty() && !r.ctl().refusal(kRefused, 0).empty());
    // The search also reads the group heading and the declared categories:
    // "dynamics" finds the compressor (and the limiter, hidden on mono), and
    // "utility" the gain, whose name says neither.
    const auto names_of = [&](const std::vector<int>& v) {
        std::vector<std::string> out;
        for (const int i : v) out.push_back(cat[static_cast<std::size_t>(i)].name);
        return out;
    };
    CHECK((names_of(r.ctl().browse("", "dynamics", 0, false)) == std::vector<std::string>{"Fake Compressor"}));
    CHECK(r.ctl().browse("", "dynamics", 0, true).size() == 2);
    CHECK((r.ctl().hidden("", "dynamics", 0) == std::vector<int>{kLimiter}));
    CHECK((names_of(r.ctl().browse("", "UTILITY", 0, false)) == std::vector<std::string>{"Fake Gain"}));
    // Nothing is hidden by a search that matches only what fits.
    CHECK(r.ctl().hidden("", "gain", 0).empty());
    // A stereo track, where the fake has one, lists only the stereo plugin.
    for (int t = 0; t < r.ctl().strip_count(); ++t) {
        if (!r.ctl().refusal(kLimiter, t).empty()) continue;
        const std::vector<int> st = in_order(t, false);
        CHECK(st.size() == 1 && st[0] == kLimiter);
    }
    // No track known: nothing fits, nothing is invented.
    CHECK(in_order(-1, false).empty());
    std::printf("  chooser fits and groups: ok\n");
    return 0;
}

int add_bypass_undo() {
    Rig r;
    CHECK(r.connect());
    // Click on an empty slot: the chooser, on that slot.
    r.inserts.slotClicked(0, 0, 0);
    CHECK(r.inserts.browserOpen() && r.inserts.browserTrack() == 0);
    // A plugin that does not fit is refused with its reason; nothing changes.
    CHECK(!r.inserts.choose(kLimiter));
    CHECK(!r.refused.empty() && r.refused.back().find("stereo") != std::string::npos);
    CHECK(!r.slot(0, 0).present && r.inserts.browserOpen());
    CHECK(r.inserts.choose(kGain));
    CHECK(!r.inserts.browserOpen());
    CHECK(r.slot(0, 0).present && r.slot(0, 0).name == "Fake Gain");   // shown at once
    r.settle();
    CHECK(r.doc.in_flight() == 0);
    const SlotView added = r.slot(0, 0);
    CHECK(added.present && added.running && !added.faulted && !added.bypass);
    CHECK(r.doc.can_undo());

    // Ctrl-click bypasses: mix state, the engine's block says so, no undo step.
    r.inserts.slotClicked(0, 0, Qt::ControlModifier);
    CHECK(r.slot(0, 0).bypass);
    r.settle();
    CHECK(r.slot(0, 0).bypass);
    // Ctrl+Start-click takes it out of the chain, an undo step.
    r.inserts.slotClicked(0, 0, Qt::ControlModifier | Qt::MetaModifier);
    r.settle();
    CHECK(!r.slot(0, 0).active && !r.slot(0, 0).running);
    std::string why;
    CHECK(r.session.controller().undo(why));   // edit.undo: back in the chain
    r.settle();
    CHECK(r.slot(0, 0).present && r.slot(0, 0).active && r.slot(0, 0).bypass);
    CHECK(r.session.controller().undo(why));   // the add: gone
    r.settle();
    CHECK(!r.slot(0, 0).present);
    CHECK(r.session.controller().redo(why));   // back, still bypassed: values outlive it
    r.settle();
    CHECK(r.slot(0, 0).present && r.slot(0, 0).bypass && r.slot(0, 0).insert == added.insert);
    std::printf("  add, bypass, active, undo: ok\n");
    return 0;
}

int move_copy_remove() {
    Rig r;
    CHECK(r.connect());
    std::string why;
    CHECK(r.ctl().add(0, 1, kComp, why));
    CHECK(r.ctl().add(1, 3, kGain, why));
    r.settle();
    const model::Id comp = r.slot(0, 1).insert;

    // Onto a full slot: refused with what holds it.
    r.inserts.dropInsert(0, 1, 1, 3, false);
    CHECK(!r.refused.empty() && r.refused.back().find("holds Fake Gain") != std::string::npos);
    CHECK(r.slot(0, 1).insert == comp);
    // Within a strip, then across strips; the id stays.
    r.inserts.dropInsert(0, 1, 0, 4, false);
    r.settle();
    CHECK(!r.slot(0, 1).present && r.slot(0, 4).insert == comp);
    r.inserts.dropInsert(0, 4, 2, 0, false);
    r.settle();
    CHECK(!r.slot(0, 4).present && r.slot(2, 0).insert == comp);
    CHECK(r.session.controller().undo(why));
    r.settle();
    CHECK(r.slot(0, 4).insert == comp && !r.slot(2, 0).present);

    // Alt-drag copies with its values, and its state flushed from the
    // running plugin first: nothing is added until the engine answers.
    CHECK(r.ctl().param_set(comp, "0", 0.8f, why) && r.ctl().param_end(why));
    r.inserts.toggleBypass(0, 4);
    r.settle();
    r.fake.script_plugin_state(comp, kSha, 4096);
    r.inserts.dropInsert(0, 4, 3, 2, true);
    CHECK(!r.slot(3, 2).present);
    r.settle();
    const SlotView copy = r.slot(3, 2);
    CHECK(copy.present && copy.insert != comp && copy.name == "Fake Compressor" && copy.bypass);
    const model::InsertMix* v = r.values(copy.insert);
    CHECK(v != nullptr && v->state.has_value() && v->state->sha256 == kSha);
    CHECK(v != nullptr && v->params.size() == 1 && v->params[0].key == "0" &&
          v->params[0].value == 0.8f);
    // The source holds the flushed state too.
    CHECK(r.values(comp) != nullptr && r.values(comp)->state.has_value());

    // Remove, and undo brings it back with its values.
    r.inserts.remove(3, 2);
    r.settle();
    CHECK(!r.slot(3, 2).present);
    CHECK(r.session.controller().undo(why));
    r.settle();
    CHECK(r.slot(3, 2).insert == copy.insert);
    CHECK(r.values(copy.insert)->params[0].value == 0.8f);
    std::printf("  move, copy, remove: ok\n");
    return 0;
}

// The current behaviour, pinned until AddInsert carries `active` (BACKLOG,
// review of PR #50): an inactive insert's copy is two undo steps, so one
// Undo leaves the copy in place and active.
int copy_of_an_inactive_insert() {
    Rig r;
    CHECK(r.connect());
    std::string why;
    CHECK(r.ctl().add(0, 0, kComp, why));
    r.settle();
    r.inserts.setActive(0, 0, false);
    r.settle();
    r.inserts.dropInsert(0, 0, 1, 0, true);
    r.settle();
    const SlotView copy = r.slot(1, 0);
    CHECK(copy.present && !copy.active);
    CHECK(r.session.controller().undo(why));
    r.settle();
    CHECK(r.slot(1, 0).present && r.slot(1, 0).active);   // the defect, as it stands
    CHECK(r.session.controller().undo(why));
    r.settle();
    CHECK(!r.slot(1, 0).present);
    CHECK(!r.slot(0, 0).active);   // the original is untouched throughout
    std::printf("  copy of an inactive insert: ok\n");
    return 0;
}

// A copy that waited for the plugin's state across another session's
// arrival copies nothing: the ids it held name other things now.
int copy_across_an_open() {
    Rig r;
    CHECK(r.connect());
    std::string why;
    CHECK(r.ctl().add(0, 0, kComp, why));
    r.settle();
    r.inserts.dropInsert(0, 0, 1, 0, true);   // the flush is on its way
    model::Snapshot other = make_empty_session(4, 48000);
    CHECK(r.doc.reset(other, why));
    r.settle();
    for (int t = 0; t < 4; ++t) CHECK(!r.slot(t, 0).present);
    CHECK(!r.refused.empty() && r.refused.back().find("replaced") != std::string::npos);
    std::printf("  copy across an open: ok\n");
    return 0;
}

int short_names() {
    CHECK(strip_plugin_name("AS EQ (mono)") == "EQ");
    CHECK(strip_plugin_name("Sonora Passive EQ (stereo)") == "Passive EQ");
    CHECK(strip_plugin_name("AS-2A") == "AS-2A");
    CHECK(strip_plugin_name("AS ") == "AS ");
    CHECK(short_plugin_name("Fake Gain", 9) == "Fake Gain");
    CHECK(short_plugin_name("Fake Compressor", 8) == "FkCmprss");
    CHECK(short_plugin_name("Fake Compressor", 12) == "FakeComprssr");
    CHECK(short_plugin_name("Plate Reverb", 9) == "PlateRvrb");
    CHECK(short_plugin_name("Pro-Q 3", 6) == "ProQ3");
    CHECK(short_plugin_name("Échelle", 3).size() <= 3);
    std::printf("  short names: ok\n");
    return 0;
}

int faults() {
    Rig r;
    CHECK(r.connect());
    std::string why;
    CHECK(r.ctl().add(0, 0, kComp, why));
    r.settle();
    const model::Id id = r.slot(0, 0).insert;
    const int notices_before = static_cast<int>(r.shell.notices().size());

    r.fake.script_insert_fault(id, "its host crashed (SIGSEGV)");
    r.settle();
    SlotView s = r.slot(0, 0);
    CHECK(s.faulted && s.fault.find("crashed") != std::string::npos);
    // On the slot, not in the footer's notices.
    CHECK(static_cast<int>(r.shell.notices().size()) == notices_before);
    const QVariantMap m = r.inserts.strips()[0].toMap()[QStringLiteral("slots")].toList()[0].toMap();
    CHECK(m[QStringLiteral("faulted")].toBool());
    CHECK(m[QStringLiteral("fault")].toString().contains(QStringLiteral("SIGSEGV")));
    // The panel says it too.
    r.inserts.openPanel(0, 0);
    CHECK(r.inserts.panelSlotInfo()[QStringLiteral("faulted")].toBool());

    r.fake.script_insert_fault(id, "");
    r.settle();
    CHECK(!r.slot(0, 0).faulted && r.slot(0, 0).fault.empty());

    // A rescan without the plugin: missing, said on the slot.
    auto catalog = api::testing::fake_catalog();
    catalog.erase(catalog.begin() + kComp);
    r.fake.script_catalog(catalog);
    r.settle();
    s = r.slot(0, 0);
    CHECK(s.faulted && s.missing && s.fault.find("not installed") != std::string::npos);
    // Inactive: out of the chain, so not down.
    r.inserts.setActive(0, 0, false);
    r.settle();
    CHECK(!r.slot(0, 0).faulted && r.slot(0, 0).missing);
    std::printf("  faults: ok\n");
    return 0;
}

int lane_awareness() {
    Rig r;
    CHECK(r.connect());
    std::string why;
    CHECK(r.ctl().add(0, 0, kComp, why));
    r.settle();
    const model::Id comp = r.slot(0, 0).insert;
    r.inserts.openPanel(0, 0);
    const auto automated = [&](int i) {
        return r.inserts.panelParams()[i].toMap()[QStringLiteral("automated")].toBool();
    };
    CHECK(r.inserts.panelParams().size() == 3 && !automated(0) && !automated(1));
    model::EditAutomation e;
    e.track = r.doc.snapshot().edit->tracks[0]->id;
    e.param = model::AutomationParam::Plugin;
    e.from = 0;
    e.to = model::kMaxInteger;
    e.points = {{0, 0.2f}, {1000, 0.8f}};
    e.insert = comp;
    e.key = "0";
    CHECK(r.doc.submit(e, why));
    r.settle();
    CHECK(automated(0) && !automated(1));
    // A lane left with no point is removed: the marker goes.
    e.points.clear();
    CHECK(r.doc.submit(e, why));
    r.settle();
    CHECK(!automated(0));
    std::printf("  lane awareness: ok\n");
    return 0;
}

int parameters_and_delay() {
    Rig r;
    CHECK(r.connect());
    std::string why;
    CHECK(r.ctl().add(0, 0, kComp, why));
    CHECK(r.ctl().add(1, 0, kGain, why));
    r.settle();
    const model::Id comp = r.slot(0, 0).insert;
    const model::Id gain = r.slot(1, 0).insert;

    r.inserts.openPanel(0, 0);
    CHECK(r.inserts.panelOpen() && r.inserts.panelTitle() == QStringLiteral("Fake Compressor"));
    CHECK(r.inserts.panelSubtitle().contains(QStringLiteral(" · Windows (Wine)")));
    CHECK(r.inserts.panelParams().size() == 3);
    // Each parameter's control comes from the catalog alone.
    const auto control = [&](int i) {
        return r.inserts.panelParams()[i].toMap()[QStringLiteral("control")].toString();
    };
    CHECK(control(0) == QStringLiteral("knob") && control(1) == QStringLiteral("knob") &&
          control(2) == QStringLiteral("choices"));
    CHECK(r.inserts.panelParams()[2].toMap()[QStringLiteral("labels")].toStringList().size() == 3);
    CHECK(r.inserts.panelParams()[0].toMap()[QStringLiteral("defaultPosition")].toReal() == 0.5);
    // A drag: changes go to the plugin while it runs, the document at the end.
    r.inserts.paramBegin();
    r.inserts.paramPosition(QStringLiteral("0"), 0.25);
    r.inserts.paramPosition(QStringLiteral("0"), 0.75);
    r.settle();
    CHECK(std::fabs(r.fake.plugin_value(comp, "0") - 0.75f) < 1e-6f);
    CHECK(r.values(comp) == nullptr || r.values(comp)->params.empty());
    CHECK(r.inserts.panelValues()[QStringLiteral("0")].toMap()[QStringLiteral("text")].toString() ==
          QStringLiteral("75 %"));
    r.inserts.paramEnd();
    r.settle();
    CHECK(r.values(comp) != nullptr && r.values(comp)->params.size() == 1 &&
          r.values(comp)->params[0].value == 0.75f);
    // A choice is a gesture of one, recorded at once; not an undo step.
    const bool could_undo = r.doc.can_undo();
    r.inserts.paramStep(QStringLiteral("7"), 1);
    r.settle();
    CHECK(r.inserts.panelValues()[QStringLiteral("7")].toMap()[QStringLiteral("text")].toString() ==
          QStringLiteral("RMS"));
    CHECK(std::fabs(r.fake.plugin_value(comp, "7") - 0.5f) < 1e-6f);
    CHECK(r.values(comp)->params.size() == 2);
    CHECK(r.doc.can_undo() == could_undo);
    // Alt-click: the default.
    r.inserts.paramReset(QStringLiteral("0"));
    r.settle();
    CHECK(r.inserts.panelValues()[QStringLiteral("0")].toMap()[QStringLiteral("text")].toString() ==
          QStringLiteral("50 %"));
    // Values the plugin's own editor moved arrive as the engine's
    // SetInsertParams and show in the panel.
    r.fake.script_editor_change(comp, "1", 0.9f);
    r.fake.script_editor_gesture_end(comp);
    r.settle();
    CHECK(r.inserts.panelValues()[QStringLiteral("1")].toMap()[QStringLiteral("text")].toString() ==
          QStringLiteral("90 %"));
    // A removed insert closes its panel.
    r.inserts.remove(0, 0);
    CHECK(!r.inserts.panelOpen());

    // Value text and positions from the catalog: units, steps, labels, log.
    const auto cat = api::testing::fake_catalog();
    const api::PluginParam& g = cat[kGain].params[0];
    const api::PluginParam& inv = cat[kGain].params[1];
    const api::PluginParam& rel = cat[kLimiter].params[1];
    CHECK(param_text(cat[kGain], g, -3.0f) == "-3.0 dB");
    CHECK(param_text(cat[kGain], g, 12.0f) == "12.0 dB");
    CHECK(param_text(cat[kGain], g, -0.0001f) == "0.0 dB");
    CHECK(param_text(cat[kGain], g, -0.25f) == "-0.25 dB");
    CHECK(param_text(cat[kGain], inv, 1.0f) == "On" && param_text(cat[kGain], inv, 0.0f) == "Off");
    CHECK(std::fabs(param_position(g, 0.0f) - 0.5f) < 1e-6f);
    CHECK(param_value_at(inv, 0.7f) == 1.0f);
    const float mid = param_value_at(rel, 0.5f);   // log: the geometric mean
    CHECK(std::fabs(mid - std::sqrt(0.001f * 1.0f)) < 1e-4f);
    CHECK(std::fabs(param_position(rel, mid) - 0.5f) < 1e-4f);
    CHECK(param_step(cat[kComp].params[2], 1.0f) == 2);
    // The editor's controls: a toggle is a switch, a few steps a row, the
    // rest a knob; a knob over a range through zero lights from zero.
    CHECK(param_control(g) == ParamControl::Knob && param_control(inv) == ParamControl::Toggle);
    CHECK(param_control(cat[kComp].params[2]) == ParamControl::Choices);
    api::PluginParam many = cat[kComp].params[2];
    many.steps = kMaxChoicesInRow + 1;
    many.labels.clear();
    CHECK(param_control(many) == ParamControl::Knob);
    api::PluginParam two = cat[kComp].params[2];
    two.steps = 2;
    two.flags &= ~api::kParamToggle;
    CHECK(param_control(two) == ParamControl::Choices);
    CHECK(std::fabs(param_origin(g) - 0.5f) < 1e-6f);
    CHECK(param_origin(rel) == 0.0f && param_origin(cat[kComp].params[0]) == 0.0f);
    {
        // A non-finite bound is an unusable span: position and origin 0, never NaN.
        const float inf = std::numeric_limits<float>::infinity();
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const auto finite_at = [&](const api::PluginParam& q) {
            return std::isfinite(param_position(q, 0.0f)) && param_position(q, 0.0f) == 0.0f &&
                   std::isfinite(param_position(q, 5.0f)) && param_position(q, 5.0f) == 0.0f &&
                   std::isfinite(param_origin(q)) && param_origin(q) == 0.0f &&
                   std::isfinite(param_value_at(q, 0.5f));
        };
        api::PluginParam b = g;
        b.min = -inf;  b.max = 24.0f;  CHECK(finite_at(b));
        b.min = -60.0f; b.max = inf;   CHECK(finite_at(b));
        b.min = -inf;  b.max = inf;    CHECK(finite_at(b));
        b.min = nan;   b.max = 24.0f;  CHECK(finite_at(b));
        b.min = -60.0f; b.max = nan;   CHECK(finite_at(b));
        api::PluginParam lg = rel;
        lg.max = inf;                  CHECK(finite_at(lg));
        // Normal ranges are unchanged.
        CHECK(std::fabs(param_position(g, 0.0f) - 0.5f) < 1e-6f && std::fabs(param_origin(g) - 0.5f) < 1e-6f);
    }
    CHECK(!r.ctl().param_set(gain, "nope", 1.0f, why) && why.find("no parameter") != std::string::npos);
    CHECK(r.ctl().param_set(gain, "gain", 99.0f, why));   // clamped to the range
    CHECK(r.ctl().param_end(why));
    r.settle();
    CHECK(r.values(gain)->params[0].value == 24.0f);

    // The chain's latency and the session's compensation, from the block.
    r.fake.script_plugin_latency(cat[kGain].id, 64);
    r.settle();
    CHECK(r.ctl().track_latency(1) == 64 + 128);   // its plugin and one IPC block
    CHECK(r.ctl().track_latency(0) == 0);
    CHECK(r.ctl().compensation() == 192);
    CHECK(r.inserts.compensationText().contains(QStringLiteral("192 samples")));
    CHECK(r.inserts.strips()[1].toMap()[QStringLiteral("latencyText")].toString() ==
          QStringLiteral("dly 192"));
    // Layout 9 counts: shown on the slot and the strip once non-zero.
    {
        const auto cell = [&](int t, int s) {
            return r.inserts.strips()[t].toMap()[QStringLiteral("slots")].toList()[s].toMap();
        };
        const int slot = 0;
        CHECK(cell(1, slot)[QStringLiteral("touchesNote")].toString().isEmpty());
        CHECK(r.inserts.strips()[1].toMap()[QStringLiteral("touchesLostText")].toString().isEmpty());
        r.fake.script_touches_unmapped(gain, 3);
        r.fake.script_touches_lost(1, 5);
        r.settle();
        CHECK(r.ctl().slot(1, slot).touches_unmapped == 3 && r.ctl().track_touches_lost(1) == 5);
        CHECK(cell(1, slot)[QStringLiteral("touchesNote")].toString().contains(QStringLiteral("3 parameter")));
        CHECK(r.inserts.strips()[1].toMap()[QStringLiteral("touchesLostText")].toString() ==
              QStringLiteral("lost 5"));
        CHECK(r.ctl().track_touches_lost(0) == 0);
    }
    std::printf("  parameters and delay: ok\n");
    return 0;
}

// native.editors (ADR-0057): the panel groups by section and draws as the
// plugin asks; what the plugin publishes arrives through the whole path (the
// fake engine's frame, the codec, the adapter, the shell's tick) and shows as
// meters and a curve; a meter the plugin did not publish, or that stopped,
// shows no value; A/B compare plays the other set as one gesture.
int editors() {
    Rig r;
    CHECK(r.connect());
    std::string why;
    CHECK(r.ctl().add(0, 0, kComp, why));
    CHECK(r.ctl().add(1, 0, kGain, why));
    CHECK(r.ctl().add(2, 0, kEq, why));
    r.settle();
    const model::Id comp = r.slot(0, 0).insert;
    uint64_t now = 5'000'000'000ull;
    r.inserts.setClock([&now] { return now; });
    const auto key = [](const char* k) { return QString::fromLatin1(k); };
    const auto pause = [] { std::this_thread::sleep_for(std::chrono::milliseconds(40)); };

    // Sections, widgets, units and the curve a parameter shapes.
    r.inserts.openPanel(0, 0);
    const QVariantList sections = r.inserts.panelSections();
    CHECK(sections.size() == 2);
    const auto section = [&](int i) { return sections[i].toMap(); };
    const auto in_section = [&](int i, int k) { return section(i)[key("params")].toList()[k].toMap(); };
    CHECK(section(0)[key("name")].toString() == key("Compressor") && section(0)[key("params")].toList().size() == 2);
    CHECK(section(1)[key("name")].toString() == key("Detector") && section(1)[key("params")].toList().size() == 1);
    CHECK(in_section(0, 0)[key("unit")].toString() == key("dB"));
    CHECK(in_section(0, 1)[key("curveSource")].toString() == key("transfer"));
    CHECK(in_section(1, 0)[key("control")].toString() == key("choices"));
    // A plugin that declares nothing is one unnamed section, as it was.
    r.inserts.openPanel(1, 0);
    CHECK(r.inserts.panelSections().size() == 1 &&
          r.inserts.panelSections()[0].toMap()[key("name")].toString().isEmpty());
    CHECK(r.inserts.telemetryState() == key("none") && r.inserts.panelMeters().isEmpty());
    // The EQ's switches and per-band sections.
    r.inserts.openPanel(2, 0);
    CHECK(r.inserts.panelSections().size() == 5);
    const QVariantMap band = r.inserts.panelSections()[1].toMap();
    CHECK(band[key("name")].toString() == key("Bell 1") &&
          band[key("params")].toList()[0].toMap()[key("control")].toString() == key("toggle"));
    CHECK(r.inserts.panelCurves().size() == 1 && r.inserts.panelMeters().size() == 2);

    // Meters and curve: nothing yet, then a frame.
    r.inserts.openPanel(0, 0);
    CHECK(r.inserts.panelMeters().size() == 3 && r.inserts.panelCurves().size() == 1);
    CHECK(r.inserts.telemetryState() == key("waiting"));
    CHECK(!r.inserts.panelMeterValues()[key("gr")].toMap()[key("valid")].toBool());
    CHECK(r.inserts.panelCurveData()[key("transfer")].toList().isEmpty());
    api::PluginTelemetry t;
    t.sequence = 1;
    t.meter_mask = 0b101;   // the input was not published
    t.meters = {6.5f, 99.0f, -5.0f};
    t.curves = {std::vector<float>(128, -3.0f)};
    CHECK(r.fake.script_plugin_telemetry(comp, t));
    r.settle();
    CHECK(r.inserts.telemetryState() == key("live"));
    const QVariantMap gr = r.inserts.panelMeterValues()[key("gr")].toMap();
    CHECK(gr[key("valid")].toBool() && std::fabs(gr[key("value")].toReal() - 6.5) < 1e-4 &&
          gr[key("text")].toString() == key("6.5 dB") && std::fabs(gr[key("fraction")].toReal() - 6.5 / 24.0) < 1e-4);
    CHECK(!r.inserts.panelMeterValues()[key("in")].toMap()[key("valid")].toBool());   // unpublished: no value
    CHECK(r.inserts.panelMeterValues()[key("out")].toMap()[key("valid")].toBool());
    CHECK(r.inserts.panelCurveData()[key("transfer")].toList().size() == 128);
    // The frames stop: said, and no meter keeps its last value.
    now += 2'000'000'000ull;
    r.settle();
    CHECK(r.inserts.telemetryState() == key("stopped"));
    CHECK(!r.inserts.panelMeterValues()[key("gr")].toMap()[key("valid")].toBool());
    CHECK(r.inserts.panelCurveData()[key("transfer")].toList().isEmpty());
    // They come back.
    pause();
    t.sequence = 2;
    CHECK(r.fake.script_plugin_telemetry(comp, t));
    r.settle();
    CHECK(r.inserts.telemetryState() == key("live"));
    // A frame for an insert that is not in the document is dropped.
    api::PluginTelemetry stray = t;
    stray.insert = 99999;
    r.inserts.onTelemetry(stray);
    CHECK(r.ctl().telemetry(99999, now) == nullptr);
    // A new connection's engine starts afresh.
    r.inserts.onLinkReplaced();
    CHECK(r.inserts.telemetryState() == key("waiting"));

    // A/B: B starts as A; toggling plays the other set as one undoable step.
    r.inserts.paramStep(key("7"), 1);   // mode RMS (A)
    r.settle();
    CHECK(r.inserts.compareSlot() == key("A"));
    r.inserts.toggleCompare();
    r.settle();
    CHECK(r.inserts.compareSlot() == key("B"));
    CHECK(r.inserts.panelValues()[key("7")].toMap()[key("text")].toString() == key("RMS"));   // B began as a copy
    r.inserts.paramStep(key("7"), 2);   // B: feedback
    r.settle();
    r.inserts.toggleCompare();          // back to A
    r.settle();
    CHECK(r.inserts.compareSlot() == key("A"));
    CHECK(r.inserts.panelValues()[key("7")].toMap()[key("text")].toString() == key("RMS"));
    CHECK(std::fabs(r.fake.plugin_value(comp, "7") - 0.5f) < 1e-6f);   // the plugin heard it
    r.inserts.toggleCompare();
    r.settle();
    CHECK(r.inserts.panelValues()[key("7")].toMap()[key("text")].toString() == key("Feedback"));
    CHECK(r.values(comp) != nullptr);
    bool feedback_saved = false;
    for (const model::ParamValue& pv : r.values(comp)->params) feedback_saved = feedback_saved || (pv.key == "7" && pv.value == 1.0f);
    CHECK(feedback_saved);   // one gesture recorded the whole set
    // Closing the panel drops the sets: they do not outlive their panel.
    r.inserts.closePanel();
    CHECK(r.inserts.compareSlot() == key("A"));
    r.inserts.openPanel(0, 0);
    CHECK(r.inserts.compareSlot() == key("A"));
    // Refused loudly while a control is held.
    r.inserts.paramBegin();
    r.inserts.paramPosition(key("0"), 0.4);
    std::string held;
    CHECK(!r.ctl().compare_toggle(comp, held) && held.find("moving") != std::string::npos);
    r.inserts.paramEnd();
    std::printf("  editors: ok\n");
    return 0;
}

int save_flushes_first() {
    Rig r;
    CHECK(r.connect());
    std::string why;
    // No insert: nothing to wait for but the engine, which writes it.
    CHECK(r.session.saveSession(why));
    r.settle();
    CHECK(r.fake.saves() == 1 && !r.session.saveWaiting());
    const QString file = r.session.sessionFile();
    CHECK(!file.isEmpty());

    CHECK(r.ctl().add(0, 0, kComp, why));
    r.settle();
    const model::Id comp = r.slot(0, 0).insert;
    r.fake.script_plugin_state(comp, kSha, 1024);
    r.fake.script_editor_change(comp, "1", 0.4f);   // moved, gesture not ended
    CHECK(r.session.saveSession(why));
    // Waiting for the engine: nothing written yet, and a second save waits too.
    CHECK(r.fake.saves() == 1 && r.session.saveWaiting());
    CHECK(!r.session.saveSession(why) && why.find("waiting") != std::string::npos);
    CHECK(!r.session.openSessionFile(file, true, why));
    r.settle();
    CHECK(!r.session.saveWaiting());
    CHECK(r.fake.saves() == 2);
    // What was written is what the flush brought: the state file and the
    // editor's value.
    model::Loaded loaded;
    model::LoadError error;
    QFile in(file);
    CHECK(in.open(QIODevice::ReadOnly));
    CHECK(model::deserialize(in.readAll().toStdString(), loaded, error));
    const model::InsertMix* m = loaded.snapshot.mix.find_insert(comp);
    CHECK(m != nullptr && m->state.has_value() && m->state->sha256 == kSha);
    CHECK(m != nullptr && m->params.size() == 1 && m->params[0].key == "1");
    CHECK(!r.notices.empty() && r.notices.back().find("Saved") == 0);

    // A plugin whose state cannot be had: the save still happens, and says so.
    r.fake.script_insert_fault(comp, "its host is not answering");
    r.fake.script_plugin_state(comp, std::string(64, 'b'), 2048);
    CHECK(r.ctl().add(1, 0, kGain, why));   // something new to write
    r.settle();
    CHECK(r.session.saveSession(why));
    r.settle();
    CHECK(r.fake.saves() == 3);
    CHECK(r.notices.back().find("as last recorded") != std::string::npos);

    // A save the engine refuses is said, and the session stays modified.
    r.fake.script_save_failure("writing the session file failed: no space left on the device");
    CHECK(r.ctl().add(3, 0, kGain, why));
    r.settle();
    const std::size_t refusals = r.refused.size();
    CHECK(r.session.saveSession(why));
    r.settle();
    CHECK(!r.session.saveWaiting() && r.session.dirty());
    CHECK(r.refused.size() == refusals + 1 &&
          r.refused.back().find("no space left") != std::string::npos);
    r.fake.script_save_failure({});

    // An engine that never answers: the operator is told once the patience
    // is spent, and a second Save then asks for the file without the
    // plugins' state. A dead engine writes nothing, so that save waits in
    // turn, and once the patience is spent again a third Save asks again.
    r.session.setFlushPatienceMs(50);
    CHECK(r.ctl().add(2, 0, kGain, why));
    r.settle();
    r.fake.die();
    const std::size_t refused_before = r.refused.size();
    CHECK(r.session.saveSession(why) && r.session.saveWaiting());
    QTest::qWait(120);
    CHECK(r.refused.size() == refused_before + 1 &&
          r.refused.back().find("Save again") != std::string::npos);
    CHECK(r.session.saveSession(why) && r.session.saveWaiting());
    CHECK(!r.session.saveSession(why) && why.find("being written") != std::string::npos);
    QTest::qWait(120);
    CHECK(r.session.saveSession(why) && r.session.saveWaiting());
    CHECK(r.fake.saves() == 3);
    std::printf("  save flushes the plugins first: ok\n");
    return 0;
}

// --- the QML -----------------------------------------------------------------

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

QPoint centre(QQuickItem* item) {
    return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
}

// The item a press at a scene point would reach: the topmost visible,
// enabled item that takes mouse buttons, as Qt Quick's own delivery picks.
QQuickItem* mouse_target(QQuickItem* item, const QPointF& scene) {
    if (!item->isVisible() || !item->isEnabled()) return nullptr;
    const QPointF local = item->mapFromScene(scene);
    const auto kids = item->childItems();
    for (auto it = kids.crbegin(); it != kids.crend(); ++it) {
        if (QQuickItem* hit = mouse_target(*it, scene)) return hit;
    }
    if (item->acceptedMouseButtons() != Qt::NoButton && item->contains(local)) return item;
    return nullptr;
}

bool is_within(QQuickItem* item, QQuickItem* ancestor) {
    for (; item != nullptr; item = item->parentItem()) {
        if (item == ancestor) return true;
    }
    return false;
}

int qml() {
    Rig r;
    CHECK(r.connect());
    std::string why;
    CHECK(r.ctl().add(0, 0, kComp, why));
    r.settle();

    QQuickView view;
    view.resize(1280, 720);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&r.shell)},
                               {QStringLiteral("session"), QVariant::fromValue(&r.session)},
                               {QStringLiteral("inserts"), QVariant::fromValue(&r.inserts)},
                               {QStringLiteral("mixer"), QVariant::fromValue(&r.mixer)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    r.shell.routeKeysFrom(&view);
    r.session.setWindow(QStringLiteral("mix"));
    view.show();
    view.requestActivate();
    CHECK(QTest::qWaitForWindowExposed(&view));
    CHECK(QTest::qWaitForWindowActive(&view));
    QQuickItem* root = view.rootObject();

    // Ten slots a strip by default, five with the F-J bank collapsed;
    // A on track 1 holds the compressor.
    for (int s = 0; s < 10; ++s) CHECK(named(root, QStringLiteral("insert_3_%1").arg(s)) != nullptr);
    r.mixer.setShowInsertsFJ(false);
    QTest::qWait(30);
    for (int s = 0; s < 5; ++s) CHECK(named(root, QStringLiteral("insert_3_%1").arg(s)) != nullptr);
    CHECK(named(root, QStringLiteral("insert_3_5")) == nullptr);
    r.mixer.setShowInsertsFJ(true);
    QTest::qWait(30);
    for (int s = 0; s < 10; ++s) CHECK(named(root, QStringLiteral("insert_3_%1").arg(s)) != nullptr);
    QQuickItem* a = named(root, QStringLiteral("insert_0_0"));
    CHECK(a != nullptr && a->property("present").toBool());
    CHECK(named(root, QStringLiteral("compensation")) != nullptr);

    // A plugin in a collapsed bank says so on the strip ("+N"), even with
    // both banks collapsed; with nothing hidden there is no chip.
    QQuickItem* chip = named(root, QStringLiteral("insertsMore0"));
    CHECK(chip != nullptr && !chip->isVisible());
    r.mixer.setShowInsertsFJ(false);
    r.mixer.setShowInsertsAE(false);
    QTest::qWait(30);
    CHECK(chip->isVisible() && chip->property("text").toString() == QStringLiteral("+1"));
    CHECK(named(root, QStringLiteral("insertsMore2")) != nullptr
          && !named(root, QStringLiteral("insertsMore2"))->isVisible());
    r.mixer.setShowInsertsAE(true);
    QTest::qWait(30);
    CHECK(!chip->isVisible());

    // A click on an empty slot opens the chooser, and its search field has
    // the keyboard: "s" types, it does not solo a track.
    QQuickItem* empty = named(root, QStringLiteral("insert_1_2"));
    QTest::mouseClick(&view, Qt::LeftButton, {}, centre(empty));
    CHECK(r.inserts.browserOpen());
    QQuickItem* browser = named(root, QStringLiteral("pluginBrowser"));
    CHECK(browser != nullptr && browser->isVisible());
    CHECK(r.shell.textEntry());
    const bool soloed = r.session.solos().value(0);
    for (const char c : std::string("gain")) QTest::keyClick(&view, c);
    QQuickItem* search = named(root, QStringLiteral("pluginSearch"));
    CHECK(search != nullptr && search->property("text").toString() == QStringLiteral("gain"));
    CHECK(r.session.solos().value(0) == soloed);
    CHECK(browser->property("entries").toList().size() == 1);
    // Return takes the first that fits.
    QTest::keyClick(&view, Qt::Key_Return);
    CHECK(!r.inserts.browserOpen() && !r.shell.textEntry());
    CHECK(r.slot(1, 2).present && r.slot(1, 2).name == "Fake Gain");
    // Escape closes without choosing, and gives the keys back.
    r.inserts.openBrowser(2, 0);
    QCoreApplication::processEvents();
    CHECK(r.shell.textEntry());
    QTest::keyClick(&view, Qt::Key_Escape);
    CHECK(!r.inserts.browserOpen() && !r.shell.textEntry());
    CHECK(!r.slot(2, 0).present);
    r.settle();

    // A drag from track 1's slot A onto track 4's slot C moves it.
    const model::Id comp = r.slot(0, 0).insert;
    const QPoint from = centre(named(root, QStringLiteral("insert_0_0")));
    const QPoint to = centre(named(root, QStringLiteral("insert_3_2")));
    QTest::mousePress(&view, Qt::LeftButton, {}, from);
    QTest::mouseMove(&view, from + QPoint(10, 3));
    QTest::mouseMove(&view, (from + to) / 2);
    QTest::mouseMove(&view, to);
    QTest::mouseRelease(&view, Qt::LeftButton, {}, to);
    CHECK(!r.slot(0, 0).present && r.slot(3, 2).insert == comp);
    CHECK(!r.inserts.browserOpen() && !r.inserts.panelOpen());   // a drag is not a click
    r.settle();

    // A plain click on it opens its parameters.
    QTest::mouseClick(&view, Qt::LeftButton, {}, centre(named(root, QStringLiteral("insert_3_2"))));
    CHECK(r.inserts.panelOpen() && r.inserts.panelTrack() == 3 && r.inserts.panelSlot() == 2);
    CHECK(named(root, QStringLiteral("param_7")) != nullptr);

    // The editor: a vertical drag on a knob moves it, 200 px for the whole
    // travel, to the plugin while it runs and into the session at the end.
    QQuickItem* knob = named(root, QStringLiteral("knob_0"));
    CHECK(knob != nullptr && knob->isVisible());
    const auto position = [&](const char* key) {
        return r.inserts.panelValues()[QString::fromLatin1(key)].toMap()[QStringLiteral("position")].toReal();
    };
    // The click opened the panel in this event loop turn; a press goes where
    // the scene is when it arrives. Wait, bounded, until the knob is what a
    // press at its centre would reach (the CI failure: the drag was lost with
    // the plugin never written, the knob not moved and nothing refused), and
    // say what was reached instead if it never is.
    const auto reachable = [&] {
        QQuickItem* t = mouse_target(view.contentItem(), centre(knob));
        return t != nullptr && is_within(t, knob);
    };
    QElapsedTimer waited;
    waited.start();
    while (!reachable() && waited.elapsed() < 2000) QTest::qWait(10);
    if (!reachable()) {
        QQuickItem* t = mouse_target(view.contentItem(), centre(knob));
        std::fprintf(stderr, "knob drag: a press at %d,%d reaches \"%s\" (%s), not the knob\n",
                     centre(knob).x(), centre(knob).y(),
                     t ? qPrintable(t->objectName()) : "nothing", t ? t->metaObject()->className() : "-");
    }
    CHECK(reachable());
    const qreal p0 = position("0");
    CHECK(p0 <= 0.75);
    const QPoint k = centre(knob);
    QTest::mousePress(&view, Qt::LeftButton, {}, k);
    QTest::mouseMove(&view, k - QPoint(0, 25));
    QTest::mouseMove(&view, k - QPoint(0, 50));
    QTest::mouseRelease(&view, Qt::LeftButton, {}, k - QPoint(0, 50));
    r.settle();
    if (std::fabs(position("0") - (p0 + 0.25)) >= 1e-3) {
        // Failed once on CI (main, 09fa9814) and in none of 370 local runs,
        // loaded or not. Which of these is off says where the drag was lost:
        // the knob never moved (plugin unchanged), the session refused the
        // record (plugin moved, position back), or the layout moved under it.
        const QPoint later = centre(knob);
        std::fprintf(stderr,
                     "knob drag: p0 %.4f, shown %.4f, plugin %.4f, gesture open %d, panel %d, "
                     "knob at %d,%d then %d,%d, status \"%s\", last refusal \"%s\"\n",
                     p0, position("0"), r.fake.plugin_value(comp, "0"), r.ctl().gesture_running(),
                     r.inserts.panelOpen(), k.x(), k.y(), later.x(), later.y(),
                     qPrintable(r.shell.statusText()), r.refused.empty() ? "" : r.refused.back().c_str());
    }
    CHECK(std::fabs(position("0") - (p0 + 0.25)) < 1e-3);
    CHECK(std::fabs(r.fake.plugin_value(comp, "0") - static_cast<float>(p0 + 0.25)) < 1e-3f);
    CHECK(r.values(comp) != nullptr && !r.values(comp)->params.empty());
    // Ctrl drags at a tenth of the rate; Alt-click is the default.
    QTest::mousePress(&view, Qt::LeftButton, Qt::ControlModifier, k);
    // mouseMove() drops the modifiers; a move event carries them.
    QTest::mouseEvent(QTest::MouseMove, &view, Qt::LeftButton, Qt::ControlModifier, k + QPoint(0, 100));
    QTest::mouseRelease(&view, Qt::LeftButton, Qt::ControlModifier, k + QPoint(0, 100));
    r.settle();
    CHECK(std::fabs(position("0") - (p0 + 0.2)) < 1e-3);
    QTest::mouseClick(&view, Qt::LeftButton, Qt::AltModifier, k);
    r.settle();
    CHECK(std::fabs(position("0") - 0.5) < 1e-6);
    // A choice is one click.
    QTest::mouseClick(&view, Qt::LeftButton, {}, centre(named(root, QStringLiteral("choice_7_2"))));
    r.settle();
    CHECK(std::fabs(r.fake.plugin_value(comp, "7") - 1.0f) < 1e-6f);
    // What the plugin publishes is drawn from its frames, and says "no data"
    // before the first one (ADR-0057).
    QQuickItem* gr_bar = named(root, QStringLiteral("meter_gr"));
    QQuickItem* curve = named(root, QStringLiteral("curve_transfer"));
    // Three "no data" bars are one line until the first frame.
    QQuickItem* no_data = named(root, QStringLiteral("insertPanelNoData"));
    CHECK(gr_bar != nullptr && !gr_bar->isVisible() && !gr_bar->property("valid").toBool());
    CHECK(no_data != nullptr && no_data->isVisible());
    CHECK(named(root, QStringLiteral("insertPanelRemove")) != nullptr);
    // The shared transfer graph replaces the plain curve of the same plugin (ADR-0272).
    QQuickItem* transfer = named(root, QStringLiteral("transferCurve"));
    CHECK(curve != nullptr && !curve->isVisible() && curve->property("points").toList().isEmpty());
    CHECK(transfer != nullptr && !transfer->isVisible() && transfer->height() == 0);   // no data, no plot
    api::PluginTelemetry frame;
    frame.sequence = 1;
    frame.meter_mask = 0b111;
    frame.meters = {9.0f, -12.0f, -3.0f};
    frame.curves = {std::vector<float>(128, -6.0f)};
    CHECK(r.fake.script_plugin_telemetry(comp, frame));
    r.settle();
    QTest::qWait(30);
    // The dynamics graph carries the gain reduction in its own meter (ADR-0272).
    QQuickItem* gr_meter = named(root, QStringLiteral("grMeter"));
    CHECK(transfer->isVisible());
    CHECK(!gr_bar->isVisible() && !no_data->isVisible());
    CHECK(gr_meter != nullptr && gr_meter->isVisible() && gr_meter->property("valid").toBool() &&
          std::fabs(gr_meter->property("value").toReal() - 9.0) < 1e-3);
    CHECK(curve->property("points").toList().size() == 128);
    // A/B compare is in the header as two buttons, the lit one is the set that
    // plays: a click on the other plays it.
    QQuickItem* ab_a = named(root, QStringLiteral("insertPanelCompareA"));
    QQuickItem* ab_b = named(root, QStringLiteral("insertPanelCompareB"));
    CHECK(ab_a != nullptr && ab_a->isVisible() && ab_a->property("text").toString() == QStringLiteral("A"));
    CHECK(ab_b != nullptr && ab_b->isVisible() && ab_a->property("active").toBool() && !ab_b->property("active").toBool());
    QTest::mouseClick(&view, Qt::LeftButton, {}, centre(ab_b));
    r.settle();
    QTest::qWait(30);
    CHECK(r.inserts.compareSlot() == QStringLiteral("B") && ab_b->property("active").toBool() &&
          !ab_a->property("active").toBool());
    // The lit one does nothing when clicked again.
    QTest::mouseClick(&view, Qt::LeftButton, {}, centre(ab_b));
    r.settle();
    CHECK(r.inserts.compareSlot() == QStringLiteral("B"));
    // A toggle is a switch that says what it is set to.
    r.inserts.openPanel(1, 2);
    QTest::qWait(30);
    QQuickItem* invert = named(root, QStringLiteral("toggle_invert"));
    CHECK(invert != nullptr && invert->isVisible() &&
          invert->property("text").toString() == QStringLiteral("Off"));
    QQuickItem* no_knob = named(root, QStringLiteral("knob_invert"));
    CHECK(no_knob == nullptr || !no_knob->isVisible());
    QTest::mouseClick(&view, Qt::LeftButton, {}, centre(invert));
    r.settle();
    CHECK(r.fake.plugin_value(r.slot(1, 2).insert, "invert") == 1.0f);
    CHECK(invert->property("text").toString() == QStringLiteral("On") && invert->property("active").toBool());
    std::printf("  qml: ok\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (catalog_and_chooser() != 0) return 1;
    if (chooser_fits_and_groups() != 0) return 1;
    if (add_bypass_undo() != 0) return 1;
    if (move_copy_remove() != 0) return 1;
    if (copy_of_an_inactive_insert() != 0) return 1;
    if (copy_across_an_open() != 0) return 1;
    if (short_names() != 0) return 1;
    if (faults() != 0) return 1;
    if (parameters_and_delay() != 0) return 1;
    if (lane_awareness() != 0) return 1;
    if (editors() != 0) return 1;
    if (save_flushes_first() != 0) return 1;
    if (qml() != 0) return 1;
    std::printf("ui inserts: all checks passed\n");
    return 0;
}
