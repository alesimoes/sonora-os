// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Qt side of the automation lane scale (ADR-0364): what the lane header's
// button says and does, the wheel over a lane, and the Ctrl that frees values.
// The scale itself lives in EditController (edit_lane_scale.cpp).
#include <QVariantList>

#include "session_model.h"
#include "session_model_support.h"

namespace sonora::ui {

QString SessionModel::laneScaleText(int track, int lane) const {
    return q(lane_span_label(ctl_.lane_scale(track, lane)));
}

void SessionModel::setLaneSpan(int track, int lane, const QString& key) {
    LaneSpan span = LaneSpan::Db6;
    std::string why;
    if (!lane_span_from_key(key.toStdString(), span)) {
        emit heldNotice(QStringLiteral("unknown lane scale \"%1\"").arg(key));
        return;
    }
    if (!ctl_.set_lane_span(track, lane, span, why)) emit heldNotice(q(why));
    sync();
}

QVariantList SessionModel::laneAt(qreal x, qreal y) const {
    const Hit h = ctl_.hit(x, y);
    if (h.track < 0 || h.zone != HitZone::Automation || h.autolane < 0) return {};
    return {h.track, h.autolane};
}

bool SessionModel::laneWheel(qreal x, qreal y, qreal dx, qreal dy, bool alt, bool shift) {
    const bool taken = ctl_.lane_wheel(x, y, dx, dy, alt, shift);
    if (taken) sync();
    return taken;
}

// automation.lane_zoom_in|zoom_out|fit: the selected lane's window. A refusal
// (no lane to act on) is a held notice: the status line would be gone before
// the key's owner looked up from the keyboard.
void SessionModel::installLaneScaleCommands(const InstallSimple& simple) {
    using Why = std::string;
    const auto held = [this](bool ok, const Why& why) {
        if (!ok && !why.empty()) emit heldNotice(q(why));
        return ok;
    };
    simple("automation.lane_zoom_in", [this, held](const CommandContext&, Why& why) {
        return held(ctl_.zoom_lane(1, why), why);
    });
    simple("automation.lane_zoom_out", [this, held](const CommandContext&, Why& why) {
        return held(ctl_.zoom_lane(-1, why), why);
    });
    simple("automation.lane_fit", [this, held](const CommandContext&, Why& why) {
        return held(ctl_.fit_lane(why), why);
    });
}

void SessionModel::setPointerModifiers(bool ctrl, bool alt, bool shift) {
    ctl_.set_free_values(ctrl);
    const bool dragging = ctl_.drag().kind != Drag::Kind::None;
    ctl_.set_drag_keys(alt, shift);
    if (dragging) sync();
}

}  // namespace sonora::ui
