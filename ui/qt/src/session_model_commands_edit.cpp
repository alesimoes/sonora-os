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
#include <cstdlib>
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
#include "track_selection_targets.h"
#include "transport_model.h"
#include "session_model_support.h"

namespace sonora::ui {

using namespace model;

void SessionModel::installEditCommands(CommandRegistry& /*local*/, const InstallSimple& simple) {
    using Why = std::string;
    simple("edit.separate_at_selection",
           [this](const CommandContext&, Why& why) { return ctl_.separate(why); });
    simple("edit.heal_separation",
           [this](const CommandContext&, Why& why) { return ctl_.heal_separation(why); });
    simple("edit.strip_silence", [this](const CommandContext& ctx, Why& why) {
        StripParams params;
        return parse_strip_params(ctx.argument, params, why) &&
               ctl_.strip_silence(peaks_, params, why);
    });
    simple("edit.trim_start_to_insertion",
           [this](const CommandContext&, Why& why) { return ctl_.trim_start_to_insertion(why); });
    simple("edit.trim_end_to_insertion",
           [this](const CommandContext&, Why& why) { return ctl_.trim_end_to_insertion(why); });
    simple("edit.fade_to_start",
           [this](const CommandContext&, Why& why) { return ctl_.fade_to_start(why); });
    simple("edit.fade_to_end",
           [this](const CommandContext&, Why& why) { return ctl_.fade_to_end(why); });
    // A crossfade shortened to its handles still ran; what it became goes
    // on the status line, queued as paste's is.
    simple("edit.fade_selection", [this](const CommandContext&, Why& why) {
        if (!ctl_.fade_selection(why)) {
            // Held too: "no length fits" must outlast the status line.
            if (!why.empty()) emit heldNotice(q(why));
            return false;
        }
        if (!why.empty()) {
            QMetaObject::invokeMethod(
                this, [this, said = q(why)]() { emit notice(said); }, Qt::QueuedConnection);
        }
        why.clear();
        return true;
    });
    simple("nudge.forward", [this](const CommandContext&, Why& why) { return ctl_.nudge(1, why); });
    simple("nudge.value.next", [this](const CommandContext&, Why&) {
        cycleNudge();
        return true;
    });
    simple("nudge.back", [this](const CommandContext&, Why& why) { return ctl_.nudge(-1, why); });

    simple("track.select", [this](const CommandContext& ctx, Why& why) {
        if (ctx.target < 0 || ctx.target >= trackCount()) {
            why = "there is no track " + std::to_string(ctx.target + 1);
            return false;
        }
        ctl_.select_track(ctx.target);
        return true;
    });
    simple("track.select_next",
           [this](const CommandContext&, Why& why) { return ctl_.select_next_track(1, why); });
    simple("track.select_previous",
           [this](const CommandContext&, Why& why) { return ctl_.select_next_track(-1, why); });
    // Mute and Solo on a selection: every selected track takes the opposite of
    // the first one's state (track_selection_targets.h).
    simple("track.toggle_mute", [this](const CommandContext& ctx, Why& why) {
        const int row = commandRow(ctx);
        const std::vector<int> rows = targets_for(ctx, ctl_.selected_tracks());
        return rows.size() < 2 ? ctl_.toggle_mute(row, why) : ctl_.spread_mute(row, rows, why);
    });
    simple("track.toggle_solo", [this](const CommandContext& ctx, Why& why) {
        const int row = commandRow(ctx);
        const std::vector<int> rows = targets_for(ctx, ctl_.selected_tracks());
        return rows.size() < 2 ? ctl_.toggle_solo(row, why) : ctl_.spread_solo(row, rows, why);
    });
    // Mix and edit groups (ADR-0041). New groups the selected tracks; the
    // others act on the track given or the selected one.
    simple("group.new", [this](const CommandContext& ctx, Why& why) {
        const std::vector<int> picked = ctl_.selected_tracks();
        if (ctx.argument.empty()) {
            if (picked.size() < 2) {
                why = picked.empty() ? "no track is selected; select two or more tracks to group"
                                     : "select two or more tracks to group; a group of one links nothing";
                emit heldNotice(q(why));
                return false;
            }
            emit groupDialogRequested(q("Group " + std::to_string(ctl_.snapshot().edit->groups.size() + 1)),
                                      static_cast<int>(picked.size()));
            return true;
        }
        return ctl_.group_track_list(picked, ctx.argument,
                                 model::kGroupVolume | model::kGroupMute | model::kGroupSolo |
                                     model::kGroupArm,
                                 -1, why);
    });
    simple("group.dissolve", [this](const CommandContext& ctx, Why& why) {
        return ctl_.dissolve_group(ctx.has_target() ? ctx.target : ctl_.selection().track, why);
    });
    simple("group.toggle_suspend", [this](const CommandContext& ctx, Why& why) {
        return ctl_.toggle_group_suspend(ctx.has_target() ? ctx.target : ctl_.selection().track,
                                         why);
    });
    // The interface's, as mute and solo are: Input mode is the document's
    // (TrackMix::monitor), saved with the session, and the engine follows
    // it through the mix it applies (PlaybackController::apply_monitoring).
    simple("track.toggle_input_monitor", [this](const CommandContext& ctx, Why& why) {
        return ctl_.toggle_input_monitor(ctx.has_target() ? ctx.target : ctl_.selection().track,
                                         why);
    });

    // TrackMix::track_punch, saved with the session and no undo step.
    simple("track.toggle_track_punch", [this](const CommandContext& ctx, Why& why) {
        return ctl_.toggle_track_punch(ctx.has_target() ? ctx.target : ctl_.selection().track, why);
    });
    // TrackMix::record_safe, the same: the engine reads it when asked to arm.
    simple("track.toggle_record_safe", [this](const CommandContext& ctx, Why& why) {
        return ctl_.toggle_record_safe(ctx.has_target() ? ctx.target : ctl_.selection().track, why);
    });

    // TrackMix::filters (ADR-0371): the target's, or the selected track's.
    simple("track.hpf.toggle", [this](const CommandContext& ctx, Why& why) {
        return ctl_.toggle_track_filter(ctx.has_target() ? ctx.target : ctl_.selection().track,
                                        true, why);
    });
    simple("track.lpf.toggle", [this](const CommandContext& ctx, Why& why) {
        return ctl_.toggle_track_filter(ctx.has_target() ? ctx.target : ctl_.selection().track,
                                        false, why);
    });

    // TrackMix::input_stage (ADR-0387), and a filter's frequency typed.
    const auto number = [](const CommandContext& ctx, const char* unit, const char* example,
                           float& out, Why& why) {
        char* end = nullptr;
        const double v = std::strtod(ctx.argument.c_str(), &end);
        std::string rest(end);
        rest.erase(0, std::min(rest.find_first_not_of(' '), rest.size()));
        if (end == ctx.argument.c_str() || !std::isfinite(v) || !(rest.empty() || rest == unit)) {
            why = std::string("type a number of ") + unit + ", such as " + example +
                  ". Nothing was changed.";
            return false;
        }
        out = static_cast<float>(v);
        return true;
    };
    simple("track.polarity.toggle", [this](const CommandContext& ctx, Why& why) {
        return ctl_.toggle_polarity(ctx.has_target() ? ctx.target : ctl_.selection().track, why);
    });
    simple("track.trim", [this, number](const CommandContext& ctx, Why& why) {
        float db = 0.0f;
        return number(ctx, "dB", "6 or -3.5", db, why) &&
               ctl_.set_input_trim(ctx.has_target() ? ctx.target : ctl_.selection().track, db, why);
    });
    for (const bool high : {true, false}) {
        simple(high ? "track.hpf.set" : "track.lpf.set",
               [this, number, high](const CommandContext& ctx, Why& why) {
            float hz = 0.0f;
            return number(ctx, "Hz", high ? "90" : "9000", hz, why) &&
                   ctl_.set_filter_hz(ctx.has_target() ? ctx.target : ctl_.selection().track, high,
                                      hz, why);
        });
    }

    simple("track.step_automation_mode", [this](const CommandContext& ctx, Why& why) {
        return ctl_.step_automation_mode(ctx.has_target() ? ctx.target : ctl_.selection().track,
                                         why);
    });
}

}  // namespace sonora::ui
