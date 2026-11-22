// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the operator's own Claude Code looks like from here (ADR-0332 §4): the
// state Settings > Assistant shows with its Re-check button, and the reason
// the Mix Assistant window prints when the Claude layer cannot answer. The
// probe (`claude --version`, `claude auth status --json`) blocks on child
// processes, so it runs on the injected JobRunner and the answer is posted
// back to this object's thread; the interface never waits on it. Nothing the
// CLI prints is kept or logged beyond its version string.
#pragma once

#include <QObject>
#include <QString>
#include <memory>

#include "sonora/assistant/claude_cli_engine.h"
#include "sonora/assistant/claude_engine.h"

namespace sonora::ui {

class ClaudeStatusModel : public QObject {
    Q_OBJECT
    // "unchecked", "checking", "available", "notInstalled", "tooOld",
    // "notLoggedIn", "noClaudeCode" or "error".
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString stateText READ stateText NOTIFY changed)
    Q_PROPERTY(QString helpText READ helpText NOTIFY changed)
    Q_PROPERTY(bool checking READ checking NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)

public:
    enum class State { Unchecked, Checking, Available, NotInstalled, TooOld, NotLoggedIn,
                       NoClaudeCode, Error };

    // Both must outlive an in-flight probe: the owner destroys this first, and
    // the runner joins its workers before the engine goes.
    ClaudeStatusModel(assistant::ClaudeEngine& engine, assistant::JobRunner& jobs,
                      QObject* parent = nullptr);
    ~ClaudeStatusModel() override;

    State status() const { return state_; }
    QString state() const;
    QString stateText() const;
    QString helpText() const;
    bool checking() const { return state_ == State::Checking; }
    bool available() const { return state_ == State::Available; }
    // The Mix Assistant's reason, said after "Claude layer unavailable: ".
    QString reason() const;

    // Starts the probe unless one is running. Never blocks.
    Q_INVOKABLE void recheck();
    // The first probe only: a window calls it when it opens.
    Q_INVOKABLE void ensureChecked();

    // The pure mapping, public so a test pins every state without a probe.
    static State state_from(const assistant::EngineStatus& s);

signals:
    void changed();

private:
    struct Mailbox;
    void apply(const assistant::EngineStatus& s);

    assistant::ClaudeEngine& engine_;
    assistant::JobRunner& jobs_;
    State state_ = State::Unchecked;
    QString version_;
    std::shared_ptr<Mailbox> mailbox_;
};

}  // namespace sonora::ui
