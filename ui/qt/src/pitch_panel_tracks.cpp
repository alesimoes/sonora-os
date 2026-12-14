// SPDX-License-Identifier: GPL-3.0-or-later
//
// The per-track ways into the Pitch editor: the insert slot menu and the
// region menu (both send pitch.edit, so only their offer and reason are here)
// and the "Pitch" marker of a track with pitch edits.
#include "pitch_panel_controller.h"

namespace sonora::ui {

bool PitchPanelController::offeredFor(int track) const {
    return available() && tracks_.audio && tracks_.audio(track);
}

QString PitchPanelController::disabledReasonFor(int track) const {
    if (!available()) return reason();
    const bool here = hasRegion() && tracks_.region_track && tracks_.region_track() == track;
    if (!here) return QStringLiteral("Select a region on this track to edit its pitch");
    return disabledReason();
}

void PitchPanelController::reopen(int track) {
    if (!tracks_.select_tuned || !tracks_.select_tuned(track)) return;
    if (!canOpen()) {
        if (tracks_.notice) tracks_.notice(disabledReason().toStdString());
        return;
    }
    if (tracks_.open) tracks_.open();
}

void PitchPanelController::aimAt(const QString& region) {
    if (tracks_.aim) tracks_.aim(region.toULongLong());
}

void PitchPanelController::refreshTunedTracks() {
    QVariantList now;
    if (tracks_.tuned) {
        for (const int track : tracks_.tuned()) now << track;
    }
    if (now == tuned_tracks_) return;
    tuned_tracks_ = now;
    emit tunedTracksChanged();
}

}  // namespace sonora::ui
