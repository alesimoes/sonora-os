// SPDX-License-Identifier: GPL-3.0-or-later
#include "sync_wizard.h"

#include <algorithm>

#include "sync_tracks_controller.h"

namespace sonora::ui {

SyncWizard::SyncWizard(SyncTracksController& c, QObject* parent) : QObject(parent), c_(c) {
    connect(&c_, &SyncTracksController::changed, this, [this] { follow(); });
    connect(&c_.drums(), &SyncDrumsController::changed, this, [this] { follow(); });
}

QString SyncWizard::step() const {
    switch (step_) {
        case Step::Setup: return QStringLiteral("setup");
        case Step::Drums: return QStringLiteral("drums");
        case Step::Review: return QStringLiteral("review");
        case Step::Done: return QStringLiteral("done");
    }
    return {};
}

bool SyncWizard::drumsStep() const { return c_.drums().alignDrums(); }

SyncWizard::Step SyncWizard::natural() const {
    return drumsStep() && !c_.drums().analysedOnKit() ? Step::Drums : Step::Review;
}

bool SyncWizard::canBack() const {
    return !c_.busy() && (step_ == Step::Drums || step_ == Step::Review);
}

bool SyncWizard::canNext() const {
    return !c_.busy() && held_ && c_.state() == QLatin1String("preview") && natural() > step_;
}

void SyncWizard::go(Step s, bool held) {
    if (s == step_ && held == held_) return;
    step_ = s;
    held_ = held;
    emit changed();
}

void SyncWizard::follow() {
    const QString state = c_.state();
    const bool was_running = running_;
    running_ = state == QLatin1String("analysing");
    if (running_ || state == QLatin1String("applying")) {
        emit changed();  // canBack, canNext
        return;
    }
    if (state == QLatin1String("done")) {
        if (step_ != Step::Done) done_text_ = c_.notice();
        go(Step::Done, false);
        emit changed();
        return;
    }
    if (state == QLatin1String("preview")) {
        // A fresh report pulls the step forward; after Back it does not,
        // and a kit edit can only send it back, never past what is current.
        if (was_running || !held_) go(natural(), false);
        else go(std::min(step_, natural()), held_);
        emit changed();
        return;
    }
    // Idle or failed: there is no report to show.
    done_text_.clear();
    go(Step::Setup, false);
    emit changed();
}

void SyncWizard::back() {
    if (!canBack()) return;
    go(step_ == Step::Review && drumsStep() ? Step::Drums : Step::Setup, true);
}

void SyncWizard::next() {
    if (!canNext()) return;
    const Step to = step_ == Step::Setup && drumsStep() ? Step::Drums : natural();
    go(to, to != natural());
}

void SyncWizard::confirmAndAnalyse() {
    if (c_.busy() || step_ != Step::Drums) return;
    auto& drums = c_.drums();
    drums.confirmKit();
    if (!drums.kitConfirmed()) return;  // refused with a held notice
    c_.analyse();
}

}  // namespace sonora::ui
