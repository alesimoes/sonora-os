// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sync Tracks window end to end on a scripted analyser (ADR-0353): the
// controller over a real document. Analyse to Preview rows, Apply as exactly
// one undo step "Sync Tracks" whose Undo restores the session, low
// confidence shown and untouched, the refusal after an edit (held, nothing
// applied), Cancel, a failed analysis, an id taken while the plan was
// built, the session tempo as its own step, and the window's own QML.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <cmath>
#include <cstdio>
#include <set>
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

// What the analyser would say: a few polls of progress, then the outcome, or
// never (`hang`) until cancelled.
struct Script {
    st::SyncJobOutcome outcome;
    int steps = 3;
    bool hang = false;
    std::vector<st::SyncJobRequest> seen;
};

struct ScriptedRunner final : st::SyncJobRunner {
    std::shared_ptr<Script> script;
    int left = 0;
    bool cancelled = false;
    explicit ScriptedRunner(std::shared_ptr<Script> s) : script(std::move(s)), left(script->steps) {}
    bool start(const st::SyncJobRequest& r, std::string&) override {
        script->seen.push_back(r);
        return true;
    }
    bool poll(st::SyncJobProgress& p, st::SyncJobOutcome& out) override {
        if (cancelled) {
            out.kind = st::SyncJobOutcome::Kind::Cancelled;
            return true;
        }
        if (left > 0) {
            p.known = true;
            p.step = script->steps - left + 1;
            p.steps = script->steps;
            --left;
            return false;
        }
        if (script->hang) return false;
        out = script->outcome;
        return true;
    }
    void cancel() override { cancelled = true; }
};

analyze::SyncUnit moving(const std::string& name, std::uint64_t track) {
    analyze::SyncUnit u;
    u.name = name;
    u.track_ids = {track};
    u.applied = true;
    u.confidence = 0.9;
    const std::int64_t offsets[2] = {240, -384};
    const model::Frames join = 6 * kRate + 4800;  // inside the second region
    for (int i = 0; i < 2; ++i) {
        analyze::SyncSegment seg;
        seg.offset = offsets[i];
        seg.start = i == 0 ? 0 : join - offsets[i];
        seg.confidence = 0.9;
        u.segments.push_back(seg);
    }
    analyze::SyncJoin j;
    j.at = join;
    j.left_offset = offsets[0];
    j.right_offset = offsets[1];
    j.crossfade = kRate / 50;
    j.shape = analyze::SyncFade::s_curve;
    u.joins.push_back(j);
    return u;
}

struct Rig {
    ModelDocument doc{make_empty_session(3, 48000)};
    EditController edit{doc};
    std::shared_ptr<Script> script = std::make_shared<Script>();
    std::unique_ptr<SyncTracksController> c;

    Rig() {
        // Three tracks, each with four butting 4 s regions of one long source.
        for (int t = 0; t < 3; ++t) {
            std::string why;
            model::AddSource src;
            src.source.id = doc.reserve_id();
            src.source.path = "Audio Files/T" + std::to_string(t) + ".wav";
            src.source.channels = 1;
            src.source.length = 30 * kRate;
            CHECK(doc.submit(src, why));
            for (int r = 0; r < 4; ++r) {
                model::PlaceRegion p;
                p.playlist = doc.snapshot().edit->tracks[std::size_t(t)]->active_playlist;
                p.region.id = doc.reserve_id();
                p.region.name = "R" + std::to_string(r);
                p.region.position = kRate + model::Frames(r) * 4 * kRate;
                p.region.source_offset = p.region.position;
                p.region.length = 4 * kRate;
                p.region.channels.push_back({src.source.id, 0});
                CHECK(doc.submit(p, why));
            }
        }
        script->outcome = report_outcome();
        SyncTracksController::Hooks hooks;
        hooks.session_folder = [] { return std::string("/session"); };
        auto s = script;
        c = std::make_unique<SyncTracksController>(
            edit, hooks, [s](std::string&) { return std::make_unique<ScriptedRunner>(s); });
    }

    model::Id track_id(int i) const { return doc.snapshot().edit->tracks[std::size_t(i)]->id; }
    const model::Playlist& playlist(int i) const {
        const auto& t = *doc.snapshot().edit->tracks[std::size_t(i)];
        for (const auto& p : t.playlists)
            if (p->id == t.active_playlist) return *p;
        static model::Playlist none;
        return none;
    }

