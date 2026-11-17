// SPDX-License-Identifier: GPL-3.0-or-later
#include "pitch_panel_controller.h"

#include <QByteArray>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QUrl>
#include <cstdio>

#include "pitch_panel_view.h"
#include "sonora/ui_pitch/pitch_panel.h"

namespace sonora::ui {

PitchPanelController::PitchPanelController(Capture capture, Capability capability, QObject* parent)
    : QObject(parent), capture_(std::move(capture)), capability_(std::move(capability)) {}

bool PitchPanelController::available() const {
    return capability_ && capability_().available;
}

QString PitchPanelController::reason() const {
    return capability_ ? QString::fromStdString(capability_().reason) : QString();
}

bool PitchPanelController::build(QQuickItem* parent) {
    QQmlEngine* engine = qmlEngine(parent);
    if (engine == nullptr) return false;
    QQmlComponent comp(engine);
    // Data, not a file: the panel's text is built into the binary, and its
    // implicit imports resolve against kPitchPanelUrl as the scenes' do.
    comp.setData(QByteArray(ui_pitch::pitch_panel_qml()),
                 QUrl(QString::fromLatin1(ui_pitch::kPitchPanelUrl)));
    QObject* o = comp.create(qmlContext(parent));
    auto* item = qobject_cast<QQuickItem*>(o);
    if (item == nullptr) {
        std::fprintf(stderr, "sonora-ui: pitch panel: %s\n", qPrintable(comp.errorString()));
        delete o;
        return false;
    }
    item->setParent(parent);
    item->setParentItem(parent);
    panel_ = item;
    connectPanel();
    return true;
}

void PitchPanelController::connectPanel() {
    QQuickItem* p = panel_;
    connect(p, SIGNAL(pressedAt(qreal, qreal)), this, SLOT(onPressed(qreal, qreal)));
    connect(p, SIGNAL(draggedBy(qreal)), this, SLOT(onDragged(qreal)));
    connect(p, SIGNAL(released()), this, SLOT(onReleased()));
    connect(p, SIGNAL(straightenMoved(qreal)), this, SLOT(onStraighten(qreal)));
    connect(p, SIGNAL(vibratoMoved(qreal)), this, SLOT(onVibrato(qreal)));
    connect(p, SIGNAL(formantMoved(int)), this, SLOT(onFormant(int)));
    connect(p, SIGNAL(gainMoved(qreal)), this, SLOT(onGain(qreal)));
    connect(p, SIGNAL(snapModeChosen(int)), this, SLOT(onSnapMode(int)));
    connect(p, SIGNAL(keyChosen(int)), this, SLOT(onKey(int)));
    connect(p, SIGNAL(scaleChosen(int)), this, SLOT(onScale(int)));
    connect(p, SIGNAL(amountMoved(qreal)), this, SLOT(onAmount(qreal)));
    connect(p, SIGNAL(snapNotes()), this, SLOT(onSnapNotes()));
    connect(p, SIGNAL(applyClicked()), this, SLOT(onApply()));
    connect(p, SIGNAL(resetClicked()), this, SLOT(onReset()));
    connect(p, SIGNAL(noticeDismissed()), this, SLOT(onNoticeDismissed()));
    connect(p, SIGNAL(closed()), this, SLOT(onClosed()));
}

namespace {

bool analyse_capture(ui_pitch::PitchEditorModel& model, const PitchCapture& cap,
                     std::string& why) {
    pitch::YinConfig config;
    config.hop_ms = 10.0;  // the interface's thread: a long stall reads as a lost engine
    config.min_hz = 100.0;
    pitch::YinTracker yin(config);
    return model.analyse(cap.region, cap.mono, yin, why);
}

}  // namespace

const PitchPanelController::Verdict& PitchPanelController::verdict() const {
    const uint64_t key = region_key_ ? region_key_() : 0;
    if (verdict_.known && region_key_ && verdict_.key == key) return verdict_;
    verdict_ = Verdict();
    verdict_.known = true;
    verdict_.key = key;
    PitchCapture cap;
    std::string why;
    if (!capture_ || !capture_(cap, why)) return verdict_;  // unreadable: the panel says so
    ui_pitch::PitchEditorModel scratch;
    if (!analyse_capture(scratch, cap, why)) {
        verdict_.pitched = false;
        verdict_.reason = why.empty() ? "This region is not pitched, single-voice audio" : why;
    }
    return verdict_;
}

bool PitchPanelController::pitchedRegion() const { return verdict().pitched; }

QString PitchPanelController::pitchReason() const {
    return QString::fromStdString(verdict().reason);
}

QString PitchPanelController::disabledReason() const {
    if (!available()) return reason();
    if (!hasRegion()) return QStringLiteral("Select a region to edit its pitch");
    return pitchedRegion() ? QString() : pitchReason();
}

bool PitchPanelController::open(QQuickItem* parent) {
    if (parent == nullptr || !canOpen()) return false;
    if (panel_ == nullptr && !build(parent)) return false;
    // A new editing session: nothing of the last region's notes, drag or
    // notice survives.
    model_.reset_session();
    refusal_.clear();
    model_.set_capability(capability_());
    PitchCapture cap;
    std::string why;
    if (!capture_ || !capture_(cap, why)) {
        refusal_ = why.empty() ? "Select a region to edit its pitch" : why;
    } else {
        // The model holds its own refusal as a notice.
        analyse_capture(model_, cap, why);
    }
    refresh();
    QMetaObject::invokeMethod(panel_, "show");
    return true;
}

void PitchPanelController::refresh() {
    if (panel_ == nullptr) return;
    show_pitch_model(panel_, model_);
    if (!refusal_.empty()) panel_->setProperty("notice", QString::fromStdString(refusal_));
}

void PitchPanelController::held(const std::string& why) {
    if (!why.empty() && model_.notice().empty()) refusal_ = why;
}

void PitchPanelController::onPressed(qreal x, qreal y) {
    if (panel_ == nullptr) return;
    drag_view_ = ui_pitch::fit_viewport(model_, panel_->property("canvasWidth").toDouble(),
                                        panel_->property("canvasHeight").toDouble());
    const int hit = ui_pitch::hit_test(ui_pitch::note_blobs(model_, drag_view_), x, y);
    std::string why;
    model_.select(hit);
    if (hit >= 0 && !model_.begin_drag(hit, why)) held(why);
    refresh();
}

void PitchPanelController::onDragged(qreal dy) {
    if (!model_.dragging()) return;
    std::string why;
    if (!model_.drag_to(ui_pitch::cents_of_dy(drag_view_, dy), why)) held(why);
    refresh();
}

void PitchPanelController::onReleased() {
    model_.end_drag();
    refresh();
}

void PitchPanelController::onStraighten(qreal percent) {
    std::string why;
    if (!model_.set_straighten(percent, why)) held(why);
    refresh();
}

void PitchPanelController::onVibrato(qreal percent) {
    std::string why;
    if (!model_.set_vibrato(percent, why)) held(why);
    refresh();
}

void PitchPanelController::onFormant(int cents) {
    std::string why;
    if (!model_.set_formant(cents, why)) held(why);
    refresh();
}

void PitchPanelController::onGain(qreal db) {
    std::string why;
    if (!model_.set_gain(db, why)) held(why);
    refresh();
}

void PitchPanelController::onSnapMode(int mode) {
    if (mode >= 0 && mode <= int(ui_pitch::SnapMode::Scale)) {
        model_.set_snap_mode(ui_pitch::SnapMode(mode));
    }
    refresh();
}

void PitchPanelController::onKey(int key) {
    std::string why;
    if (!model_.set_key(key, why)) held(why);
    refresh();
}

void PitchPanelController::onScale(int scale) {
    if (scale >= 0 && scale <= int(pitch::Scale::MinorPentatonic)) {
        model_.set_scale(pitch::Scale(scale));
    }
    refresh();
}

void PitchPanelController::onAmount(qreal percent) {
    std::string why;
    if (!model_.set_amount(percent, why)) held(why);
    refresh();
}

void PitchPanelController::onSnapNotes() {
    std::string why;
    if (!model_.snap_all(why)) held(why);
    refresh();
}

void PitchPanelController::onApply() {
    std::string why;
    if (!model_.apply(why)) held(why);
    refresh();
}

void PitchPanelController::applyReply(uint64_t seq, bool ok, const std::string& message) {
    model_.on_reply(seq, ok, message);
    refresh();
}

void PitchPanelController::onReset() {
    std::string why;
    if (!model_.reset_edits(why)) held(why);
    refresh();
}

void PitchPanelController::onNoticeDismissed() {
    refusal_.clear();
    model_.dismiss_notice();
    refresh();
}

void PitchPanelController::onClosed() {
    model_.end_drag();
    refusal_.clear();
}

}  // namespace sonora::ui
