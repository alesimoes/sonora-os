// SPDX-License-Identifier: GPL-3.0-or-later
//
// edit.remove_unused_tracks (ADR-0358 §5). Without an argument the window is
// asked to show the tracks that would go; "confirmed:<ids>" deletes those of
// them that are still unused, as one undo step.
#include <QStringList>
#include <QVariantList>

#include "session_model.h"
#include "session_model_support.h"
#include "unused_tracks.h"

namespace sonora::ui {

namespace {

constexpr const char* kConfirmed = "confirmed:";

}  // namespace

void SessionModel::installUnusedTrackCommands(const InstallSimple& simple) {
    simple("edit.remove_unused_tracks", [this](const CommandContext& ctx, std::string& why) {
        if (overlay_.recording) {
            why = "stop recording before Remove Unused Tracks";
            emit heldNotice(QString::fromStdString(why));
            return false;
        }
        if (ctx.argument.empty()) {
            askRemoveUnusedTracks();
            return true;
        }
        return removeUnusedTracks(ctx.argument, why);
    });
}

void SessionModel::askRemoveUnusedTracks() {
    const model::EditState& edit = *ctl_.snapshot().edit;
    std::vector<int> rows =
        unused_track_rows(edit, engine_armed_ ? engine_armed_() : std::vector<bool>{});
    if (rows.empty()) {
        emit heldNotice(QStringLiteral("No unused tracks: every track has a clip, is record armed, "
                                       "has a send or has automation."));
        return;
    }
    // One undo step holds this many; the rest are offered the next time.
    const std::size_t more = rows.size() > model::kMaxCompoundMembers
                                 ? rows.size() - model::kMaxCompoundMembers
                                 : 0;
    rows.resize(rows.size() - more);
    QStringList names;
    QStringList ids;
    QVariantList ticked;
    const model::MixState& mix = ctl_.snapshot().mix;
    for (const int r : rows) {
        const model::TrackEdit& t = *edit.tracks[static_cast<std::size_t>(r)];
        const model::TrackMix* m = mix.find(t.id);
        const bool monitored = m != nullptr && m->monitor == model::MonitorMode::Input;
        names << QString::fromStdString(t.name) +
                     (t.inserts.empty() ? QString() : QStringLiteral("  (has plug-ins)")) +
                     (monitored ? QStringLiteral("  (input monitored)") : QString());
        ids << QString::number(t.id);
        ticked << unused_track_ticked(t, m);
    }
    if (more > 0) names << QStringLiteral("%1 more: run the command again").arg(more);
    emit removeUnusedTracksRequested(names, ids, ticked);
}

bool SessionModel::removeUnusedTracks(const std::string& argument, std::string& why) {
    const std::string prefix = kConfirmed;
    if (argument.compare(0, prefix.size(), prefix) != 0) {
        why = "\"" + argument + "\" is not an argument of Remove Unused Tracks";
        return false;
    }
    const std::string listed = "," + argument.substr(prefix.size());
    const model::EditState& edit = *ctl_.snapshot().edit;
    // Recomputed: a track armed or filled since the question stays.
    std::vector<int> rows;
    for (const int r :
         unused_track_rows(edit, engine_armed_ ? engine_armed_() : std::vector<bool>{})) {
        const auto id = std::to_string(edit.tracks[static_cast<std::size_t>(r)]->id);
        if (listed.find("," + id + ",") != std::string::npos) rows.push_back(r);
    }
    if (rows.empty()) {
        why = "those tracks are in use now; nothing was deleted";
        emit heldNotice(QString::fromStdString(why));
        return false;
    }
    std::vector<model::Id> after = model::track_order(edit);
    for (auto it = rows.rbegin(); it != rows.rend(); ++it) after.erase(after.begin() + *it);
    const bool ok = trackCommand(
        [&](std::string& w) { return ctl_.delete_track_rows(rows, w); }, after, why);
    if (!ok) emit heldNotice(QString::fromStdString(why));
    return ok;
}

}  // namespace sonora::ui
