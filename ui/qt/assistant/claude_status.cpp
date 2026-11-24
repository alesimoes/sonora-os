// SPDX-License-Identifier: GPL-3.0-or-later
#include "claude_status.h"

#include <QMetaObject>
#include <mutex>

namespace sonora::ui {

using assistant::Unavailable;

// The worker's only way back: the model clears `target` under the lock when it
// dies, so a late probe result is dropped instead of reaching a dead object.
struct ClaudeStatusModel::Mailbox {
    std::mutex mutex;
    ClaudeStatusModel* target = nullptr;
};

ClaudeStatusModel::ClaudeStatusModel(assistant::ClaudeEngine& engine, assistant::JobRunner& jobs,
                                     QObject* parent)
    : QObject(parent), engine_(engine), jobs_(jobs), mailbox_(std::make_shared<Mailbox>()) {
    mailbox_->target = this;
}

ClaudeStatusModel::~ClaudeStatusModel() {
    std::lock_guard<std::mutex> lock(mailbox_->mutex);
    mailbox_->target = nullptr;
}

ClaudeStatusModel::State ClaudeStatusModel::state_from(const assistant::EngineStatus& s) {
    switch (s.reason) {
    case Unavailable::None: return State::Available;
    case Unavailable::NotLoggedIn: return State::NotLoggedIn;
    case Unavailable::NotEntitled: return State::NoClaudeCode;
    // probe() reports a CLI older than the minimum as NotInstalled but with
    // the version it found; "not found" has none.
    case Unavailable::NotInstalled:
        return s.installed && !s.version.empty() ? State::TooOld : State::NotInstalled;
    default: return State::Error;
    }
}

QString ClaudeStatusModel::state() const {
    switch (state_) {
    case State::Unchecked: return QStringLiteral("unchecked");
    case State::Checking: return QStringLiteral("checking");
    case State::Available: return QStringLiteral("available");
    case State::NotInstalled: return QStringLiteral("notInstalled");
    case State::TooOld: return QStringLiteral("tooOld");
    case State::NotLoggedIn: return QStringLiteral("notLoggedIn");
    case State::NoClaudeCode: return QStringLiteral("noClaudeCode");
    case State::Error: return QStringLiteral("error");
    }
    return QStringLiteral("error");
}

QString ClaudeStatusModel::stateText() const {
    switch (state_) {
    case State::Unchecked: return QStringLiteral("Not checked yet");
    case State::Checking: return QStringLiteral("Checking...");
    case State::Available: return QStringLiteral("Available");
    case State::NotInstalled: return QStringLiteral("Not installed");
    case State::TooOld: return QStringLiteral("Too old (%1)").arg(version_);
    case State::NotLoggedIn: return QStringLiteral("Not logged in");
    case State::NoClaudeCode: return QStringLiteral("Plan without Claude Code");
    case State::Error: return QStringLiteral("Could not check");
    }
    return {};
}

QString ClaudeStatusModel::helpText() const {
    const QString min = QString::fromLatin1(assistant::kMinClaudeCodeVersion);
    switch (state_) {
    case State::Unchecked:
    case State::Checking:
        return QStringLiteral("Looking for Claude Code on this machine. Nothing is sent.");
    case State::Available:
        return QStringLiteral("Claude Code %1 is installed and logged in. Sonora runs it on this "
                              "machine with your own account.").arg(version_);
    case State::NotInstalled:
        return QStringLiteral("Claude Code was not found on this machine. Install it, run `claude` "
                              "in a terminal and log in, then press Re-check.");
    case State::TooOld:
        return QStringLiteral("This Claude Code is older than %1, the oldest Sonora works with. "
                              "Update it, then press Re-check.").arg(min);
    case State::NotLoggedIn:
        return QStringLiteral("Claude Code is installed but not logged in. Run `claude` in a "
                              "terminal and log in, then press Re-check.");
    case State::NoClaudeCode:
        return QStringLiteral("You are logged in, but this account's plan does not include "
                              "Claude Code. Run `claude` in a terminal and log in with an account "
                              "that has it, then press Re-check.");
    case State::Error:
        return QStringLiteral("Claude Code did not answer the check as expected. Run `claude` in "
                              "a terminal to see what it says, then press Re-check.");
    }
    return {};
}

QString ClaudeStatusModel::reason() const {
    switch (state_) {
    case State::Unchecked:
    case State::Checking: return QStringLiteral("still checking Claude Code");
    case State::Available: return {};
    case State::NotInstalled: return QStringLiteral("Claude Code is not installed");
    case State::TooOld:
        return QStringLiteral("Claude Code %1 is too old (needs %2 or newer)")
            .arg(version_, QString::fromLatin1(assistant::kMinClaudeCodeVersion));
    case State::NotLoggedIn:
        return QStringLiteral("Claude Code is not logged in (run `claude` in a terminal)");
    case State::NoClaudeCode: return QStringLiteral("your plan does not include Claude Code");
    case State::Error: return QStringLiteral("Claude Code could not be checked");
    }
    return {};
}

void ClaudeStatusModel::ensureChecked() {
    if (state_ == State::Unchecked) recheck();
}

void ClaudeStatusModel::recheck() {
    if (state_ == State::Checking) return;
    state_ = State::Checking;
    emit changed();
    assistant::ClaudeEngine* engine = &engine_;
    const std::shared_ptr<Mailbox> box = mailbox_;
    jobs_.post([engine, box]() {
        const assistant::EngineStatus found = engine->probe();
        std::lock_guard<std::mutex> lock(box->mutex);
        if (!box->target) return;
        ClaudeStatusModel* target = box->target;
        QMetaObject::invokeMethod(
            target, [target, found]() { target->apply(found); }, Qt::QueuedConnection);
    });
}

void ClaudeStatusModel::apply(const assistant::EngineStatus& s) {
    state_ = state_from(s);
    version_ = QString::fromStdString(s.version);
    emit changed();
}

}  // namespace sonora::ui
