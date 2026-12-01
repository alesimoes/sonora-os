// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sync Tracks window (ADR-0353) in three states over a scripted analyser:
// "sync-tracks-idle" (settings, Analyse waiting), "sync-tracks-running" (the
// bar part-way, Cancel live) and "sync-tracks-preview" (twelve tracks of a
// band, one reference group, Apply enabled). The session is a document of its
// own with twelve named tracks, and the numbers are invented for the picture:
// nothing here measures any audio.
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

struct Script {
    st::SyncJobOutcome outcome;
    bool hang = false;
};

struct ScriptedRunner final : st::SyncJobRunner {
    std::shared_ptr<Script> script;
    explicit ScriptedRunner(std::shared_ptr<Script> s) : script(std::move(s)) {}
    bool start(const st::SyncJobRequest&, std::string&) override { return true; }
    bool poll(st::SyncJobProgress& p, st::SyncJobOutcome& out) override {
        p.known = true;
        p.step = 5;
        p.steps = 8;
        if (script->hang) return false;
        out = script->outcome;
        return true;
    }
    void cancel() override {}
};

const char* const kNames[12] = {"Kick", "Snare", "Hat", "Tom", "OH L", "OH R",
                                "Bass DI", "Gtr L", "Gtr R", "Keys", "Lead Vox", "Vox Dbl"};

struct Host {
    ModelDocument doc{make_empty_session(12, 48000)};
    EditController edit{doc};
    std::shared_ptr<Script> script = std::make_shared<Script>();
    std::unique_ptr<SyncTracksController> controller;

    model::Id track_id(int i) const { return doc.snapshot().edit->tracks[std::size_t(i)]->id; }

    // Four butting 4 s regions of one long source on every track.
    void fill_tracks() {
        for (int t = 0; t < 12; ++t) {
            std::string why;
            model::SetTrackName n;
            n.track = track_id(t);
            n.name = kNames[t];
            doc.submit(n, why);
            model::AddSource src;
            src.source.id = doc.reserve_id();
            src.source.path = std::string("Audio Files/") + kNames[t] + ".wav";
            src.source.channels = 1;
            src.source.length = 30 * kRate;
            doc.submit(src, why);
            for (int r = 0; r < 4; ++r) {
                model::PlaceRegion p;
                p.playlist = doc.snapshot().edit->tracks[std::size_t(t)]->active_playlist;
                p.region.id = doc.reserve_id();
                p.region.name = "R" + std::to_string(r);
                p.region.position = kRate + model::Frames(r) * 4 * kRate;
                p.region.source_offset = p.region.position;
                p.region.length = 4 * kRate;
                p.region.channels.push_back({src.source.id, 0});
                doc.submit(p, why);
            }
        }
    }

    // One piece per offset (ms); a join (a cut with a crossfade) between them.
    analyze::SyncUnit moving(const char* name, int track, std::vector<double> ms, double conf) const {
        static const double joins_s[3] = {6.1, 10.3, 14.2};
        analyze::SyncUnit u;
        u.name = name;
        u.track_ids = {track_id(track)};
        u.applied = true;
        u.confidence = conf;
        for (std::size_t i = 0; i < ms.size(); ++i) {
            const auto offset = static_cast<std::int64_t>(ms[i] * kRate / 1000.0);
            const auto at = static_cast<std::int64_t>(joins_s[i == 0 ? 0 : i - 1] * kRate);
            analyze::SyncSegment seg;
            seg.offset = offset;
            seg.start = i == 0 ? 0 : at - offset;
            seg.confidence = conf;
            u.segments.push_back(seg);
            if (i == 0) continue;
            analyze::SyncJoin j;
            j.at = at;
            j.left_offset = u.segments[i - 1].offset;
            j.right_offset = offset;
            j.crossfade = kRate / 50;
            j.shape = analyze::SyncFade::linear;
            j.level_db = -0.4 - 0.3 * double(i);
            u.joins.push_back(j);
        }
        return u;
    }

