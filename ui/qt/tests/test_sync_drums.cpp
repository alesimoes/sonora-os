// SPDX-License-Identifier: GPL-3.0-or-later
//
// Phase 2 of the Sync Tracks window on a scripted analyser (design 18.4,
// 18.8; validation D13, D15): Align drums off by default and absent from the
// runner's flags; the kit list confirmed, and analysed on, before anything
// is applied (a refusal held as the notice); the confirmed list passed as
// --kit; the tempo map written as its own step before the one "Sync
// Tracks" undo step, whose Undo leaves the map; "Restore the previous
// tempo" giving back the old map exactly, and refusing after another tempo
// edit; Write the tempo map switched after the analysis dropping it; a
// run-over click locating; a new window session starting with Phase 2 off;
// and the QML.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <cmath>
#include <cstdio>
#include <thread>

#include "edit_controller.h"
#include "register_types.h"
#include "sync_tracks_controller.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
namespace st = sonora::ui_sync_tracks;

namespace {

int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

constexpr model::Frames kRate = 48000;

struct Script {
    st::SyncJobOutcome outcome;
    std::vector<st::SyncJobRequest> seen;
};

struct ScriptedRunner final : st::SyncJobRunner {
    std::shared_ptr<Script> script;
    explicit ScriptedRunner(std::shared_ptr<Script> s) : script(std::move(s)) {}
    bool start(const st::SyncJobRequest& r, std::string&) override {
        script->seen.push_back(r);
        return true;
    }
    bool poll(st::SyncJobProgress&, st::SyncJobOutcome& out) override {
        out = script->outcome;
        return true;
    }
    void cancel() override {}
};

struct Rig {
    ModelDocument doc{make_empty_session(3, 48000)};
    EditController edit{doc};
    std::shared_ptr<Script> script = std::make_shared<Script>();
    std::unique_ptr<SyncTracksController> c;

    Rig() {
        // Kick, snare and a bass; each one 8 s region of its own source.
        for (int t = 0; t < 3; ++t) {
            std::string why;
            model::AddSource src;
            src.source.id = doc.reserve_id();
            src.source.path = "Audio Files/D" + std::to_string(t) + ".wav";
            src.source.channels = 1;
            src.source.length = 20 * kRate;
            CHECK(doc.submit(src, why));
            model::PlaceRegion p;
            p.playlist = doc.snapshot().edit->tracks[std::size_t(t)]->active_playlist;
            p.region.id = doc.reserve_id();
            p.region.name = "R";
            p.region.position = kRate;
            p.region.source_offset = kRate;
            p.region.length = 8 * kRate;
            p.region.channels.push_back({src.source.id, 0});
            CHECK(doc.submit(p, why));
        }
        script->outcome = outcome(false);
        SyncTracksController::Hooks hooks;
        hooks.session_folder = [] { return std::string("/session"); };
        auto s = script;
        c = std::make_unique<SyncTracksController>(
            edit, hooks, [s](std::string&) { return std::make_unique<ScriptedRunner>(s); });
        c->open();
    }

    model::Id track_id(int i) const { return doc.snapshot().edit->tracks[std::size_t(i)]->id; }

    // The kick moves by a few ms in two pieces; the kit is kick + snare, the
    // bass is listed unticked; two tempo windows with the map proposed.
    st::SyncJobOutcome outcome(bool map_targeted) const {
        st::SyncJobOutcome o;
        o.kind = st::SyncJobOutcome::Kind::Done;
        auto& r = o.report;
        r.sample_rate = std::uint32_t(kRate);
        r.frames = 10 * kRate;
        r.reference_mode = "auto";
        r.tempo_found = true;
        r.bpm = 110.0;
        r.bpm_confidence = 0.9;
        r.session_bpm = 120.0;
        analyze::SyncUnit kick;
        kick.name = "Kick";
        kick.track_ids = {track_id(0)};
        kick.applied = true;
        kick.confidence = 0.9;
        const model::Frames join = 4 * kRate;
        const std::int64_t offsets[2] = {120, -96};
        for (int i = 0; i < 2; ++i) {
            analyze::SyncSegment seg;
            seg.offset = offsets[i];
            seg.start = i == 0 ? 0 : join - offsets[i];
            seg.confidence = 0.9;
            kick.segments.push_back(seg);
        }
        analyze::SyncJoin j;
        j.at = join;
        j.left_offset = offsets[0];
        j.right_offset = offsets[1];
        j.crossfade = kRate / 100;
        kick.joins.push_back(j);
        r.units.push_back(kick);
        r.has_phase2 = true;
        auto& p = r.phase2;
        p.tracks = {{track_id(0), "kick", true, true, 0}, {track_id(1), "snare", true, true, 0}};
        p.backbone_hits = 30;
        p.scatter_ms = 8.0;
        p.windows = {{1, 2, 0, 4 * kRate, 109.5, 0.9, 16}, {3, 4, 4 * kRate, 8 * kRate, 111.25, 0.8, 16}};
        for (int k = 0; k < 16; ++k) p.beats.push_back(std::int64_t(k) * kRate / 2);
        p.kit = {"minimal", 2, 60, 2.5, 0, 0.2, 1.1};
        p.runovers = {{3 * kRate, 2, 3, "rushed", true, 41.0, 136.4, "fixed"}};
        p.tempo_entries = {{0, 109.5, 4}, {4 * kRate, 111.25, 4}};
        p.tempo_written = map_targeted;
        return o;
    }

