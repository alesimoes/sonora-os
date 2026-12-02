// SPDX-License-Identifier: GPL-3.0-or-later
//
// "sync-tracks-drums": the Sync Tracks window with Align drums on (Phase 2,
// design 18.8), over a scripted analyser: the kit list proposed and waiting
// to be confirmed (a reverb return listed unticked), three tempo windows,
// two run-overs (one fixed, one too close) and the kit figures, with the
// per-track table under it. The numbers are invented for the picture:
// nothing here measures any audio. Captured at 1080 px, it must not overflow.
#ifdef SONORA_UI_SYNC_TRACKS
#include <QQmlComponent>
#include <QQuickItem>
#include <QVariantMap>
#include <cstdio>
#include <memory>

#include "screenshot_scene.h"
#include "sync_tracks_controller.h"
#include "timeline_document.h"

namespace sonora::ui {
namespace {

namespace st = sonora::ui_sync_tracks;
constexpr model::Frames kRate = 48000;
constexpr int kTracks = 8;

struct ScriptedRunner final : st::SyncJobRunner {
    st::SyncJobOutcome outcome;
    explicit ScriptedRunner(st::SyncJobOutcome o) : outcome(std::move(o)) {}
    bool start(const st::SyncJobRequest&, std::string&) override { return true; }
    bool poll(st::SyncJobProgress&, st::SyncJobOutcome& out) override {
        out = outcome;
        return true;
    }
    void cancel() override {}
};

const char* const kNames[kTracks] = {"Kick", "Snare", "Hat", "Tom", "OH L", "OH R", "Drum Verb", "Bass DI"};
const char* const kRoles[6] = {"kick", "snare", "hat", "tom", "overhead", "overhead"};

struct Host {
    ModelDocument doc{make_empty_session(kTracks, 48000)};
    EditController edit{doc};
    std::unique_ptr<SyncTracksController> controller;

    model::Id track_id(int i) const { return doc.snapshot().edit->tracks[std::size_t(i)]->id; }

    void fill_tracks() {
        for (int t = 0; t < kTracks; ++t) {
            std::string why;
            model::SetTrackName n;
            n.track = track_id(t);
            n.name = kNames[t];
            doc.submit(n, why);
            model::AddSource src;
            src.source.id = doc.reserve_id();
            src.source.path = std::string("Audio Files/") + kNames[t] + ".wav";
            src.source.channels = 1;
            src.source.length = 90 * kRate;
            doc.submit(src, why);
            model::PlaceRegion p;
            p.playlist = doc.snapshot().edit->tracks[std::size_t(t)]->active_playlist;
            p.region.id = doc.reserve_id();
            p.region.name = kNames[t];
            p.region.position = kRate;
            p.region.source_offset = kRate;
            p.region.length = 80 * kRate;
            p.region.channels.push_back({src.source.id, 0});
            doc.submit(p, why);
        }
    }

    analyze::SyncUnit unit(const char* name, int track, bool reference) const {
        analyze::SyncUnit u;
        u.name = name;
        u.track_ids = {track_id(track)};
        u.reference = reference;
        u.confidence = reference ? 1.0 : 0.88;
        if (!reference) {
            u.applied = true;
            analyze::SyncSegment seg;
            seg.offset = static_cast<std::int64_t>(6.2 * kRate / 1000.0);
            seg.confidence = 0.88;
            u.segments.push_back(seg);
        }
        return u;
    }

    st::SyncJobOutcome report() const {
        st::SyncJobOutcome o;
        o.kind = st::SyncJobOutcome::Kind::Done;
        auto& r = o.report;
        r.sample_rate = std::uint32_t(kRate);
        r.frames = 85 * kRate;
        r.reference_mode = "auto";
        r.tempo_found = true;
        r.bpm = 110.4;
        r.bpm_confidence = 0.9;
        r.session_bpm = 120.0;
        r.key = "E minor";
        r.key_confidence = 0.7;
        analyze::SyncUnit drums = unit("Drums", 0, true);
        for (int i = 1; i < 6; ++i) drums.track_ids.push_back(track_id(i));
        r.units.push_back(drums);
        r.units.push_back(unit("Bass DI", 7, false));
        r.has_phase2 = true;
        auto& p = r.phase2;
        for (int i = 0; i < 6; ++i) p.tracks.push_back({track_id(i), kRoles[i], true, 0});
        p.backbone_hits = 312;
        p.ghost_hits = 47;
        p.scatter_ms = 8.4;
        const auto bar = [](double bars, double bpm) { return std::int64_t(bars * 4 * 60.0 / bpm * kRate); };
        const std::int64_t f24 = bar(24, 109.8), f32 = f24 + bar(8, 110.9), f40 = f32 + bar(8, 111.6);
        p.windows = {{1, 24, 0, f24, 109.8, 0.92, 190}, {25, 32, f24, f32, 110.9, 0.81, 62},
                     {33, 40, f32, f40, 111.6, 0.86, 64}};
        for (std::int64_t f = 0; f < f40; f += kRate / 2) p.beats.push_back(f);
        p.kit = {"minimal", 9, 412, 24.6, 0, 0.4, 0.08, 1.3};
        p.runovers = {{bar(11, 109.8) + bar(0.5, 109.8), 12, 3, "runover", true, 41.0, 136.6, "fixed"},
                      {f24 + bar(3.25, 110.9), 28, 2, "runover", false, 12.0, 135.2, "too_close"}};
        p.tempo_entries = {{0, 109.8, {{4, 4}}}, {f24, 110.9, {{4, 4}}}, {f32, 111.6, {{4, 4}}}};
        return o;
    }

    void build() {
        fill_tracks();
        SyncTracksController::Hooks hooks;
        hooks.session_folder = [] { return std::string("/session"); };
        const st::SyncJobOutcome out = report();
        controller = std::make_unique<SyncTracksController>(
            edit, hooks, [out](std::string&) { return std::make_unique<ScriptedRunner>(out); });
    }
};

void show_window(ShotContext& c) {
    auto* host = new Host;
    host->build();
    QQmlComponent comp(c.view.engine(), QUrl(QStringLiteral("qrc:/sonora/qml/SyncTracksWindow.qml")));
    QVariantMap props;
    props.insert(QStringLiteral("controller"), QVariant::fromValue(static_cast<QObject*>(host->controller.get())));
    QObject* o = comp.createWithInitialProperties(props);
    auto* window = qobject_cast<QQuickItem*>(o);
    if (window == nullptr) {
        std::fprintf(stderr, "sonora-ui: sync tracks drums scene: %s\n", qPrintable(comp.errorString()));
        delete o;
        return;
    }
    window->setParent(c.view.rootObject());
    window->setParentItem(c.view.rootObject());
    QMetaObject::invokeMethod(window, "show");
    host->controller->drums().setAlignDrums(true);
    host->controller->analyse();
}

const ShotRegistrar drums{[] {
    ShotScene s;
    s.name = QStringLiteral("sync-tracks-drums");
    s.take = false;
    s.apply = [](ShotContext& c) { show_window(c); };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
#endif
