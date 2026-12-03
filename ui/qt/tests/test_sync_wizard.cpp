// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sync Tracks window's steps (SyncWizard) on a scripted analyser: Setup
// to Review to Done without the drums, Back and Next; with Align drums on,
// the Drums step after the first analysis and "Confirm and analyse" running
// the second one on the confirmed kit (--kit), and only then Review; a kit
// confirmed after a run that only proposed it is never applied (the
// owner's "0 of 0 hits moved"); a setting changed after the analysis drops
// its results and lands on Setup; and in the QML, Apply absent before
// Review.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <cstdio>
#include <thread>

#include "edit_controller.h"
#include "register_types.h"
#include "sync_tracks_controller.h"
#include "sync_wizard.h"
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
    // As the analyser does: the drums' block only when they were asked for.
    bool poll(st::SyncJobProgress&, st::SyncJobOutcome& out) override {
        out = script->outcome;
        out.report.has_phase2 = script->seen.back().align_drums;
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
            src.source.path = "Audio Files/W" + std::to_string(t) + ".wav";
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
        script->outcome = outcome();
        SyncTracksController::Hooks hooks;
        hooks.session_folder = [] { return std::string("/session"); };
        auto s = script;
        c = std::make_unique<SyncTracksController>(
            edit, hooks, [s](std::string&) { return std::make_unique<ScriptedRunner>(s); });
        c->open();
    }

    model::Id track_id(int i) const { return doc.snapshot().edit->tracks[std::size_t(i)]->id; }
    SyncWizard& wiz() { return c->wizard(); }
    QString step() { return wiz().step(); }

    // The kick moves by a few ms; the kit is kick + snare.
    st::SyncJobOutcome outcome() const {
        st::SyncJobOutcome o;
        o.kind = st::SyncJobOutcome::Kind::Done;
        auto& r = o.report;
        r.sample_rate = std::uint32_t(kRate);
        r.frames = 10 * kRate;
        r.reference_mode = "auto";
        r.tempo_found = true;
        r.bpm = 110.0;
        r.bpm_confidence = 0.9;
        r.session_bpm = 110.0;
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
        p.windows = {{1, 4, 0, 8 * kRate, 110.0, 0.9, 32}};
        for (int k = 0; k < 16; ++k) p.beats.push_back(std::int64_t(k) * kRate / 2);
        p.kit = {"minimal", 2, 60, 2.5, 0, 0.2, 1.1};
        return o;
    }

    // Polls until the analysis ends; bounded by progress, not time.
    bool settle() {
        for (int i = 0; i < 1'000'000 && c->state() == "analysing"; ++i) {
            c->pollNow();
            std::this_thread::yield();
        }
        return c->state() == "preview";
    }
    bool analyse() {
        c->analyse();
        return settle();
    }
};

void without_the_drums_it_is_setup_review_done() {
    Rig r;
    CHECK(r.step() == "setup" && !r.wiz().canBack() && !r.wiz().drumsStep());
    CHECK(r.analyse());
    CHECK(r.step() == "review" && r.c->canApply() && r.c->applyBlocker().isEmpty());
    // Back keeps the report; Next returns to it while nothing changed.
    r.wiz().back();
    CHECK(r.step() == "setup" && r.wiz().canNext() && r.c->state() == "preview");
    r.wiz().next();
    CHECK(r.step() == "review" && !r.wiz().canNext());
    r.c->apply();
    CHECK(r.step() == "done" && r.wiz().doneText().startsWith("Synced 1 track"));
    CHECK(!r.wiz().canBack());
    r.c->open();
    CHECK(r.step() == "setup" && r.wiz().doneText().isEmpty());
}

void confirm_and_analyse_runs_the_second_analysis_on_the_kit() {
    Rig r;
    r.c->drums().setAlignDrums(true);
    CHECK(r.analyse());
    CHECK(r.script->seen.size() == 1 && r.script->seen[0].kit.empty());
    // The first run only proposed the kit: the Drums step, never Review.
    CHECK(r.step() == "drums" && !r.c->drums().analysedOnKit());
    CHECK(!r.c->applyBlocker().isEmpty());
    r.wiz().confirmAndAnalyse();
    CHECK(r.settle());
    CHECK(r.script->seen.size() == 2);
    const std::vector<std::uint64_t> kit{r.track_id(0), r.track_id(1)};
    CHECK(r.script->seen.back().align_drums && r.script->seen.back().kit == kit);
    CHECK(r.step() == "review" && r.c->drums().analysedOnKit() && r.c->applyBlocker().isEmpty());
    // Back to the kit and a tick: that report is no longer the kit's.
    r.wiz().back();
    CHECK(r.step() == "drums" && r.wiz().canNext());
    r.c->drums().setKitTicked(QString::number(r.track_id(2)), true);
    CHECK(r.step() == "drums" && !r.wiz().canNext() && !r.c->drums().analysedOnKit());
    r.wiz().confirmAndAnalyse();
    CHECK(r.settle() && r.script->seen.back().kit.size() == 3);
}