    bool analyse() {
        c->analyse();
        for (int i = 0; i < 1'000'000 && c->state() == "analysing"; ++i) {
            c->pollNow();
            std::this_thread::yield();
        }
        return c->state() == "preview";
    }
    // The wizard's Drums step: the proposal confirmed, then the run on it.
    bool confirm_and_analyse() {
        c->drums().confirmKit();
        return analyse();
    }
};

void phase2_is_off_by_default_and_not_asked_of_the_runner() {
    Rig r;
    CHECK(!r.c->drums().alignDrums() && !r.c->drums().writeTempoMap());
    CHECK(r.c->drums().kitPreset() == "minimal");
    CHECK(r.analyse());
    CHECK(r.script->seen.size() == 1 && !r.script->seen[0].align_drums);
    CHECK(!r.c->drums().hasReport());  // a block in the report is not shown while off
}

void nothing_reaches_the_drums_until_the_kit_is_confirmed() {
    Rig r;
    r.c->drums().setAlignDrums(true);
    r.c->drums().setKitPreset("natural");
    CHECK(r.analyse());
    CHECK(r.script->seen[0].align_drums && r.script->seen[0].kit_preset == "natural" && r.script->seen[0].kit.empty());
    CHECK(r.c->drums().hasReport() && r.c->drums().kit().size() == 3);  // the bass listed, unticked
    CHECK(r.c->drums().windows().size() == 2 && r.c->drums().runovers().size() == 1);
    CHECK(r.c->drums().writeLabel() == "Write the tempo map (2 windows)");
    const auto revision = r.doc.snapshot().revision;
    r.c->apply();
    CHECK(r.doc.snapshot().revision == revision);  // refused
    CHECK(r.c->notice().contains(QStringLiteral("Confirm the kit")));
    r.c->dismissNotice();
    // Ticking the bass changes the list: confirmed, it no longer matches the analysis.
    r.c->drums().setKitTicked(QString::number(r.track_id(2)), true);
    r.c->drums().confirmKit();
    r.c->apply();
    CHECK(r.doc.snapshot().revision == revision);
    CHECK(r.c->notice().contains(QStringLiteral("Analyse again")));
    // The next analysis passes exactly the confirmed list.
    CHECK(r.analyse());
    CHECK(r.script->seen.back().kit.size() == 3);
}

void the_map_is_its_own_step_and_restore_gives_back_the_old_one() {
    Rig r;
    std::string why;
    CHECK(r.edit.set_tempo(0, 97.0f, why));
    const std::vector<model::TempoEntry> old_map = r.doc.snapshot().settings.tempo;
    r.c->drums().setAlignDrums(true);
    r.c->drums().setWriteTempoMap(true);
    r.script->outcome = r.outcome(true);
    CHECK(r.analyse());
    CHECK(r.confirm_and_analyse());
    CHECK(r.script->seen.back().write_tempo_map && r.script->seen.back().kit.size() == 2);
    r.c->apply();
    CHECK(r.c->state() == "done");
    CHECK(r.doc.undo_label() == "Sync Tracks");
    const auto& map = r.doc.snapshot().settings.tempo;
    CHECK(map.size() == 2 && map[0].at == 0 && map[1].at == 4 * kRate && map[1].bpm == 111.25f);
    CHECK(r.c->drums().canRestoreTempo());
    // Undo of the audio leaves the map: it was never in that step.
    CHECK(r.doc.undo(why));
    CHECK(r.doc.snapshot().settings.tempo.size() == 2);
    r.c->drums().restoreTempo();
    CHECK(r.doc.snapshot().settings.tempo == old_map);  // identical entries
    CHECK(!r.c->drums().canRestoreTempo());
}

void restore_refuses_after_another_tempo_edit() {
    Rig r;
    r.c->drums().setAlignDrums(true);
    r.c->drums().setWriteTempoMap(true);
    r.script->outcome = r.outcome(true);
    CHECK(r.analyse());
    CHECK(r.confirm_and_analyse());
    r.c->apply();
    CHECK(r.c->state() == "done");
    std::string why;
    CHECK(r.edit.set_tempo(6 * kRate, 140.0f, why));
    CHECK(!r.c->drums().canRestoreTempo());
    const auto now = r.doc.snapshot().settings.tempo;
    r.c->drums().restoreTempo();
    CHECK(r.doc.snapshot().settings.tempo == now);
    CHECK(r.c->notice().contains(QStringLiteral("Undo Tempo")));
}

// The box switched after the analysis: that analysis targeted the grid's
// beats, not the map's, so its results go and nothing is applied.
void a_map_switched_after_the_analysis_drops_it() {
    Rig r;
    r.c->drums().setAlignDrums(true);
    CHECK(r.analyse());
    CHECK(r.confirm_and_analyse());
    CHECK(r.c->applyBlocker().isEmpty() && !r.c->drums().windows().isEmpty());
    r.c->drums().setWriteTempoMap(true);
    CHECK(r.c->state() == "idle" && r.c->rows().isEmpty() && r.c->drums().windows().isEmpty());
    CHECK(r.c->notice().contains(QStringLiteral("Analyse again")));
    const auto revision = r.doc.snapshot().revision;
    r.c->apply();
    CHECK(r.doc.snapshot().revision == revision);
}

// The owner's case: confirmed after a run that only proposed the kit (its
// figures "0 of 0 hits moved"), the list matches that run's, yet the run
// moved no hit. Refused until the analysis runs on the confirmed list.
void a_kit_confirmed_after_its_run_is_refused() {
    Rig r;
    r.c->drums().setAlignDrums(true);
    CHECK(r.analyse());
    r.c->drums().confirmKit();
    CHECK(r.c->drums().kitConfirmed() && !r.c->drums().analysedOnKit());
    const auto revision = r.doc.snapshot().revision;
    r.c->apply();
    CHECK(r.doc.snapshot().revision == revision);
    CHECK(r.c->notice().contains(QStringLiteral("only proposed")));
    CHECK(r.analyse() && r.c->drums().analysedOnKit() && r.c->applyBlocker().isEmpty());
}

void a_run_over_click_locates_and_a_new_session_starts_off() {
    Rig r;
    r.c->drums().setAlignDrums(true);
    CHECK(r.analyse());
    r.c->drums().locateRunover(0);
    CHECK(r.edit.selection().insertion == 3 * kRate);
    r.c->open();
    CHECK(!r.c->drums().alignDrums() && !r.c->drums().hasReport() && r.c->drums().kit().isEmpty());
}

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

void the_qml_shows_the_drums_panel() {
    Rig r;
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/SyncTracksWindow.qml")));
    QVariantMap props;
    props.insert("controller", QVariant::fromValue(static_cast<QObject*>(r.c.get())));
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(o != nullptr);
    if (o == nullptr) return;
    // An item with no window is never effectively visible; the sheet fills
    // its parent, so it gets a window's content item of a real size.
    QQuickWindow win;
    win.resize(1280, 1080);
    auto* item = qobject_cast<QQuickItem*>(o);
    CHECK(item != nullptr);
    if (item == nullptr) return;
    item->setParentItem(win.contentItem());
    QMetaObject::invokeMethod(o, "show");
    QObject* panel = find(o, "stDrumsPanel");
    CHECK(find(o, "stAlignDrums") != nullptr);
    CHECK(panel != nullptr && !panel->property("visible").toBool());  // off by default
    r.c->drums().setAlignDrums(true);
    QObject* write = find(o, "stWriteTempoMap");  // in Setup: chosen before Analyse
    CHECK(write != nullptr && write->property("visible").toBool());
    CHECK(r.analyse());
    QCoreApplication::processEvents();
    // The kit is confirmed in its own step; the results wait for Review.
    CHECK(panel != nullptr && !panel->property("visible").toBool());
    QObject* kit = find(o, "stKitList");
    CHECK(kit != nullptr && kit->property("visible").toBool() && kit->property("count").toInt() == 3);
    CHECK(r.confirm_and_analyse());
    QCoreApplication::processEvents();
    CHECK(panel != nullptr && panel->property("visible").toBool());
    QObject* windows = find(o, "stWindows");
    CHECK(windows != nullptr && windows->property("count").toInt() == 2);
    QObject* restore = find(o, "stRestoreTempo");
    CHECK(restore != nullptr && !restore->property("available").toBool());
    delete o;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    phase2_is_off_by_default_and_not_asked_of_the_runner();
    nothing_reaches_the_drums_until_the_kit_is_confirmed();
    the_map_is_its_own_step_and_restore_gives_back_the_old_one();
    restore_refuses_after_another_tempo_edit();
    a_map_switched_after_the_analysis_drops_it();
    a_kit_confirmed_after_its_run_is_refused();
    a_run_over_click_locates_and_a_new_session_starts_off();
    the_qml_shows_the_drums_panel();
    if (failures) std::fprintf(stderr, "%d check(s) failed\n", failures);
    return failures ? 1 : 0;
}
