// SPDX-License-Identifier: GPL-3.0-or-later
#include "stem_split_controller.h"

namespace sonora::ui {
using ui_stems::Method;
using ui_stems::Phase;

StemSplitController::StemSplitController(stems::StemFileWriter& writer,
                                         ui_stems::SeparatorFactory factory, Capture capture,
                                         QObject* parent)
    : QObject(parent), model_(writer, std::move(factory)), capture_(std::move(capture)) {
    timer_.setInterval(50);
    connect(&timer_, &QTimer::timeout, this, &StemSplitController::poll);
}

QString StemSplitController::status() const { return QString::fromStdString(model_.status()); }

QString StemSplitController::notice() const {
    return QString::fromStdString(capture_notice_.empty() ? model_.notice() : capture_notice_);
}

QString StemSplitController::caveat() const {
    return ui_stems::method_caveat(model_.method());
}

QStringList StemSplitController::methods() const {
    return {ui_stems::method_label(Method::HarmonicPercussive),
            ui_stems::method_label(Method::VocalCentre)};
}

void StemSplitController::setMethod(int m) {
    if (busy() || m < 0 || m > 1) return;
    model_.set_method(static_cast<Method>(m));
    emit changed();
}

void StemSplitController::open() {
    if (busy()) return;
    model_.reset();
    importer_.reset();
    capture_notice_.clear();
    emit changed();
}

bool StemSplitController::start() {
    if (busy()) return false;
    capture_notice_.clear();
    StemCapture cap;
    std::string why;
    if (!capture_ || !capture_(cap, why)) {
        capture_notice_ = why.empty() ? "Select a region to split" : why;
        emit changed();
        return false;
    }
    importer_ = std::move(cap.importer);
    const bool ok = model_.start(std::move(cap.audio), cap.dest_dir, *importer_);
    if (ok) timer_.start();
    emit changed();
    return ok;
}

void StemSplitController::dismissNotice() {
    capture_notice_.clear();
    model_.dismiss_notice();
    emit changed();
}

void StemSplitController::poll() {
    if (model_.running()) {
        emit changed();
        return;
    }
    finishNow();
}

Phase StemSplitController::finishNow() {
    timer_.stop();
    const Phase p = model_.finish();
    importer_.reset();
    emit changed();
    if (p == Phase::Done) emit split(model_.tracks_added());
    return p;
}

}  // namespace sonora::ui
