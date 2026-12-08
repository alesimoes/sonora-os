// SPDX-License-Identifier: GPL-3.0-or-later
//
// A fader the volume lane is playing. In Read, Touch and Latch a Volume lane
// with points, not the document's static gain, is what the engine plays
// (ADR-0027 §3), so the fader shows the lane and says so: a cap parked at the
// static while the level moves is a fader that looks broken. A value set by
// hand that would not be heard is refused with the way out, never saved
// quietly. Touch and Latch rides are the exception: the hand plays while it
// holds, and a Latch ride goes on playing until the roll stops. A ride over
// a lane is saved only in that lane: with the transport stopped it changes
// nothing, and says so.
//
// Trim and Write/Trim are not here: there the fader is the trim fader.
#include <string>

#include "automation_edit.h"
#include "mix_model.h"
#include "session_model.h"

namespace sonora::ui {

namespace {

bool plays_lane(const QString& mode) {
    return mode == QLatin1String("Read") || mode == QLatin1String("Touch") ||
           mode == QLatin1String("Latch");
}

}  // namespace

bool MixModel::playedGain(int track, const QString& mode, float& db) const {
    if (!plays_lane(mode)) return false;
    const auto& tracks = session_.controller().snapshot().edit->tracks;
    if (track < 0 || track >= static_cast<int>(tracks.size())) return false;
    const model::TrackEdit& edit = *tracks[static_cast<std::size_t>(track)];
    const TransportOverlay& t = session_.transportOverlay();
    if (mode == QLatin1String("Latch") && t.rolling) {
        const auto held = latched_db_.find(edit.id);
        if (held != latched_db_.end()) {
            db = held->second;
            return true;
        }
    }
    const model::AutomationLane* lane = edit.lane(model::AutomationParam::Volume);
    if (lane == nullptr || lane->points.empty()) return false;
    const model::Frames at = t.rolling ? t.playhead : session_.controller().selection().insertion;
    db = lane_value_at(lane, at, session_.stripGain(track));
    return true;
}

void MixModel::refreshFaderLanes() {
    // A Latch ride ends with its roll, and with its mode.
    if (!session_.transportOverlay().rolling) latched_db_.clear();
    const QStringList modes = session_.automationModes();
    QList<bool> lanes;
    QList<qreal> gains;
    for (int i = 0; i < modes.size(); ++i) {
        if (modes[i] != QLatin1String("Latch")) latched_db_.erase(session_.trackId(i));
        float db = 0.0f;
        const bool plays = playedGain(i, modes[i], db);
        lanes << plays;
        gains << (plays ? qreal(db) : 0.0);
    }
    if (lanes == fader_lanes_ && gains == fader_lane_gains_) return;
    fader_lanes_ = lanes;
    fader_lane_gains_ = gains;
    emit faderLanesChanged();
}

void MixModel::latch(int track, float db) {
    if (writes(track) && session_.automationModes().value(track) == QLatin1String("Latch")) {
        latched_db_[session_.trackId(track)] = db;
    }
}

void MixModel::sayNotWritten(int track) {
    const std::string name = session_.trackNames().value(track).toStdString();
    session_.reportEdit(false, name +
                                   ": volume automation controls this fader and the move was "
                                   "not written, so nothing was saved; play to write it, or set "
                                   "its mode to Off");
}

bool MixModel::readOwnsFader(int track) const {
    const QString mode = session_.automationModes().value(track);
    float db = 0.0f;
    return mode == QLatin1String("Read") && playedGain(track, mode, db);
}

bool MixModel::refuseFaderEdit(int track) {
    const QString mode = session_.automationModes().value(track);
    float db = 0.0f;
    if (!playedGain(track, mode, db)) return false;
    const std::string name = session_.trackNames().value(track).toStdString();
    const std::string way_out =
        mode == QLatin1String("Read")
            ? "set its mode to Off to move the fader, or to Trim to offset it"
            : "drag the fader to write it, or set its mode to Off";
    session_.reportEdit(false, name + ": volume automation controls this fader (" +
                                   mode.toStdString() + "); " + way_out);
    return true;
}

}  // namespace sonora::ui
