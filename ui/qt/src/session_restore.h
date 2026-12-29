// SPDX-License-Identifier: GPL-3.0-or-later
//
// Opening Sonora brings back the last session as of its last autosave
// (ADR-0303, plan ui.autosave_restore). The last session is remembered on
// every successful open or save of a named session; at launch, once the
// engine has answered, a FRESH engine (an Untitled session nobody touched)
// is told to open it, with restore, so the newer autosave is what opens and
// the status bar says so. An engine that already holds a session is attached
// to, never replaced: that rule would have protected the session overwritten
// on 2026-11-20.
//
// The engine, the clock and the settings are injected; nothing here waits.
#pragma once

#include <QObject>
#include <QString>
#include <functional>

namespace sonora::ui {

class SessionModel;

// Where "the last session" is kept between runs.
class LastSessionStore {
public:
    virtual ~LastSessionStore() = default;
    virtual QString last() const = 0;
    virtual void set_last(const QString& file) = 0;
};

// QSettings "session/last" of the interface's own organisation and name.
class QSettingsLastSession final : public LastSessionStore {
public:
    QString last() const override;
    void set_last(const QString& file) override;
};

enum class LaunchOutcome {
    Waiting,     // the engine has not answered yet: try again
    Abandoned,   // it never answered in the attempts allowed: launch as today
    Disabled,    // "Reopen last session at launch" is off
    NoLast,      // nothing remembered
    Attached,    // the engine holds a session: nothing replaced
    Missing,     // the file is gone: Untitled, one status line
    Refused,     // the open failed: held notice, Untitled stays
    Opened,      // the session was asked of the engine (restored or not)
};

// `--open FILE`: the file asked for by name, once the engine's document has
// arrived. Before that the engine's own first Snapshot would replace it, or
// the Load be refused. Whatever refuses it is a held notice with the reason.
class RequestedOpen : public QObject {
    Q_OBJECT
public:
    // `opened` runs once, after the session was asked of the engine.
    RequestedOpen(SessionModel& session, QString file, std::function<bool()> ready,
                  std::function<void()> opened, QObject* parent = nullptr);

    // As SessionLaunch's: Waiting, then Opened, Refused or Abandoned.
    LaunchOutcome attempt();
    LaunchOutcome outcome() const { return outcome_; }
    void start_polling(int interval_ms, int max_attempts);

private:
    LaunchOutcome refuse(LaunchOutcome outcome, const QString& why);

    SessionModel& session_;
    QString file_;
    std::function<bool()> ready_;
    std::function<void()> opened_;
    LaunchOutcome outcome_ = LaunchOutcome::Waiting;
    int attempts_left_ = 0;
};

class SessionLaunch : public QObject {
    Q_OBJECT
public:
    // `ready`: the engine's document and session folder have arrived.
    using Ready = std::function<bool()>;
    SessionLaunch(SessionModel& session, LastSessionStore& store, Ready ready,
                  QObject* parent = nullptr);

    // One attempt; the same answer once decided. Called from a timer in the
    // application and directly by tests.
    LaunchOutcome attempt();
    LaunchOutcome outcome() const { return outcome_; }

    // Tries every `interval_ms` until decided, at most `max_attempts` times.
    void start_polling(int interval_ms, int max_attempts);

signals:
    // Polling ended, whatever it decided.
    void decided();

private:
    SessionModel& session_;
    LastSessionStore& store_;
    Ready ready_;
    LaunchOutcome outcome_ = LaunchOutcome::Waiting;
    int attempts_left_ = 0;
};

}  // namespace sonora::ui
