// SPDX-License-Identifier: GPL-3.0-or-later
//
// Opening, analysis and the pitched verdict. The panel's gestures are in
// pitch_panel_gestures.cpp.
#include "pitch_panel_controller.h"

#include <QByteArray>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QThread>
#include <QUrl>
#include <cstdio>

#include "pitch_panel_view.h"
#include "sonora/pitch/segment.h"
#include "sonora/ui_pitch/pitch_panel.h"

namespace sonora::ui {

struct PitchPanelController::Job {
    PitchCapture capture;
    pitch::VoiceAnalysis analysis;
    std::string why;
    bool ok = false;
};

PitchPanelController::PitchPanelController(Capture capture, Capability capability, QObject* parent)
    : QObject(parent),
      capture_(std::move(capture)),
      capability_(std::move(capability)),
      analyser_(pitch::analyse_voice),
      runner_([](std::function<void()> work, std::function<void()> done) {
          work();
          done();
      }) {}

PitchPanelController::~PitchPanelController() {
    // An analysis still running owns only its job, but its thread is ours.
    for (QThread* t : findChildren<QThread*>()) t->wait();
}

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

const PitchPanelController::Verdict& PitchPanelController::verdict() const {
    const uint64_t key = region_key_ ? region_key_() : 0;
    if (verdict_.known && region_key_ && verdict_.key == key) return verdict_;
    verdict_ = Verdict();
    verdict_.known = true;
    verdict_.key = key;
    PitchCapture cap;
    std::string why;
    if (!capture_ || !capture_(cap, why)) return verdict_;  // unreadable: the panel says so
    // A cheap pass for the menu: the interface's thread is waiting for it.
    pitch::YinConfig config;
    config.hop_ms = 10.0;
    config.min_hz = 100.0;
    pitch::YinTracker yin(config);
    pitch::Contour contour;
    std::vector<pitch::Note> notes;
    if (!yin.track(cap.mono, cap.region.rate, contour, why) ||
        !pitch::segment_notes(contour, notes, why)) {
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
    ++generation_;
    model_.reset_session();
    refusal_.clear();
    tuned_ = false;
    split_frame_ = 0;
    model_.set_capability(capability_());
    PitchCapture cap;
    std::string why;
    if (!capture_ || !capture_(cap, why)) {
        refusal_ = why.empty() ? "Select a region to edit its pitch" : why;
        refresh();
    } else {
        analyse(std::move(cap));
    }
    QMetaObject::invokeMethod(panel_, "show");
    return true;
}

void PitchPanelController::analyse(PitchCapture capture) {
    model_.analysing(capture.region);
    tuned_ = capture.tuned;
    refresh();
    auto job = std::make_shared<Job>();
    job->capture = std::move(capture);
    const uint64_t generation = generation_;
    runner_(
        [job, analyser = analyser_] {
            const PitchCapture& c = job->capture;
            job->ok = analyser(c.mono, c.region.rate, c.config, job->analysis, job->why);
        },
        [this, job, generation] { analysed(*job, generation); });
}

void PitchPanelController::analysed(const Job& job, uint64_t generation) {
    if (generation != generation_) return;
    if (!job.ok) {
        model_.fail(job.why.empty() ? "pitch: the take could not be analysed" : job.why);
    } else {
        std::string why;  // a refusal is held by the model
        if (model_.open(job.capture.region, job.analysis, job.capture.saved, why)) {
            time_.reset(model_.analysis().contour.length, model_.analysis().contour.rate);
        }
    }
    refresh();
}

ui_pitch::PitchViewport PitchPanelController::viewport() const {
    return ui_pitch::fit_viewport(model_, panel_->property("canvasWidth").toDouble(),
                                  panel_->property("canvasHeight").toDouble(), time_);
}

void PitchPanelController::refresh() {
    if (panel_ == nullptr) return;
    // The rows stay put under a drag, so the note moves and not the roll.
    show_pitch_model(panel_, model_, model_.dragging() ? drag_view_ : viewport());
    const uint64_t region = model_.region().id;
    panel_->setProperty("tunedBefore", host_.tuned && region != 0 ? host_.tuned(region) : tuned_);
    panel_->setProperty("undoText", host_.undo_text
                                        ? QString::fromStdString(host_.undo_text())
                                        : QString());
    panel_->setProperty("canUndo", !model_.pending() && host_.can_undo && host_.can_undo());
    if (!refusal_.empty()) panel_->setProperty("notice", QString::fromStdString(refusal_));
}

void PitchPanelController::applyReply(uint64_t seq, bool ok, const std::string& message) {
    if (ok && model_.pending()) tuned_ = true;
    model_.on_reply(seq, ok, message);
    refresh();
}

void PitchPanelController::sessionOpened() {
    ++generation_;
    verdict_ = Verdict();
    model_.reset_session();
    refusal_.clear();
    tuned_ = false;
    if (panel_ != nullptr && panel_->isVisible()) QMetaObject::invokeMethod(panel_, "close");
}

}  // namespace sonora::ui
