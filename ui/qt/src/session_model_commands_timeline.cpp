// SPDX-License-Identifier: GPL-3.0-or-later
//
// The timeline's keyboard: extending the selection, the mute, trim and
// silence edits on it, Snap outside Grid, the zoom presets, and the transport
// moves the engine leaves to the interface (rewind, fast forward, go to end,
// half speed). A move goes through locate_to, so the insertion point follows
// and Play starts where the operator went.
#include <algorithm>
#include <cstdlib>

#include "model_access.h"
#include "session_model.h"
#include "session_model_support.h"

namespace sonora::ui {

using namespace model;

void SessionModel::installTimelineCommands(const InstallSimple& simple) {
    using Why = std::string;
    simple("edit.extend_next_clip_boundary", [this](const CommandContext&, Why& why) {
        return ctl_.extend_to_clip_boundary(true, why);
    });
    simple("edit.extend_prev_clip_boundary", [this](const CommandContext&, Why& why) {
        return ctl_.extend_to_clip_boundary(false, why);
    });
    simple("edit.extend_to_start", [this](const CommandContext&, Why& why) {
        return ctl_.extend_to_session(false, why);
    });
    simple("edit.extend_to_end", [this](const CommandContext&, Why& why) {
        return ctl_.extend_to_session(true, why);
    });
    simple("edit.toggle_snap",
           [this](const CommandContext&, Why& why) { return ctl_.toggle_snap(why); });
    // Held: these are pressed on a selection the operator believes in, and a
    // refusal that fades would look like an edit that ran.
    const auto edit = [this, &simple](const char* id, bool (EditController::*run)(Why&)) {
        simple(id, [this, run](const CommandContext&, Why& why) {
            const bool ok = (ctl_.*run)(why);
            if (!ok && !why.empty()) emit heldNotice(q(why));
            return ok;
        });
    };
    edit("edit.trim_to_selection", &EditController::trim_to_selection);
    edit("edit.insert_silence", &EditController::insert_silence);
    edit("clip.toggle_mute", &EditController::toggle_clip_mute);
    simple("zoom.preset", [this](const CommandContext& ctx, Why& why) {
        return zoomPreset(ctx.argument, why);
    });
    installTransportMoves(simple);
}

void SessionModel::installTransportMoves(const InstallSimple& simple) {
    using Why = std::string;
    // One bar, from the playhead while it rolls and the insertion point else.
    const auto bar = [this, &simple](const char* id, int direction) {
        simple(id, [this, direction](const CommandContext&, Why& why) {
            Frames from = 0;
            if (!moveOrigin(from, why)) return false;
            const Frames to = nudge_target(from, direction, GridValue::Bar, ctl_.snapshot().settings);
            if (to == from) {
                why = "already at the session start";
                return false;
            }
            ctl_.locate_to(to);
            return true;
        });
    };
    bar("transport.rewind", -1);
    bar("transport.fast_forward", 1);
    simple("transport.go_to_end", [this](const CommandContext&, Why& why) {
        Frames from = 0;
        if (!moveOrigin(from, why)) return false;
        const auto& tracks = ctl_.snapshot().edit->tracks;
        const bool any = std::any_of(tracks.begin(), tracks.end(), [](const auto& t) {
            const Playlist* p = active_playlist(t.get());
            return p != nullptr && !p->regions.empty();
        });
        if (!any) {
            why = "the session has no clips, so it has no end to go to";
            return false;
        }
        ctl_.locate_to(ctl_.session_end());
        return true;
    });
    simple("transport.play_half_speed", [this](const CommandContext&, Why& why) {
        TransportSnapshot now;
        if (!send_command_ || !read_transport_ || !read_transport_(now)) {
            why = "no engine to play at half speed";
            return false;
        }
        return half_speed_.press(now.state, why);
    });
}

bool SessionModel::moveOrigin(Frames& from, std::string& why) const {
    from = ctl_.selection().insertion;
    TransportSnapshot now;
    if (!read_transport_ || !read_transport_(now) || now.state == TransportMode::Stopped) return true;
    if (now.state == TransportMode::Recording) {
        why = "stop recording first; the playhead was not moved";
        return false;
    }
    from = static_cast<Frames>(now.playhead_frames);
    return true;
}

// "N" goes to preset N (1 to 5); "N store" keeps the zoom shown now as N. The
// presets are the operator's for as long as the application runs.
bool SessionModel::zoomPreset(const std::string& argument, std::string& why) {
    char* end = nullptr;
    const long n = std::strtol(argument.c_str(), &end, 10);
    const std::string rest(end);
    const long count = static_cast<long>(zoom_presets_.size());
    if (end == argument.c_str() || n < 1 || n > count || !(rest.empty() || rest == " store")) {
        why = "name a zoom preset from 1 to " + std::to_string(count);
        return false;
    }
    const double rate = static_cast<double>(ctl_.snapshot().settings.sample_rate);
    double& preset = zoom_presets_[static_cast<std::size_t>(n - 1)];
    const double shown = ctl_.view().fpp;
    if (!rest.empty()) {
        preset = shown / rate;
        // Queued: said now, the key's own success would clear it.
        QMetaObject::invokeMethod(
            this, [this, n]() { emit notice(QStringLiteral("Zoom preset %1 stored").arg(n)); },
            Qt::QueuedConnection);
        return true;
    }
    ctl_.zoom_by(preset * rate / shown, ctl_.zoom_x());
    return true;
}

QVariantMap SessionModel::markerAt(qreal x) const {
    const Id id = ctl_.marker_at(x);
    if (id == kNoId) return {};
    for (const Marker& m : ctl_.markers().markers) {
        if (m.id != id) continue;
        return {{QStringLiteral("id"), QString::number(id)},
                {QStringLiteral("x"), ctl_.view().x_of(m.position)}};
    }
    return {};
}

void SessionModel::dropMarker(const QString& id, qreal x) {
    std::string why;
    run(ctl_.drag_marker(static_cast<Id>(id.toULongLong()), x, why), why);
}

// The pointer over the lanes, by what a press there would do (hit()).
int SessionModel::cursorAt(qreal x, qreal y) const {
    const Tool tool = ctl_.tool();
    if (tool == Tool::Zoomer) return Qt::CrossCursor;
    const Hit h = ctl_.hit(x, y);
    if (h.track < 0) return Qt::ArrowCursor;
    if (tool == Tool::Pencil) return sampleView() ? Qt::CrossCursor : Qt::ArrowCursor;
    if (h.zone == HitZone::Automation) return Qt::CrossCursor;
    if (h.zone == HitZone::TakeLane) return Qt::IBeamCursor;
    if (h.region == kNoId) return tool == Tool::Grab ? Qt::ArrowCursor : Qt::IBeamCursor;
    if (tool == Tool::Trim) return Qt::SizeHorCursor;
    if (tool == Tool::Grab) return Qt::OpenHandCursor;
    if (tool != Tool::Smart) return Qt::IBeamCursor;
    switch (h.zone) {
        case HitZone::TrimStart:
        case HitZone::TrimEnd: return Qt::SizeHorCursor;
        case HitZone::FadeIn: return Qt::SizeBDiagCursor;
        case HitZone::FadeOut: return Qt::SizeFDiagCursor;
        case HitZone::Crossfade: return Qt::SplitHCursor;
        case HitZone::LoopHandle: return Qt::DragCopyCursor;
        case HitZone::Body: return Qt::OpenHandCursor;
        default: return Qt::IBeamCursor;
    }
}

}  // namespace sonora::ui
