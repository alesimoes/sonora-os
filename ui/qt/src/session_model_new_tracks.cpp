// SPDX-License-Identifier: GPL-3.0-or-later
//
// track.new with the New Tracks dialog's rows, and the offer after a device
// is picked (ADR-0274).
#include <QVariantList>
#include <QVariantMap>
#include <algorithm>

#include "new_tracks_spec.h"
#include "session_model.h"
#include "session_model_support.h"

namespace sonora::ui {

bool SessionModel::makeTracks(const std::string& argument, std::string& why) {
    NewTracksSpec spec;
    if (!parse_new_tracks_spec(argument, spec, why)) return false;
    // The order the tracks would leave, for the engine's limits (id 0: a
    // track not made yet); aux inputs are buses, not tracks.
    int tracks = 0;
    for (const NewTracksRow& r : spec.rows) tracks += r.aux ? 0 : r.count;
    std::vector<model::Id> after = model::track_order(*ctl_.snapshot().edit);
    const int n = static_cast<int>(after.size());
    const int sel = ctl_.selection().track;
    const int at = sel >= 0 && sel < n ? sel + 1 : n;
    after.insert(after.begin() + at, static_cast<std::size_t>(tracks), model::Id{0});
    std::string note;
    const int capture = captureChannels();
    if (device_) ctl_.set_device(device_());
    const bool ok = trackCommand(
        [&](std::string& w) { return ctl_.new_tracks(spec, capture, w, &note); }, after, why);
    if (!ok) return false;
    // A track on an input the device lacks is made, never refused, but the
    // operator is told, held: the status line fades before the take.
    if (!note.empty()) setTrackRefusal(q(note));
    dismissInputOffer();
    return true;
}

QString SessionModel::newTracksProblem(const QString& spec) const {
    NewTracksSpec parsed;
    std::string why;
    if (!parse_new_tracks_spec(spec.toStdString(), parsed, why)) return q(why);
    const std::string device = device_ ? device_().device : std::string();
    return check_new_tracks_inputs(parsed, captureChannels(), why, device) ? QString() : q(why);
}

QStringList SessionModel::newTracksInputs(const QString& spec) const {
    NewTracksSpec parsed;
    std::string why;
    QStringList out;
    if (!parse_new_tracks_spec(spec.toStdString(), parsed, why)) return out;
    const std::string device = device_ ? device_().device : std::string();
    for (const std::string& s : ctl_.new_tracks_inputs(parsed, captureChannels(), device)) out << q(s);
    return out;
}

QVariantList SessionModel::newTracksOutputs() {
    QVariantList out;
    if (device_) ctl_.set_device(device_());
    for (const auto& o : ctl_.new_tracks_outputs()) {
        out << QVariantMap{{QStringLiteral("label"), q(o.first)}, {QStringLiteral("token"), q(o.second)}};
    }
    return out;
}

void SessionModel::offerInputs() {
    const int free_inputs = freeInputCount();
    if (free_inputs == input_offer_) return;
    input_offer_ = free_inputs;
    emit inputOfferChanged();
}

void SessionModel::dismissInputOffer() {
    if (input_offer_ == 0) return;
    input_offer_ = 0;
    emit inputOfferChanged();
}

}  // namespace sonora::ui
