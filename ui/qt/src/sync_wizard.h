// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sync Tracks window as steps: 1 Setup, 2 Drums, 3 Review, 4 Done. The
// operator could not guess that a confirmed kit needs a second Analyse, and
// read the first run's figures ("0 of 0 hits moved") as the result. So the
// window shows one step at a time, each with one primary action, and a
// step's content is shown only when what it reads is current:
//
//   Setup  - what to follow, the feel, Align drums, the tempo map. Analyse.
//   Drums  - only with Align drums on: the proposed kit to tick. "Confirm
//            and analyse" confirms it and runs the analysis on it (--kit).
//   Review - reached only with a report made on the current setup and, for
//            the drums, on the confirmed kit. The one place Apply lives.
//   Done   - what changed, how to take it back.
//
// A state layer over SyncTracksController (it owns this object): it reads
// the controller's state and the drums' analysedOnKit and never decides
// what may be applied; the controller's refusals still hold underneath.
// Back is one step back and keeps the report; changing a setting then
// drops it (the controller's invalidate) and lands on Setup.
#pragma once

#include <QObject>
#include <QString>

namespace sonora::ui {

class SyncTracksController;

class SyncWizard : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString step READ step NOTIFY changed)  // setup, drums, review or done
    Q_PROPERTY(int stepIndex READ stepIndex NOTIFY changed)
    Q_PROPERTY(bool drumsStep READ drumsStep NOTIFY changed)  // Align drums is on: step 2 is walked
    Q_PROPERTY(bool canBack READ canBack NOTIFY changed)
    Q_PROPERTY(bool canNext READ canNext NOTIFY changed)  // after Back, forward again to a report still current
    Q_PROPERTY(QString doneText READ doneText NOTIFY changed)

public:
    enum class Step { Setup, Drums, Review, Done };

    explicit SyncWizard(SyncTracksController& c, QObject* parent = nullptr);

    QString step() const;
    int stepIndex() const { return static_cast<int>(step_); }
    Step current() const { return step_; }
    bool drumsStep() const;
    bool canBack() const;
    bool canNext() const;
    QString doneText() const { return done_text_; }

    Q_INVOKABLE void back();
    Q_INVOKABLE void next();
    // Step 2's primary: confirm the ticked kit, then analyse on it.
    Q_INVOKABLE void confirmAndAnalyse();

signals:
    void changed();

private:
    // Where a current report puts the operator: the drums' step until the
    // report was made on the confirmed kit, else Review.
    Step natural() const;
    void follow();
    void go(Step s, bool held);

    SyncTracksController& c_;
    Step step_ = Step::Setup;
    bool held_ = false;     // Back was pressed: the report does not pull the step forward
    bool running_ = false;  // an analysis was running at the last look
    QString done_text_;
};

}  // namespace sonora::ui