// The owner's case: the kit ticked and confirmed after a run that only
// proposed it showed "0 of 0 hits moved" and could be applied as if done.
void a_kit_confirmed_after_the_run_is_not_applied() {
    Rig r;
    r.c->drums().setAlignDrums(true);
    CHECK(r.analyse());
    r.c->drums().confirmKit();
    CHECK(r.step() == "drums");
    const auto revision = r.doc.snapshot().revision;
    r.c->apply();
    CHECK(r.doc.snapshot().revision == revision);
    CHECK(r.c->notice().contains(QStringLiteral("Analyse again")));
}

void a_setting_changed_after_the_analysis_drops_its_results() {
    Rig r;
    CHECK(r.analyse() && !r.c->rows().isEmpty());
    r.c->setPreset("tight");
    CHECK(r.c->state() == "idle" && r.c->rows().isEmpty() && r.c->summary().isEmpty());
    CHECK(r.step() == "setup" && !r.c->canApply() && r.c->notice().contains(QStringLiteral("Analyse again")));
    CHECK(r.analyse());
    r.c->setReference("grid");
    CHECK(r.c->state() == "idle" && r.c->rows().isEmpty() && r.step() == "setup");
    // The same choice again is no change.
    CHECK(r.analyse());
    r.c->setReference("grid");
    CHECK(r.c->state() == "preview" && r.step() == "review");
    // The drums' choices too, from Review.
    r.c->drums().setAlignDrums(true);
    CHECK(r.c->state() == "idle" && r.step() == "setup");
    CHECK(r.analyse());
    r.wiz().confirmAndAnalyse();
    CHECK(r.settle() && r.step() == "review");
    r.c->drums().setWriteTempoMap(true);
    CHECK(r.c->state() == "idle" && r.step() == "setup" && !r.c->drums().hasReport());
    CHECK(r.c->drums().windows().isEmpty() && r.c->drums().figures().isEmpty());
    const auto revision = r.doc.snapshot().revision;
    r.c->apply();
    CHECK(r.doc.snapshot().revision == revision);
}

QQuickItem* find(QQuickItem* it, const QString& name) {
    if (it->objectName() == name) return it;
    for (QQuickItem* c : it->childItems())
        if (QQuickItem* hit = find(c, name)) return hit;
    return nullptr;
}
bool shown(QQuickItem* root, const char* name) {
    QQuickItem* it = find(root, QString::fromLatin1(name));
    return it != nullptr && it->isVisible();
}

void the_qml_offers_apply_only_in_review() {
    Rig r;
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/SyncTracksWindow.qml")));
    QObject* o = comp.createWithInitialProperties(
        {{QStringLiteral("controller"), QVariant::fromValue(static_cast<QObject*>(r.c.get()))}});
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    auto* w = qobject_cast<QQuickItem*>(o);
    CHECK(w != nullptr);
    if (w == nullptr) return;
    QQuickWindow win;
    win.resize(1280, 1000);
    w->setParentItem(win.contentItem());
    QMetaObject::invokeMethod(w, "show");
    CHECK(shown(w, "stAnalyse") && shown(w, "stStepSetup") && !shown(w, "stApply") && !shown(w, "stBack"));
    QQuickItem* setupMark = find(w, QStringLiteral("stStep_setup"));
    CHECK(setupMark && setupMark->property("current").toBool());
    r.c->drums().setAlignDrums(true);
    CHECK(r.analyse());
    QCoreApplication::processEvents();
    CHECK(shown(w, "stStepDrums") && shown(w, "stKitList") && shown(w, "stConfirmAnalyse"));
    CHECK(!shown(w, "stApply") && !shown(w, "stRows") && !shown(w, "stDrumsPanel") && !shown(w, "stAnalyse"));
    // The step's primary, pressed: the analysis runs again on the kit.
    QMetaObject::invokeMethod(find(w, QStringLiteral("stConfirmAnalyse")), "clicked", Q_ARG(QVariant, QVariant()));
    CHECK(r.settle() && r.script->seen.size() == 2 && r.script->seen.back().kit.size() == 2);
    QCoreApplication::processEvents();
    QQuickItem* apply = find(w, QStringLiteral("stApply"));
    CHECK(shown(w, "stStepReview") && shown(w, "stDrumsPanel") && apply && apply->isVisible());
    CHECK(apply && apply->property("available").toBool());
    CHECK(shown(w, "stBack") && !shown(w, "stKitList"));
    // A setting changed: no stale result stays on screen.
    r.c->drums().setKitPreset("tight");
    QCoreApplication::processEvents();
    CHECK(shown(w, "stStepSetup") && !shown(w, "stApply") && !shown(w, "stStepReview"));
    QQuickItem* rows = find(w, QStringLiteral("stRows"));
    CHECK(rows && rows->property("count").toInt() == 0);
    delete o;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    without_the_drums_it_is_setup_review_done();
    confirm_and_analyse_runs_the_second_analysis_on_the_kit();
    a_kit_confirmed_after_the_run_is_not_applied();
    a_setting_changed_after_the_analysis_drops_its_results();
    the_qml_offers_apply_only_in_review();
    if (failures) std::fprintf(stderr, "%d check(s) failed\n", failures);
    return failures ? 1 : 0;
}
