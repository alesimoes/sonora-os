// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Pitch panel's signals turned into model calls.
#include <QVariantMap>
#include <cmath>

#include "pitch_panel_controller.h"

namespace sonora::ui {
namespace {

// A press that wobbles this little is a click: it selects and changes nothing.
constexpr double kDragThresholdPixels = 4.0;

}  // namespace

void PitchPanelController::connectPanel() {
    QQuickItem* p = panel_;
    connect(p, SIGNAL(pressedAt(qreal, qreal, int)), this,
            SLOT(onPressed(qreal, qreal, int)));
    connect(p, SIGNAL(draggedBy(qreal, qreal)), this, SLOT(onDragged(qreal, qreal)));
    connect(p, SIGNAL(released()), this, SLOT(onReleased()));
    connect(p, SIGNAL(valueMoved(QString, qreal)), this, SLOT(onValue(QString, qreal)));
    connect(p, SIGNAL(gestureBegan()), this, SLOT(onGestureBegan()));
    connect(p, SIGNAL(gestureEnded()), this, SLOT(onGestureEnded()));
    connect(p, SIGNAL(selectAllClicked()), this, SLOT(onSelectAll()));
    connect(p, SIGNAL(undoEditClicked()), this, SLOT(onUndoEdit()));
    connect(p, SIGNAL(addVibratoClicked()), this, SLOT(onAddVibrato()));
    connect(p, SIGNAL(nudged(int)), this, SLOT(onNudge(int)));
    connect(p, SIGNAL(splitClicked()), this, SLOT(onSplit()));
    connect(p, SIGNAL(joinClicked()), this, SLOT(onJoin()));
    connect(p, SIGNAL(snapModeChosen(int)), this, SLOT(onSnapMode(int)));
    connect(p, SIGNAL(keyChosen(int)), this, SLOT(onKey(int)));
    connect(p, SIGNAL(scaleChosen(int)), this, SLOT(onScale(int)));
    connect(p, SIGNAL(amountMoved(qreal)), this, SLOT(onAmount(qreal)));
    connect(p, SIGNAL(correctClicked()), this, SLOT(onCorrect()));
    connect(p, SIGNAL(zoomClicked(int)), this, SLOT(onZoom(int)));
    connect(p, SIGNAL(showAllClicked()), this, SLOT(onShowAll()));
    connect(p, SIGNAL(scrolled(qreal)), this, SLOT(onScrolled(qreal)));
    connect(p, SIGNAL(playClicked()), this, SLOT(onPlay()));
    connect(p, SIGNAL(stopClicked()), this, SLOT(onStop()));
    connect(p, SIGNAL(undoClicked()), this, SLOT(onUndo()));
    connect(p, SIGNAL(applyClicked()), this, SLOT(onApply()));
    connect(p, SIGNAL(resetClicked()), this, SLOT(onReset()));
    connect(p, SIGNAL(noticeDismissed()), this, SLOT(onNoticeDismissed()));
    connect(p, SIGNAL(closed()), this, SLOT(onClosed()));
}

void PitchPanelController::edit(const std::function<bool(std::string&)>& change) {
    std::string why;
    if (!change(why) && !why.empty() && model_.notice().empty()) refusal_ = why;
    refresh();
}

void PitchPanelController::onPressed(qreal x, qreal y, int modifiers) {
    if (panel_ == nullptr) return;
    drag_view_ = viewport();
    drag_moved_ = false;
    press_x_ = x;
    press_y_ = y;
    collapse_to_ = -1;
    boxing_ = false;
    const bool ctrl = (modifiers & Qt::ControlModifier) != 0;
    const bool shift = (modifiers & Qt::ShiftModifier) != 0;
    const int hit = ui_pitch::hit_test(ui_pitch::note_blobs(model_, drag_view_), x, y);
    split_frame_ = std::size_t(std::fmax(0.0, ui_pitch::frame_of_x(drag_view_, x)));
    edit([&](std::string& why) {
        if (hit < 0) {
            if (!ctrl && !shift) model_.select(-1);
            box_base_ = model_.selection();
            boxing_ = true;
            return true;
        }
        if (ctrl) return model_.toggle_selected(hit);
        if (shift) return model_.extend_selection(hit);
        if (model_.is_selected(hit) && model_.selection().size() > 1) collapse_to_ = hit;
        return model_.begin_drag(hit, why);
    });
}

void PitchPanelController::onDragged(qreal dx, qreal dy) {
    if (panel_ == nullptr || (!model_.dragging() && !boxing_)) return;
    const double moved = boxing_ ? std::hypot(dx, dy) : std::fabs(dy);
    if (!drag_moved_ && moved < kDragThresholdPixels) return;
    drag_moved_ = true;
    if (!boxing_) {
        edit([&](std::string& why) {
            return model_.drag_to(ui_pitch::cents_of_dy(drag_view_, dy), why);
        });
        return;
    }
    model_.select_many(ui_pitch::blobs_in_box(ui_pitch::note_blobs(model_, drag_view_), press_x_,
                                              press_y_, press_x_ + dx, press_y_ + dy),
                       box_base_);
    refresh();
    panel_->setProperty("selectionBox",
                        QVariantMap{{"x", std::fmin(press_x_, press_x_ + dx)},
                                    {"y", std::fmin(press_y_, press_y_ + dy)},
                                    {"w", std::fabs(dx)},
                                    {"h", std::fabs(dy)}});
}

void PitchPanelController::onReleased() {
    model_.end_drag();
    if (!drag_moved_ && collapse_to_ >= 0) model_.select(collapse_to_);
    collapse_to_ = -1;
    boxing_ = false;
    if (panel_ != nullptr) panel_->setProperty("selectionBox", QVariantMap());
    refresh();
}

void PitchPanelController::onGestureBegan() { model_.begin_gesture(); }

void PitchPanelController::onGestureEnded() {
    model_.end_gesture();
    refresh();
}

void PitchPanelController::onSelectAll() {
    edit([&](std::string& why) { return model_.select_all(why); });
}

void PitchPanelController::dropPress() {
    boxing_ = false;
    collapse_to_ = -1;
    box_base_.clear();
    if (panel_ != nullptr) panel_->setProperty("selectionBox", QVariantMap());
}

void PitchPanelController::onUndoEdit() {
    dropPress();
    edit([&](std::string& why) { return model_.undo_edit(why); });
}

void PitchPanelController::redoEdit() {
    dropPress();
    edit([&](std::string& why) { return model_.redo_edit(why); });
}

bool PitchPanelController::claimCommand(const std::string& command) {
    if (panel_ == nullptr || !panel_->isVisible()) return false;
    if (command == "edit.select_all") {
        // Claimed even before the notes arrive: the timeline behind is not
        // what the operator is looking at.
        if (model_.is_open()) onSelectAll();
        return true;
    }
    if (command == "edit.undo" && model_.can_undo_edit()) {
        onUndoEdit();
        return true;
    }
    // With note edits in hand, Redo is theirs even when there is nothing to
    // redo: the session behind the panel must not move under them.
    if (command == "edit.redo" && (model_.can_redo_edit() || model_.can_undo_edit())) {
        redoEdit();
        return true;
    }
    return false;
}

void PitchPanelController::onValue(const QString& name, qreal value) {
    ui_pitch::NoteField field;
    if (!ui_pitch::note_field(name.toStdString(), field)) return;
    edit([&](std::string& why) { return model_.set_value(field, value, why); });
}

void PitchPanelController::onAddVibrato() {
    edit([&](std::string& why) { return model_.toggle_added_vibrato(why); });
}

void PitchPanelController::onNudge(int semitones) {
    edit([&](std::string& why) { return model_.nudge(semitones, why); });
}

void PitchPanelController::onSplit() {
    edit([&](std::string& why) { return model_.split(split_frame_, why); });
}

void PitchPanelController::onJoin() {
    edit([&](std::string& why) { return model_.join_next(why); });
}

void PitchPanelController::onSnapMode(int mode) {
    if (mode >= 0 && mode <= int(ui_pitch::SnapMode::Scale)) {
        model_.set_snap_mode(ui_pitch::SnapMode(mode));
    }
    refresh();
}

void PitchPanelController::onKey(int key) {
    edit([&](std::string& why) { return model_.set_key(key, why); });
}

void PitchPanelController::onScale(int scale) {
    if (scale >= 0 && scale <= int(pitch::Scale::MinorPentatonic)) {
        model_.set_scale(pitch::Scale(scale));
    }
    refresh();
}

void PitchPanelController::onAmount(qreal percent) {
    edit([&](std::string& why) { return model_.set_amount(percent, why); });
}

void PitchPanelController::onCorrect() {
    edit([&](std::string& why) { return model_.correct_all(why); });
}

void PitchPanelController::onZoom(int steps) {
    time_.zoom(steps);
    refresh();
}

void PitchPanelController::onShowAll() {
    time_.show_all();
    refresh();
}

void PitchPanelController::onScrolled(qreal fraction) {
    time_.scroll(fraction);
    refresh();
}

void PitchPanelController::onPlay() {
    if (host_.play && model_.region().id != 0) host_.play(model_.region().position);
}

void PitchPanelController::onStop() {
    if (host_.stop) host_.stop();
}

void PitchPanelController::onUndo() {
    if (host_.undo) host_.undo();
    refresh();
}

void PitchPanelController::onApply() {
    edit([&](std::string& why) { return model_.apply(why); });
}

void PitchPanelController::onReset() {
    edit([&](std::string& why) { return model_.reset_edits(why); });
}

void PitchPanelController::onNoticeDismissed() {
    refusal_.clear();
    model_.dismiss_notice();
    refresh();
}

void PitchPanelController::onClosed() {
    model_.end_drag();
    dropPress();
    refusal_.clear();
}

}  // namespace sonora::ui
