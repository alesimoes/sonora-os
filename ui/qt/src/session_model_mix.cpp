// SPDX-License-Identifier: GPL-3.0-or-later
#include "fine_peak_source.h"
#include "fine_wave_cache.h"
#include "session_model.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTimer>
#include <QVariantMap>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

#include "fader_taper.h"
#include "scene_item.h"
#include "timeline_scene_autolane.h"
#include "edit_clipboard.h"
#include "session_files.h"
#include "sonora/api/consolidate_argument.h"
#include "sonora/api/messages.h"
#include "sonora/api/render.h"
#include "sonora/command.h"
#include "sonora/model/render_in_place.h"
#include "sonora/model/session_file.h"
#include "sonora/model/session_template.h"
#include "transport_model.h"
#include "session_model_support.h"
// ui/conductor/qt (ADR-0140) is configured only in the Linux build; the
// portable one compiles this file without it and says so on the ruler.
#if __has_include("conductor_ruler_edit.h")
#include "conductor_ruler_edit.h"
#define SONORA_UI_CONDUCTOR_EDIT 1
#endif

namespace sonora::ui {

using namespace model;

// --- Mix window ---

qreal SessionModel::faderPosition(qreal db) const {
    return fader_position_from_db(static_cast<float>(db));
}

QString SessionModel::gainText(qreal db) const { return q(sonora::ui::gain_text(static_cast<float>(db))); }

QString SessionModel::panText(qreal pan) const { return q(sonora::ui::pan_text(static_cast<float>(pan))); }

void SessionModel::faderDrag(int track, qreal dy, qreal travel, bool fine, int modifiers) {
    const float now = stripGain(track);
    setGain(track, fader_drag(now, static_cast<float>(dy), static_cast<float>(travel), fine),
            modifiers);
}

float SessionModel::stripGain(int track) const {
    const model::Snapshot& s = ctl_.snapshot();
    if (track < 0) return s.mix.bus.gain_db;
    const model::TrackMix* m = strip_mix(s, track);
    return m != nullptr ? m->gain_db : 0.0f;
}

model::Id SessionModel::trackId(int track) const {
    const auto& tracks = ctl_.snapshot().edit->tracks;
    if (track < 0 || track >= static_cast<int>(tracks.size())) return kNoId;
    return tracks[static_cast<std::size_t>(track)]->id;
}

int SessionModel::trackIndex(model::Id id) const {
    const auto& tracks = ctl_.snapshot().edit->tracks;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        if (tracks[i]->id == id) return static_cast<int>(i);
    }
    return -1;
}

float SessionModel::stripPan(int track) const {
    const model::TrackMix* m = strip_mix(ctl_.snapshot(), track);
    return m != nullptr ? m->pan : 0.0f;
}

void SessionModel::resetGain(int track, int modifiers) { setGain(track, 0.0, modifiers); }

void SessionModel::setGain(int track, qreal db, int modifiers) {
    std::string why;
    run(track < 0 ? ctl_.set_bus_gain(static_cast<float>(db), why)
                  : ctl_.set_gain(track, static_cast<float>(db), why, scopeFor(modifiers)),
        why);
}

void SessionModel::panDrag(int track, qreal dx, qreal width, int modifiers) {
    const model::TrackMix* m = strip_mix(ctl_.snapshot(), track);
    if (m == nullptr || width <= 0) return;
    const float now = m->pan;
    std::string why;
    run(ctl_.set_pan(track, pan_drag(now, static_cast<float>(dx), static_cast<float>(width)), why,
                     scopeFor(modifiers)),
        why);
}

void SessionModel::resetPan(int track, int modifiers) {
    std::string why;
    run(ctl_.set_pan(track, 0.0f, why, scopeFor(modifiers)), why);
}

bool SessionModel::toggleAlone(const QString& what, int track) {
    std::string why;
    if (what == QLatin1String("mute")) return run(ctl_.toggle_mute(track, why, GroupScope::Alone), why);
    if (what == QLatin1String("solo")) return run(ctl_.toggle_solo(track, why, GroupScope::Alone), why);
    why = "only mute and solo toggle one track alone here, not " + what.toStdString();
    return run(false, why);
}

bool SessionModel::inActiveGroup(int track) const {
    const model::Id id = trackId(track);
    if (id == kNoId) return false;
    for (const model::Group& g : ctl_.snapshot().edit->groups) {
        if (!g.active) continue;
        if (std::find(g.members.begin(), g.members.end(), id) != g.members.end()) return true;
    }
    return false;
}

