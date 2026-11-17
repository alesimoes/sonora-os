// SPDX-License-Identifier: GPL-3.0-or-later
//
// Track > Combine to Stereo and Split to Mono (ADR-0279): which selection
// each is offered for, and the command it sends. The engine decides whether
// the fold would change audio; this only names the tracks.
#include "session_model.h"

#include "sonora/api/messages.h"

namespace sonora::ui {

namespace {

bool plain_audio(const model::TrackEdit& t, int channels) {
    return t.kind == model::TrackKind::Audio && t.channels == channels;
}

}  // namespace

QString SessionModel::stereoFold() const {
    const auto& tracks = ctl_.snapshot().edit->tracks;
    const std::vector<int> rows = ctl_.selected_tracks();
    const auto at = [&](int row) -> const model::TrackEdit* {
        return row >= 0 && row < static_cast<int>(tracks.size())
                   ? tracks[static_cast<std::size_t>(row)].get()
                   : nullptr;
    };
    if (rows.size() == 1) {
        const model::TrackEdit* t = at(rows[0]);
        return t != nullptr && plain_audio(*t, 2) ? QStringLiteral("split") : QString();
    }
    if (rows.size() == 2) {
        const model::TrackEdit* a = at(rows[0]);
        const model::TrackEdit* b = at(rows[1]);
        return a != nullptr && b != nullptr && plain_audio(*a, 1) && plain_audio(*b, 1)
                   ? QStringLiteral("combine")
                   : QString();
    }
    return QString();
}

bool SessionModel::foldStereo(const QString& what) {
    if (what != stereoFold()) {
        return run(false, what == QLatin1String("split")
                              ? "select one stereo audio track to split"
                              : "select two mono audio tracks to combine");
    }
    if (!send_command_) return run(false, "no engine to fold tracks with");
    const auto& tracks = ctl_.snapshot().edit->tracks;
    QString ids;
    for (const int row : ctl_.selected_tracks()) {
        if (!ids.isEmpty()) ids += QLatin1Char(' ');
        ids += QString::number(tracks[static_cast<std::size_t>(row)]->id);
    }
    send_command_(QString::fromLatin1(what == QLatin1String("split") ? api::kCommandSplitMono
                                                                       : api::kCommandCombineStereo),
                  ids);
    return true;
}

}  // namespace sonora::ui
