// SPDX-License-Identifier: GPL-3.0-or-later
//
// Qt face of the Sync Tracks window (ADR-0353 Decision 6). `sonora-analyze
// sync-tracks` runs as a separate process through SyncJobRunner, polled from
// a timer on the interface thread, one job at a time; the report becomes a
// preview the operator reads, and Apply submits ONE Compound labelled "Sync
// Tracks" (one undo step). Nothing here waits for the audio thread.
//
// States: Idle -> Analysing -> Preview -> Applying -> Done, or Failed. The
// plan is built on a worker from a copy of the snapshot while the state is
// still Analysing ("Planning"), so a long session does not stall the
// interface. Ids are the one thing a worker may not take: it counts from a
// base reserved here, and the ids it used are then reserved here one by
// one, in order; if any other caller got in between, the plan is built
// again on this thread with real reservations (rare, and measured to be
// well under 100 ms for 40 tracks of 300 regions).
//
// A refusal the operator must see is `notice`, held until dismissed or the
// state changes, never the shell's 2.5 s status line. Opening the window
// starts from nothing: no report, rows or notice of a previous run or
// session stay.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <optional>

#include "edit_controller.h"
#include "sync_drums_controller.h"
#include "sync_wizard.h"
#include "sonora/analyze/sync_tracks_report.h"
#include "sonora/ui_sync_tracks/sync_feel.h"
#include "sonora/ui_sync_tracks/sync_job.h"
#include "sonora/ui_sync_tracks/sync_plan.h"

class QQuickItem;