    analyze::SyncUnit left_alone(const char* name, int track, const char* why, double conf) const {
        analyze::SyncUnit u;
        u.name = name;
        u.track_ids = {track_id(track)};
        u.reason = why;
        u.confidence = conf;
        return u;
    }

    st::SyncJobOutcome report() const {
        st::SyncJobOutcome o;
        o.kind = st::SyncJobOutcome::Kind::Done;
        auto& r = o.report;
        r.sample_rate = std::uint32_t(kRate);
        r.frames = 200 * kRate;
        r.reference_mode = "auto";
        r.tempo_found = true;
        r.bpm = 120.4;
        r.bpm_confidence = 0.86;
        r.session_bpm = 118.0;
        r.key = "D minor";
        r.key_confidence = 0.74;
        for (int i = 0; i < 8; ++i) r.beats.push_back(std::int64_t(double(i) * kRate * 60.0 / 120.4));
        analyze::SyncUnit drums;
        drums.name = "Drums";
        for (int i = 0; i < 6; ++i) drums.track_ids.push_back(track_id(i));
        drums.reference = true;
        drums.confidence = 1.0;
        r.units.push_back(drums);
        r.units.push_back(moving("Bass DI", 6, {7.3, 11.8, 4.2}, 0.91));
        r.units.push_back(moving("Gtr L", 7, {-12.4, -9.1}, 0.84));
        r.units.push_back(moving("Gtr R", 8, {14.0, 10.6, 12.3, 8.9}, 0.78));
        r.units.push_back(moving("Keys", 9, {-5.2, -3.8}, 0.66));
        r.units.push_back(left_alone("Lead Vox", 10, "low confidence (0.31)", 0.31));
        r.units.push_back(left_alone("Vox Dbl", 11, "too few attacks to match (2 onsets)", 0.12));
        return o;
    }

    void build() {
        fill_tracks();
        script->outcome = report();
        SyncTracksController::Hooks hooks;
        hooks.session_folder = [] { return std::string("/session"); };
        auto s = script;
        controller = std::make_unique<SyncTracksController>(
            edit, hooks, [s](std::string&) { return std::make_unique<ScriptedRunner>(s); });
    }
};

void show_window(ShotContext& c, bool hang, bool analyse) {
    auto* host = new Host;
    host->build();
    host->script->hang = hang;
    QQmlComponent comp(c.view.engine(), QUrl(QStringLiteral("qrc:/sonora/qml/SyncTracksWindow.qml")));
    QVariantMap props;
    props.insert(QStringLiteral("controller"),
                 QVariant::fromValue(static_cast<QObject*>(host->controller.get())));
    QObject* o = comp.createWithInitialProperties(props);
    auto* window = qobject_cast<QQuickItem*>(o);
    if (window == nullptr) {
        std::fprintf(stderr, "sonora-ui: sync tracks scene: %s\n", qPrintable(comp.errorString()));
        delete o;
        return;
    }
    window->setParent(c.view.rootObject());
    window->setParentItem(c.view.rootObject());
    QMetaObject::invokeMethod(window, "show");
    // Idle shows the Advanced fold open, so the shot carries every control.
    if (!analyse)
        if (QObject* adv = window->findChild<QObject*>(QStringLiteral("stAdvancedRow"))) adv->setProperty("visible", true);
    if (analyse) host->controller->analyse();
}

ShotScene scene(const char* name, bool hang, bool analyse) {
    ShotScene s;
    s.name = QString::fromLatin1(name);
    s.take = false;
    s.apply = [hang, analyse](ShotContext& c) { show_window(c, hang, analyse); };
    return s;
}

const ShotRegistrar idle{scene("sync-tracks-idle", false, false)};
const ShotRegistrar running{scene("sync-tracks-running", true, true)};
const ShotRegistrar preview{scene("sync-tracks-preview", false, true)};

}  // namespace
}  // namespace sonora::ui
#endif