    // Track 0 is the reference, track 1 moves, track 2 is too uncertain.
    st::SyncJobOutcome report_outcome() const {
        st::SyncJobOutcome o;
        o.kind = st::SyncJobOutcome::Kind::Done;
        auto& r = o.report;
        r.sample_rate = std::uint32_t(kRate);
        r.frames = 20 * kRate;
        r.reference_mode = "auto";
        r.tempo_found = true;
        r.bpm = 124.0;
        r.bpm_confidence = 0.8;
        r.session_bpm = 120.0;
        r.key = "A minor";
        r.key_confidence = 0.7;
        for (int i = 0; i < 8; ++i) r.beats.push_back(std::int64_t(std::llround(double(i) * kRate * 60.0 / 124.0)));
        analyze::SyncUnit ref;
        ref.name = "Drums";
        ref.track_ids = {track_id(0)};
        ref.reference = true;
        ref.confidence = 1.0;
        r.units.push_back(ref);
        r.units.push_back(moving("Bass", track_id(1)));
        analyze::SyncUnit loose;
        loose.name = "Vox";
        loose.track_ids = {track_id(2)};
        loose.reason = "low confidence (0.21)";
        loose.confidence = 0.21;
        r.units.push_back(loose);
        return o;
    }

    // Polls until the state leaves `from`; bounded by progress, not time.
    bool wait_while(const QString& from) {
        for (int i = 0; i < 20'000'000 && c->state() == from; ++i) {
            c->pollNow();
            std::this_thread::yield();
        }
        return c->state() != from;
    }
    bool reach_preview() {
        c->analyse();
        return wait_while("analysing") && c->state() == "preview";
    }
};

void analyse_shows_one_row_per_track_and_asks_the_runner_for_the_session() {
    Rig r;
    CHECK(r.reach_preview());
    CHECK(r.script->seen.size() == 1 && r.script->seen[0].session_path == "/session" &&
          r.script->seen[0].reference == "auto");
    const QVariantList rows = r.c->rows();
    CHECK(rows.size() == 3);
    if (rows.size() != 3) return;
    CHECK(rows[0].toMap().value("status").toString() == "Reference");
    CHECK(rows[1].toMap().value("status").toString() == "Moves");
    CHECK(rows[1].toMap().value("cuts").toInt() > 0);
    CHECK(rows[1].toMap().value("pieces").toStringList().size() == 2);
    CHECK(rows[2].toMap().value("status").toString().startsWith("Left alone: low confidence"));
    CHECK(rows[2].toMap().value("cuts").toInt() == 0 && !rows[2].toMap().value("moves").toBool());
    CHECK(r.c->summary().value("totals").toString().startsWith("1 track moves"));
    CHECK(r.c->summary().value("key").toString() == "Key: A minor (0.70)");
    CHECK(r.c->canApply() && r.c->canSetTempo());
    CHECK(r.c->notice().isEmpty());
}

void apply_is_one_undo_step_and_undo_restores_the_session() {
    Rig r;
    const model::Snapshot before = r.doc.snapshot();
    const auto low_before = r.playlist(2);
    CHECK(r.reach_preview());
    CHECK(r.doc.snapshot().revision == before.revision);  // analysing changes nothing
    r.c->apply();
    CHECK(r.c->state() == "done");
    CHECK(r.doc.undo_label() == "Sync Tracks");
    CHECK(r.playlist(1).regions.size() > 4);
    CHECK(r.playlist(2) == low_before);  // the low-confidence track is untouched
    std::set<model::Id> ids;
    for (const auto& t : r.doc.snapshot().edit->tracks)
        for (const auto& p : t->playlists)
            for (const auto& reg : p->regions) CHECK(ids.insert(reg.id).second);
    std::string why;
    CHECK(r.doc.undo(why));
    CHECK(model::same_document(r.doc.snapshot(), before));
    CHECK(r.doc.undo_label() != "Sync Tracks");
}

void an_edit_after_the_analysis_refuses_apply_and_says_so() {
    Rig r;
    CHECK(r.reach_preview());
    std::string why;
    model::PlaceRegion p;  // the operator adds a region to the track being synced
    p.playlist = r.doc.snapshot().edit->tracks[1]->active_playlist;
    p.region = r.playlist(1).regions[0];
    p.region.id = r.doc.reserve_id();
    p.region.position = 30 * kRate;
    CHECK(r.doc.submit(p, why));
    const model::Snapshot edited = r.doc.snapshot();
    r.c->apply();
    CHECK(r.c->state() == "preview");
    CHECK(r.c->notice().contains("edited after the analysis"));
    CHECK(r.doc.snapshot() == edited);
    CHECK(r.doc.undo_label() != "Sync Tracks");
    r.c->dismissNotice();
    CHECK(r.c->notice().isEmpty());
}

void an_unrelated_edit_still_applies_with_fresh_ids() {
    Rig r;
    CHECK(r.reach_preview());
    std::string why;
    CHECK(r.edit.set_tempo(0, 100.0f, why));  // not a playlist
    r.c->apply();
    CHECK(r.c->state() == "done");
}

