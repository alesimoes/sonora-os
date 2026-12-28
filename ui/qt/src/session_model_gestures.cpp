// SPDX-License-Identifier: GPL-3.0-or-later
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

namespace sonora::ui {

using namespace model;

// --- Edit window ---

void SessionModel::setViewport(qreal width, qreal height) {
    ctl_.set_viewport(width, height);
    sync();
}

void SessionModel::viewportResized(qreal width, qreal height) {
    ctl_.set_viewport(width, height);
    if (viewport_sync_pending_) return;
    viewport_sync_pending_ = true;
    QMetaObject::invokeMethod(
        this,
        [this]() {
            viewport_sync_pending_ = false;
            sync();
        },
        Qt::QueuedConnection);
}

void SessionModel::edgeScroll(qreal x, qreal y) {
    if (ctl_.edge_scroll(x, y)) sync();
}

void SessionModel::press(qreal x, qreal y) {
    if (ctl_.view_press(x, y)) return;   // the Zoomer selects and edits nothing
    releaseMarker();
    std::string why;
    const bool ok = ctl_.press(x, y, why);
    markPress(Drag::Kind::None);
    if (ctl_.drag().kind == Drag::Kind::Swipe) setTrackRefusal(QString());
    // A sub-mode's refusal (Stretch on a clip's left half, Object in Shuffle)
    // is held: the 2.5 s status line is gone before the hand is off the mouse.
    if (!ok && !why.empty() && ctl_.sub_mode_active()) emit heldNotice(q(why));
    run(ok, why);
    if (ctl_.take_spot_request() != kNoId) askSpot();
}

bool SessionModel::askSpot() {
    std::string why;
    const Region* r = ctl_.selected_region(why);
    if (r == nullptr) return run(false, "select a region to spot");
    emit spotRequested(q(r->name), q(format_time(main_fmt_, r->position, ctl_.snapshot().settings)));
    return true;
}

// A press that begins a time selection marks its point (ADR-0387 section 7);
// one that picks up a clip leaves the mark where it was.
void SessionModel::markPress(Drag::Kind before) {
    const Drag& d = ctl_.drag();
    if (d.kind == Drag::Kind::Range && before != Drag::Kind::Range && d.mode == Drag::Mode::None) {
        ctl_.set_mark(d.press_frame);
    }
}

void SessionModel::drag(qreal x, qreal y) {
    if (ctl_.view_move(x, y, 0)) return;
    const Drag::Kind before = ctl_.drag().kind;
    ctl_.move(x, y);
    markPress(before);
    sync();
}

void SessionModel::release(qreal x, qreal y) {
    if (ctl_.view_release(x, y, ctl_.drag_alt())) {
        sync();
        return;
    }
    std::string why;
    const bool swipe = ctl_.drag().kind == Drag::Kind::Swipe;
    const bool crossfade = ctl_.drag().kind == Drag::Kind::Crossfade;
    const bool moded = ctl_.drag().mode != Drag::Mode::None;
    // A clip or range dropped on a track that cannot take it (ADR-0375): the
    // operator is told why it went back, held, not on the 2.5 s line.
    const bool moving = ctl_.drag().kind == Drag::Kind::Move;
    // A click on the gain line is a click under it (edit_clip_gain_drag.cpp).
    const bool line_click = ctl_.drag().kind == Drag::Kind::ClipGain && !ctl_.drag().moved;
    // One member that cannot take the group's trim or fade refuses them all.
    const bool linked = ctl_.drag().linked.size() > 1;
    const bool ok = ctl_.release(x, y, why);
    if (line_click && ctl_.selection().region == kNoId && !ctl_.selection().has_range()) {
        ctl_.set_mark(ctl_.selection().insertion);
    }
    if ((crossfade || moded || moving || linked) && !ok && !why.empty()) emit heldNotice(q(why));
    // A swipe's refusal, and the note that a join stayed a cut, are held with
    // the other track refusals; the gesture is over, so the status line would
    // be gone before it could be read.
    if (swipe) {
        setTrackRefusal(q(why));
        if (ok) why.clear();
    }
    run(ok, why);
}

void SessionModel::doubleClick(qreal x, qreal y) {
    // The window sends this in place of the second press: a second zoom.
    if (ctl_.view_press(x, y)) return;
    const Hit h = ctl_.hit(x, y);
    // The press before it picked the region up only as a Grabber does, so
    // a Selector double-click, which selects time, names nothing.
    if (h.region == kNoId || h.region != ctl_.selection().region) return;
    std::string why;
    const Region* r = ctl_.selected_region(why);
    if (r != nullptr) emit nameRequested(-1, q(r->name));
}

QVariantList SessionModel::pickRegionAt(qreal x, qreal y) {
    if (ctl_.drag().kind != Drag::Kind::None) return {};
    const Hit h = ctl_.hit(x, y);
    if (h.region == kNoId || h.zone == HitZone::TakeLane) return {};
    const auto& tracks = ctl_.snapshot().edit->tracks;
    if (tracks[static_cast<std::size_t>(h.track)]->kind != model::TrackKind::Audio) return {};
    const bool held = ctl_.selection_holds(h.region, h.track, ctl_.view().frame_at(x));
    if (!held && !pickRegion(h.region)) return {};
    return {h.track, QString::number(static_cast<qulonglong>(h.region))};
}

bool SessionModel::pickRegion(Id region) {
    if (!ctl_.select_region(region)) return false;
    sync();
    return true;
}

void SessionModel::wheel(qreal x, qreal dx, qreal dy, bool shift, bool ctrl) {
    if (ctrl) {
        ctl_.zoom_by(dy > 0 ? 1.0 / 1.25 : 1.25, x);
    } else if (shift || std::abs(dx) > std::abs(dy)) {
        ctl_.scroll_by(-(shift ? dy : dx), 0);
    } else {
        ctl_.scroll_by(0, -dy);
    }
    sync();
}

void SessionModel::rulerClick(qreal x) {
    releaseMarker();
    ctl_.set_insertion(ctl_.view().frame_at(x));
    ctl_.set_mark(ctl_.selection().insertion);
    sync();
}

void SessionModel::selectTrack(int index) {
    ctl_.select_track(index);
    sync();
}

QList<int> SessionModel::selectedTracks() const {
    QList<int> out;
    for (const int i : ctl_.chosen_tracks()) out << i;
    return out;
}

QList<int> SessionModel::selectedTracksFor(int track) const {
    const QList<int> all = selectedTracks();
    return all.contains(track) ? all : QList<int>{track};
}

void SessionModel::inputClick(int track, int modifiers) {
    std::string why;
    const auto& tracks = ctl_.snapshot().edit->tracks;
    const int n = static_cast<int>(tracks.size());
    const bool alt = (modifiers & Qt::AltModifier) != 0;
    const bool shift = (modifiers & Qt::ShiftModifier) != 0;
    // A plain click, or one on a track with no input: the toggle's own
    // refusal says why, rather than a group silently skipping the track.
    if ((!alt && !shift) || track < 0 || track >= n ||
        tracks[static_cast<std::size_t>(track)]->kind != model::TrackKind::Audio) {
        run(ctl_.toggle_input_monitor(track, why), why);
        return;
    }
    const QList<bool> now = inputMonitors();
    const bool on = !now[track];
    QList<int> targets;
    if (shift) {
        targets = selectedTracksFor(track);
    } else {
        for (int i = 0; i < n; ++i) targets << i;
    }
    for (int i : targets) {
        if (now[i] == on || tracks[static_cast<std::size_t>(i)]->kind != model::TrackKind::Audio)
            continue;
        if (!run(ctl_.toggle_input_monitor(i, why), why)) return;
    }
}

void SessionModel::toggleAutolanes(int track) {
    std::string why;
    run(ctl_.toggle_autolanes(track, why), why);
}

void SessionModel::cycleGrid() {
    ctl_.set_grid(next_grid_value(ctl_.grid()));
    sync();
}

void SessionModel::cycleNudge() {
    ctl_.nudge_controller().advance();
    sync();
}

QStringList SessionModel::gridValues() const {
    QStringList out;
    GridValue g = GridValue::Bar;
    do {
        out << QString::fromLatin1(grid_value_name(g));
        g = next_grid_value(g);
    } while (g != GridValue::Bar);
    return out;
}

QStringList SessionModel::nudgeValues() const {
    QStringList out;
    NudgeValue v = NudgeValue::FollowGrid;
    do {
        out << QString::fromLatin1(nudge_value_name(v));
        v = next_nudge_value(v);
    } while (v != NudgeValue::FollowGrid);
    return out;
}

void SessionModel::setGridValue(const QString& name) {
    GridValue g = GridValue::Bar;
    do {
        if (name == QLatin1String(grid_value_name(g))) {
            ctl_.set_grid(g);
            sync();
            return;
        }
        g = next_grid_value(g);
    } while (g != GridValue::Bar);
}

void SessionModel::setNudgeValue(const QString& name) {
    NudgeValue v = NudgeValue::FollowGrid;
    do {
        if (name == QLatin1String(nudge_value_name(v))) {
            ctl_.set_nudge_value(v);
            sync();
            return;
        }
        v = next_nudge_value(v);
    } while (v != NudgeValue::FollowGrid);
}

void SessionModel::peaksReady() {
    for (SceneItem* item : items_) item->markDirty(kDirtyPeaks);
}

void SessionModel::cycleFadeShape() {
    ctl_.set_fade_shape(next_fade_shape(ctl_.fade_shape()));
    sync();
}

void SessionModel::cycleCrossfadeShape() {
    ctl_.set_crossfade_shape(next_fade_shape(ctl_.crossfade_shape()));
    sync();
}

void SessionModel::cycleMainCounter() {
    // Bars|Beats -> Min:Secs -> Timecode -> Samples, as the counter's
    // format menu runs; the sub counter shows Min:Secs, or Bars|Beats when
    // the main one already does.
    switch (main_fmt_) {
        case TimeFormat::BarsBeats: setCounterFormat(TimeFormat::MinSec); break;
        case TimeFormat::MinSec: setCounterFormat(TimeFormat::Timecode); break;
        case TimeFormat::Timecode: setCounterFormat(TimeFormat::Samples); break;
        case TimeFormat::Samples: setCounterFormat(TimeFormat::BarsBeats); break;
    }
}

void SessionModel::setCounterFormat(TimeFormat main) {
    main_fmt_ = main;
    sub_fmt_ = main_fmt_ == TimeFormat::MinSec ? TimeFormat::BarsBeats : TimeFormat::MinSec;
    main_counter_.clear();
    updateCounters(true);
    emit selectionChanged();
    emit eventListChanged();
    emit markersChanged();   // the Memory Locations window shows the main counter's format
}

bool SessionModel::enterCounter(const QString& text) {
    if (overlay_.recording) {
        return run(false, "a take is running: stop it before locating");
    }
    Frames at = 0;
    std::string why;
    if (!parse_time(main_fmt_, text.toStdString(), ctl_.snapshot().settings, at, why)) {
        return run(false, why);
    }
    ctl_.locate_to(at);
    ctl_.set_mark(ctl_.selection().insertion);
    return run(true, why);
}

void SessionModel::setWindow(const QString& w) {
    if (w == window_ || (w != QStringLiteral("edit") && w != QStringLiteral("mix"))) return;
    window_ = w;
    layouts_.setView(w);
    emit windowChanged();
}

}  // namespace sonora::ui
