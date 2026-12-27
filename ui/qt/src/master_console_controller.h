// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master button of AS Mastering in the interface (ADR-0389 section 10).
// One press: the engine renders the main mix as it enters the console
// (mix.bounce before=<insert>), `sonora-analyze master2` measures it and
// decides the stages, and the settings are applied as ONE gesture, so the
// engine gets one SetInsertParams. Parameters come out, never audio.
//
// - A stage marked manual is never written, also when it became manual while
//   the analysis ran.
// - Undo puts back the values the last press replaced. Plug-in values are
//   mix state, outside Edit > Undo (model/operations.h), so the console
//   carries its own.
// - The reasons are kept as the console's profile (its "profile" file slot),
//   so they are there again when the session is opened, and the full report
//   is written to the session's Mastering folder.
// - A/B, Delta and Check are for listening: they go off when a session opens.
//
// Interface thread only; the slow parts are polled.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "insert_controller.h"
#include "master_console_runner.h"
#include "sonora/ui_mix_balance/mix_balance_runner.h"
#include "trim_files.h"

namespace sonora::ui {

class MasterConsoleController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    // What is happening, or why the last press did not end well; empty at rest.
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool failed READ failed NOTIFY changed)
    // Why the button cannot work for the console shown; empty when it can.
    Q_PROPERTY(QString unavailable READ unavailable NOTIFY changed)
    // One line per stage, 14 of them; empty where no press has said anything.
    Q_PROPERTY(QStringList reasons READ reasons NOTIFY changed)
    Q_PROPERTY(QStringList fixInMix READ fixInMix NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)

public:
    static constexpr int kStages = 14;
    static constexpr int kPollMs = 100;

    struct Hooks {
        // Renders the main mix before an insert of the Master; null with `why`.
        std::function<std::unique_ptr<ui_mix_balance::TrackRenderer>(std::string& why)> make_render;
        std::function<std::unique_ptr<MasterConsoleRunner>(std::string& why)> make_runner;
        std::function<std::string()> session_folder;
        TrimFiles::Link files;  // `hold` is also where a failed press is held
        bool timer = true;      // off in tests, which call pollNow()
    };

    MasterConsoleController(InsertController& inserts, Hooks hooks, QObject* parent = nullptr);
    ~MasterConsoleController() override;

    bool busy() const { return phase_ != Phase::Idle; }
    QString status() const { return status_; }
    bool failed() const { return failed_; }
    QString unavailable() const;
    QStringList reasons() const;
    QStringList fixInMix() const;
    QString summary() const;
    bool canUndo() const;

    // The console the panel shows: InsertController's strip and slot.
    Q_INVOKABLE void show(int strip, int slot);
    Q_INVOKABLE void master();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void undo();

    void pollNow();
    // The reply to a plugin.file.get or set this object sent; else false.
    bool onFileReply(uint64_t seq, bool ok, const std::string& message);
    // The document or the catalog moved.
    void documentChanged();
    void sessionOpened();

signals:
    void changed();

private:
    enum class Phase { Idle, Rendering, Analysing };
    using Values = std::map<std::string, float>;
    // What is known of one console, for this session.
    struct Known {
        std::array<QString, kStages> reasons;
        QStringList fix;
        QString summary;
        Values before;               // what the last press replaced
        std::string profile_before;  // the slot's file before it
        std::string profile;         // the file its reasons were read from
        bool can_undo = false;
    };

    const api::PluginInfo* console(model::Id insert) const;
    bool on_master(model::Id insert) const;
    MasterConsoleRequest request_for(model::Id insert, const std::string& mix) const;
    void begin_analysis();
    void apply(const MasterConsoleOutcome& o);
    // Sets every value that differs, as one gesture. `was` gets the old ones.
    bool set_values(model::Id insert, const Values& wanted, Values* was, std::string& why);
    void keep_files(model::Id insert, const MasterConsoleOutcome& o);
    void read_profile_reasons(model::Id insert);
    void release_auditions();
    void end(const QString& status, bool failed);

    InsertController& inserts_;
    Hooks hooks_;
    TrimFiles files_;
    QTimer timer_;
    std::map<model::Id, Known> known_;
    model::Id shown_ = 0;
    model::Id target_ = 0;  // the console being mastered
    uint64_t generation_ = 0;
    bool auditions_pending_ = true;
    Phase phase_ = Phase::Idle;
    QString status_;
    bool failed_ = false;
    std::unique_ptr<ui_mix_balance::TrackRenderer> render_;
    std::unique_ptr<MasterConsoleRunner> runner_;
};

}  // namespace sonora::ui