void an_id_taken_while_the_plan_was_built_is_never_reused() {
    Rig r;
    r.c->analyse();
    // Run the job to its end, then take an id before the plan lands.
    for (int i = 0; i < 1000 && r.c->progressText() != "Planning"; ++i) r.c->pollNow();
    CHECK(r.c->progressText() == "Planning");
    (void)r.doc.reserve_id();
    CHECK(r.wait_while("analysing") && r.c->state() == "preview");
    r.c->apply();
    CHECK(r.c->state() == "done");
    std::set<model::Id> ids;
    for (const auto& t : r.doc.snapshot().edit->tracks)
        for (const auto& p : t->playlists)
            for (const auto& reg : p->regions) CHECK(ids.insert(reg.id).second);
}

void cancel_changes_nothing() {
    Rig r;
    r.script->hang = true;
    const model::Snapshot before = r.doc.snapshot();
    r.c->analyse();
    CHECK(r.c->state() == "analysing" && r.c->busy() && !r.c->canAnalyse());
    r.c->pollNow();
    CHECK(r.c->progressText() == "Step 1 of 3" && r.c->progressStep() == 1 && r.c->progressSteps() == 3);
    const auto revision = r.doc.snapshot().revision;
    r.c->cancel();
    CHECK(r.wait_while("analysing"));
    CHECK(r.c->state() == "idle" && r.c->rows().isEmpty());
    CHECK(r.c->notice().startsWith("Cancelled"));
    CHECK(r.doc.snapshot() == before && r.doc.snapshot().revision == revision);
    CHECK(r.doc.undo_label() != "Sync Tracks" && r.c->progressSteps() == 0);
}

void a_failed_analysis_is_held_and_leaves_the_session_alone() {
    Rig r;
    r.script->outcome = {};
    r.script->outcome.kind = st::SyncJobOutcome::Kind::Failed;
    r.script->outcome.message = "no audio in the session";
    const model::Snapshot before = r.doc.snapshot();
    r.c->analyse();
    CHECK(r.wait_while("analysing"));
    CHECK(r.c->state() == "failed" && r.c->notice().contains("no audio in the session"));
    CHECK(!r.c->canApply() && r.doc.snapshot() == before);
}

void a_session_without_a_folder_is_refused() {
    Rig r;
    r.c = std::make_unique<SyncTracksController>(r.edit, SyncTracksController::Hooks{},
                                                 [s = r.script](std::string&) { return std::make_unique<ScriptedRunner>(s); });
    r.c->analyse();
    CHECK(r.c->state() == "failed" && r.c->notice().contains("no folder"));
    CHECK(r.script->seen.empty());
}

void a_track_reference_goes_to_the_runner_by_id() {
    Rig r;
    r.c->setReference("track");
    r.c->analyse();
    CHECK(r.c->state() == "failed" && r.c->notice().contains("Choose the track"));
    r.c->setReferenceTrack(QString::number(r.track_id(0)));
    CHECK(r.reach_preview());
    CHECK(r.script->seen.back().reference == std::to_string(r.track_id(0)));
}

void the_feel_defaults_to_natural_and_goes_to_the_runner() {
    Rig r;
    CHECK(r.c->preset() == "natural" && r.c->toleranceMs() == 5.0 && r.c->strengthPercent() == 100);
    CHECK(r.c->scanMs() == 50 && r.c->maxLagMs() == 120);
    r.c->setScanMs(30);
    r.c->setMaxLagMs(200);
    CHECK(r.c->scanMs() == 30 && r.c->maxLagMs() == 120);
    r.c->setPreset("tight");
    CHECK(r.reach_preview());
    CHECK(r.script->seen.back().tolerance_ms == 1.5 && r.script->seen.back().strength == 1.0);
    CHECK(r.script->seen.back().scan_ms == 30.0 && r.script->seen.back().max_lag_ms == 120.0);
    // Editing a number leaves the presets: the window says Custom, never a preset it is not.
    Rig q;
    q.c->setToleranceMs(7.0);
    CHECK(q.c->preset() == "custom" && q.c->presetCaption().startsWith("Custom: corrects only notes off by more than 7 ms"));
    q.c->setToleranceMs(99.0);
    CHECK(q.c->toleranceMs() == 30.0);
}

