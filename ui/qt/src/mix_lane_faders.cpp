// SPDX-License-Identifier: GPL-3.0-or-later
//
// The level a volume lane plays on a fader (ADR-0373). The lane is an offset
// in dB on the fader, in every mode but Off, so the cap stays the base and
// never follows the lane: the strip shows the effective level, the base plus
// the offset at the playhead (or the insertion point, stopped), as a tick
// beside the fader and as its readout.
#include <algorithm>

#include "automation_edit.h"
#include "mix_model.h"
#include "session_model.h"

namespace sonora::ui {

bool MixModel::playedGain(int track, const QString& mode, float& db) const {
    if (mode.isEmpty() || mode == QLatin1String("Off")) return false;
    const auto& tracks = session_.controller().snapshot().edit->tracks;
    if (track < 0 || track >= static_cast<int>(tracks.size())) return false;
    const model::TrackEdit& edit = *tracks[static_cast<std::size_t>(track)];
    const model::AutomationLane* lane = edit.lane(model::AutomationParam::Volume);
    if (lane == nullptr || lane->points.empty()) return false;
    const TransportOverlay& t = session_.transportOverlay();
    const model::Frames at = t.rolling ? t.playhead : session_.controller().selection().insertion;
    // A fader at its floor is silence whatever the offset (ADR-0373 §6).
    const float base = session_.stripGain(track);
    db = base > model::kMinGainDb
             ? std::clamp(base + lane_value_at(lane, at, 0.0f), model::kMinGainDb, model::kMaxGainDb)
             : model::kMinGainDb;
    return true;
}

void MixModel::refreshFaderLanes() {
    const QStringList modes = session_.automationModes();
    QList<bool> lanes;
    QList<qreal> gains;
    for (int i = 0; i < modes.size(); ++i) {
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

}  // namespace sonora::ui