// --- scene ---

void SessionModel::missingSourcesChanged() {
    for (SceneItem* item : items_) item->markContentDirty();
}

void SessionModel::buildTimeline(Scene& out, bool waves, double dpr) const {
    ViewState view = ctl_.view();
    view.missing_sources = missing_sources_;
    view.dpr = dpr;
    // Between the sample view and 64 frames a pixel, the waveform comes from
    // the samples (ADR-0377 §5).
    if (waves) fine_waves_->begin_build();
    const FinePeakSource peaks(peaks_, fine_waves_.get(), ctl_.sample_source(), dpr);
    build_timeline_scene(ctl_.snapshot(), view, ctl_.selection(), ctl_.drag(),
                         ctl_.grid_lines(), ctl_.grid(), peaks, out, ctl_.lane_selection(),
                         ctl_.sample_source(), /*hide_drag_lane=*/true, waves);
}

void SessionModel::buildDragLane(Scene& out) const {
    build_drag_lane_scene(ctl_.snapshot(), ctl_.view(), ctl_.selection(), ctl_.drag(), out);
}

void SessionModel::buildOverlay(std::vector<SceneRect>& out) const {
    build_timeline_overlay(ctl_.view(), ctl_.selection(), overlay_, out, &live_);
}

void SessionModel::buildRuler(TimeFormat fmt, double height, Scene& out) const {
    build_ruler_scene(fmt, ctl_.snapshot().settings, ctl_.view(), height, out);
}

void SessionModel::buildMarkerRuler(double height, Scene& out) const {
    const model::Id picked = ctl_.selected_marker();
    model::Frames end = 0;
    for (const model::Marker& m : ctl_.markers().markers) {
        model::Frames start = 0;
        if (m.id == picked) ctl_.marker_section(m, start, end);
    }
    build_marker_ruler_scene(ctl_.markers(), ctl_.view(), height, out, picked, end);
}

void SessionModel::buildConductorRuler(ConductorRuler kind, double height, Scene& out) const {
    build_conductor_ruler_scene(kind, ctl_.snapshot().settings, ctl_.view(), height, out);
}

// --- Tempo and Meter rulers (ADR-0140) ---

#ifdef SONORA_UI_CONDUCTOR_EDIT
namespace {
// "" on success, so the ruler clears its refusal; the view is refreshed then.
template <typename Edit>
QString conductor_result(Edit&& edit, const std::function<void()>& refresh) {
    std::string why;
    if (!edit(why)) return q(why.empty() ? std::string("the tempo map refused the edit") : why);
    refresh();
    return QString();
}
}  // namespace

QString SessionModel::conductorDragEnd(int mark, qreal dy, bool wholeBpm) {
    return conductor_result([&](std::string& why) {
        return conductor_edit::drag_end(ctl_, overlay_.recording, mark, dy, wholeBpm, why);
    }, [this] { sync(); });
}

QString SessionModel::conductorTypeTempo(int mark, const QString& text) {
    return conductor_result([&](std::string& why) {
        return conductor_edit::type_tempo(ctl_, overlay_.recording, mark, text.toStdString(), why);
    }, [this] { sync(); });
}

QString SessionModel::conductorRemove(int mark) {
    return conductor_result([&](std::string& why) {
        return conductor_edit::remove(ctl_, overlay_.recording, mark, why);
    }, [this] { sync(); });
}

QString SessionModel::conductorSetMeter(qreal x, int beats, int note) {
    return conductor_result([&](std::string& why) {
        if (beats < 1 || note < 1) {
            why = "choose a number of beats and a note value";
            return false;
        }
        return conductor_edit::set_meter(ctl_, overlay_.recording, x,
                                         static_cast<std::uint32_t>(beats),
                                         static_cast<std::uint32_t>(note), why);
    }, [this] { sync(); });
}
#else
namespace {
QString conductor_missing() {
    return QStringLiteral("editing on the ruler is not in this build; use Tempo… in the Edit menu");
}
}  // namespace

QString SessionModel::conductorDragEnd(int, qreal, bool) { return conductor_missing(); }
QString SessionModel::conductorTypeTempo(int, const QString&) { return conductor_missing(); }
QString SessionModel::conductorRemove(int) { return conductor_missing(); }
QString SessionModel::conductorSetMeter(qreal, int, int) { return conductor_missing(); }
#endif

}  // namespace sonora::ui