void the_last_feel_is_kept_through_the_hooks() {
    Rig r;
    st::SyncFeel stored;
    bool have = false;
    SyncTracksController::Hooks hooks;
    hooks.session_folder = [] { return std::string("/session"); };
    hooks.load_feel = [&](st::SyncFeel& f) { return have ? (f = stored, true) : false; };
    hooks.save_feel = [&](const st::SyncFeel& f) { stored = f, have = true; };
    r.c = std::make_unique<SyncTracksController>(r.edit, hooks,
                                                 [s = r.script](std::string&) { return std::make_unique<ScriptedRunner>(s); });
    r.c->open();
    CHECK(r.c->preset() == "natural");
    r.c->setPreset("loose");
    CHECK(have && stored.tolerance_ms == 10.0);
    r.c->setScanMs(40);
    CHECK(stored.scan_ms == 40.0);
    r.c->setPreset("tight");
    r.c->open();
    CHECK(r.c->preset() == "tight");
}

void the_session_tempo_is_a_step_of_its_own() {
    Rig r;
    CHECK(r.reach_preview());
    r.c->setSessionTempo();
    CHECK(std::fabs(r.doc.snapshot().settings.tempo.front().bpm - 124.0) < 0.5);
    CHECK(!r.c->canSetTempo() && r.c->notice().contains("124"));
    CHECK(r.doc.undo_label() != "Sync Tracks");  // the tempo is not part of Apply
    CHECK(r.c->canApply());
}

void opening_the_window_again_starts_empty() {
    Rig r;
    CHECK(r.reach_preview());
    r.c->open();
    CHECK(r.c->state() == "idle" && r.c->rows().isEmpty() && r.c->notice().isEmpty() && r.c->summary().isEmpty());
    CHECK(!r.c->canApply());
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

void the_qml_shows_what_the_controller_says() {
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
    QMetaObject::invokeMethod(o, "show");
    QObject* apply = find(o, "stApply");
    CHECK(apply != nullptr && !apply->property("available").toBool());  // nothing to apply yet
    CHECK(find(o, "stAnalyse") != nullptr && find(o, "stAnalyse")->property("available").toBool());
    QObject* caption = find(o, "stPresetCaption");
    CHECK(caption && caption->property("text").toString().startsWith("Natural: corrects only notes off by more than 5 ms"));
    QObject* adv = find(o, "stAdvancedRow");
    CHECK(adv && !adv->property("visible").toBool());  // folded until asked for
    r.c->setStrengthPercent(65);
    CHECK(caption && caption->property("text").toString().startsWith("Custom:"));
    CHECK(find(o, "stStrValue") && find(o, "stStrValue")->property("text").toString() == "65 %");
    r.c->setPreset("natural");
    r.script->hang = true;
    r.c->analyse();
    QObject* bar = find(o, "stProgressBar");
    CHECK(bar && bar->property("indeterminate").toBool());  // before the first line
    r.c->pollNow();
    CHECK(bar && !bar->property("indeterminate").toBool() &&
          std::fabs(bar->property("fraction").toDouble() - 1.0 / 3.0) < 1e-9);
    r.c->pollNow();
    CHECK(bar && std::fabs(bar->property("fraction").toDouble() - 2.0 / 3.0) < 1e-9);
    r.c->cancel();
    CHECK(r.wait_while("analysing") && r.c->state() == "idle");
    r.script->hang = false;
    CHECK(r.reach_preview());
    CHECK(apply && apply->property("available").toBool());
    QObject* rows = find(o, "stRows");
    CHECK(rows != nullptr && rows->property("count").toInt() == 3);
    QObject* totals = find(o, "stTotals");
    CHECK(totals && totals->property("text").toString().startsWith("1 track moves"));
    QObject* setTempo = find(o, "stSetTempo");
    CHECK(setTempo && setTempo->property("available").toBool());
    r.c->apply();
    CHECK(apply && !apply->property("available").toBool());
    QObject* held = find(o, "stNoticeText");
    CHECK(held != nullptr && held->property("text").toString().startsWith("Synced 1 track"));
    delete o;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    analyse_shows_one_row_per_track_and_asks_the_runner_for_the_session();
    apply_is_one_undo_step_and_undo_restores_the_session();
    an_edit_after_the_analysis_refuses_apply_and_says_so();
    an_unrelated_edit_still_applies_with_fresh_ids();
    an_id_taken_while_the_plan_was_built_is_never_reused();
    cancel_changes_nothing();
    a_failed_analysis_is_held_and_leaves_the_session_alone();
    a_session_without_a_folder_is_refused();
    a_track_reference_goes_to_the_runner_by_id();
    the_feel_defaults_to_natural_and_goes_to_the_runner();
    the_last_feel_is_kept_through_the_hooks();
    the_session_tempo_is_a_step_of_its_own();
    opening_the_window_again_starts_empty();
    the_qml_shows_what_the_controller_says();
    if (failures == 0) std::printf("test_ui_sync_tracks_window: all passed\n");
    return failures == 0 ? 0 : 1;
}