namespace sonora::ui {

class SyncTracksController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString reference READ reference NOTIFY changed)
    Q_PROPERTY(QString referenceTrack READ referenceTrack NOTIFY changed)
    Q_PROPERTY(QVariantList audioTracks READ audioTracks NOTIFY changed)
    Q_PROPERTY(QString preset READ preset NOTIFY changed)  // tight, natural, loose or custom
    Q_PROPERTY(QString presetCaption READ presetCaption NOTIFY changed)
    Q_PROPERTY(double toleranceMs READ toleranceMs NOTIFY changed)
    Q_PROPERTY(int strengthPercent READ strengthPercent NOTIFY changed)
    Q_PROPERTY(int scanMs READ scanMs NOTIFY changed)
    Q_PROPERTY(int maxLagMs READ maxLagMs NOTIFY changed)
    Q_PROPERTY(QString progressText READ progressText NOTIFY changed)
    // The runner's own count; 0 steps until its first line: the bar is then indeterminate.
    Q_PROPERTY(int progressStep READ progressStep NOTIFY changed)
    Q_PROPERTY(int progressSteps READ progressSteps NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY changed)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    Q_PROPERTY(QStringList notes READ notes NOTIFY changed)
    Q_PROPERTY(bool canAnalyse READ canAnalyse NOTIFY changed)
    Q_PROPERTY(bool canApply READ canApply NOTIFY changed)
    Q_PROPERTY(bool canSetTempo READ canSetTempo NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    // Phase 2, "Align drums" (design 18): its own object, off by default.
    Q_PROPERTY(QObject* drums READ drumsObject CONSTANT)
    // Why Apply would be refused now (the drums' kit, the map), empty when
    // it would not: the Review step shows it instead of a live Apply.
    Q_PROPERTY(QString applyBlocker READ applyBlocker NOTIFY changed)
    // The steps the window walks through (Setup, Drums, Review, Done).
    Q_PROPERTY(QObject* wizard READ wizardObject CONSTANT)

public:
    using RunnerFactory = std::function<std::unique_ptr<ui_sync_tracks::SyncJobRunner>(std::string& why)>;

    struct Hooks {
        std::function<std::string()> session_folder;  // where the engine writes this session
        // The last feel chosen, kept across runs (app settings); unset: Natural every time.
        std::function<bool(ui_sync_tracks::SyncFeel&)> load_feel;
        std::function<void(const ui_sync_tracks::SyncFeel&)> save_feel;
    };

    SyncTracksController(EditController& edit, Hooks hooks, RunnerFactory factory = {}, QObject* parent = nullptr);
    ~SyncTracksController() override;

    QString state() const;
    QString reference() const { return reference_; }
    QString referenceTrack() const { return reference_track_; }
    QVariantList audioTracks() const;
    QString preset() const { return QString::fromStdString(ui_sync_tracks::sync_feel_name(feel_)); }
    QString presetCaption() const { return QString::fromStdString(ui_sync_tracks::sync_feel_caption(feel_)); }
    double toleranceMs() const { return feel_.tolerance_ms; }
    int strengthPercent() const { return static_cast<int>(feel_.strength * 100.0 + 0.5); }
    int scanMs() const { return static_cast<int>(feel_.scan_ms + 0.5); }
    int maxLagMs() const { return static_cast<int>(feel_.max_lag_ms + 0.5); }
    QString progressText() const { return progress_; }
    int progressStep() const { return step_; }
    int progressSteps() const { return steps_; }
    QString notice() const { return notice_; }
    QVariantMap summary() const { return summary_; }
    QVariantList rows() const { return rows_; }
    QStringList notes() const { return notes_; }
    bool canAnalyse() const { return !busy(); }
    bool canApply() const { return state_ == State::Preview && moves_ > 0; }
    bool canSetTempo() const { return tempo_offer_ && (state_ == State::Preview || state_ == State::Done); }
    bool busy() const { return state_ == State::Analysing || state_ == State::Applying; }
    QObject* drumsObject() const { return const_cast<SyncDrumsController*>(&drums_); }
    SyncDrumsController& drums() { return drums_; }
    QString applyBlocker() const;
    QObject* wizardObject() const { return const_cast<SyncWizard*>(&wizard_); }
    SyncWizard& wizard() { return wizard_; }

    // A new window session: nothing of an earlier one stays. Ignored while a job runs.
    Q_INVOKABLE void open();
    Q_INVOKABLE void dismissNotice();
    Q_INVOKABLE void setReference(const QString& mode);  // "auto", "grid" or "track"
    Q_INVOKABLE void setReferenceTrack(const QString& track_id);
    Q_INVOKABLE void setPreset(const QString& name);  // tight, natural or loose
    Q_INVOKABLE void setToleranceMs(double ms);        // the preset becomes "custom" unless it matches one
    Q_INVOKABLE void setStrengthPercent(int percent);
    Q_INVOKABLE void setScanMs(int ms);    // 10..60
    Q_INVOKABLE void setMaxLagMs(int ms);  // 20..120
    Q_INVOKABLE void analyse();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void apply();
    Q_INVOKABLE void setSessionTempo();

    // Tests: runs the timer's work now.
    void pollNow() { poll(); }

signals:
    void changed();

private:
    enum class State { Idle, Analysing, Preview, Applying, Done, Failed };

    struct Prepared {
        ui_sync_tracks::SyncPlan plan;
        std::string why;
        bool ok = false;
        std::size_t ids_used = 0;
        std::uint64_t base = 0;  // reserved before the build; the worker counted from base + 1
        std::uint64_t revision = 0;
    };

    void poll();
    void poll_job();
    void poll_plan();
    void finish_plan(Prepared prepared);
    void start_plan();
    bool build_here(Prepared& out);
    void show_preview();
    void set_state(State s);
    void set_notice(const std::string& text);
    void fail(const std::string& text);
    void set_feel(ui_sync_tracks::SyncFeel f);
    void reset_results();
    bool session_changed() const;
    void invalidate();

    EditController& edit_;
    Hooks hooks_;
    RunnerFactory factory_;
    QTimer timer_;
    State state_ = State::Idle;
    QString reference_ = QStringLiteral("auto");
    QString reference_track_;
    ui_sync_tracks::SyncFeel feel_;
    QString progress_, notice_;
    QVariantMap summary_;
    QVariantList rows_;
    QStringList notes_;
    int moves_ = 0;
    bool tempo_offer_ = false;
    bool cancelled_ = false;
    int step_ = 0, steps_ = 0;

    std::unique_ptr<ui_sync_tracks::SyncJobRunner> runner_;
    analyze::SyncReport report_;
    model::Snapshot analysed_;
    std::uint64_t fingerprint_ = 0;
    std::uint64_t generation_ = 0;
    std::future<Prepared> plan_future_;
    std::optional<Prepared> prepared_;
    SyncDrumsController drums_;
    SyncWizard wizard_;  // after drums_: it listens to both
};

// Sets the window's `syncTracks` property; the caller keeps the result alive.
std::unique_ptr<SyncTracksController> attach_sync_tracks(QQuickItem* root, EditController& edit,
                                                         SyncTracksController::Hooks hooks);

}  // namespace sonora::ui
