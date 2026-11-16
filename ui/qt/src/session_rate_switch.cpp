// SPDX-License-Identifier: GPL-3.0-or-later
//
// A session at another sample rate (ADR-0270). The engine runs one rate for
// its whole process, so an Open, a New or a New from Template at another
// rate asks it to start again at that rate (engine.rate.switch), and the
// open itself runs once the engine's document arrives at it: after the
// reconnect to the restarted engine, or at once from the fake engine.
#include "session_rate_switch.h"

#include <QMetaObject>
#include <utility>

#include "session_model.h"
#include "session_model_support.h"
#include "shell_model.h"
#include "sonora/api/engine_rate.h"

namespace sonora::ui {

bool SessionModel::switchRateThen(uint32_t rate, const QString& what,
                                  std::function<bool(std::string&)> retry,
                                  const std::string& refusal, std::string& why) {
    if (!api::is_switchable_rate(rate)) {
        why = refusal + "; Sonora runs a session at 44100, 48000, 88200 or 96000 Hz";
        return false;
    }
    if (!rateSwitchAvailable() || !rate_switcher_.request) {
        why = refusal + "; this engine cannot change its sample rate";
        return false;
    }
    std::string not_sent;
    if (!rate_switcher_.request(rate, not_sent)) {
        why = refusal + "; the engine could not be asked to change it: " + not_sent;
        return false;
    }
    rate_open_.rate = rate;
    rate_open_.what = what;
    rate_open_.retry = std::move(retry);
    emit notice(QStringLiteral("Switching the engine to %1 Hz for %2").arg(rate).arg(what));
    return true;
}

void SessionModel::followRateSwitch() {
    if (rate_open_.rate == 0 || rate_retry_queued_ ||
        ctl_.snapshot().settings.sample_rate != rate_open_.rate) {
        return;
    }
    // Not from inside the engine poll that brought the document: the
    // restarted engine's Snapshot arrives in the same poll that then sees
    // the new connection, and the link change drops every model request not
    // yet answered, so a Load sent from here would be lost and the empty
    // document shown (owner, 2026-11-16). Queued, it runs after the poll.
    rate_retry_queued_ = true;
    QMetaObject::invokeMethod(this, [this]() { runRateOpen(); }, Qt::QueuedConnection);
}

void SessionModel::runRateOpen() {
    rate_retry_queued_ = false;
    if (rate_open_.rate == 0 || ctl_.snapshot().settings.sample_rate != rate_open_.rate) return;
    // Taken before it runs: the retry may itself ask for nothing more.
    RateOpen open = std::move(rate_open_);
    rate_open_ = RateOpen{};
    std::string why;
    if (!open.retry(why)) {
        emit heldNotice(open.what + QStringLiteral(" was not opened at %1 Hz: ").arg(open.rate) +
                        q(why));
    }
}

void SessionModel::rateSwitchRefused(const QString& why) {
    if (rate_open_.rate == 0) return;
    const QString what = rate_open_.what;
    const uint32_t rate = rate_open_.rate;
    rate_open_ = RateOpen{};
    emit heldNotice(QStringLiteral("The engine stayed at its rate, so %1 (%2 Hz) was not opened: ")
                        .arg(what)
                        .arg(rate) +
                    why);
}

void link_rate_switch(ShellModel& shell, SessionModel& session) {
    SessionModel::RateSwitcher s;
    s.available = [&shell]() { return shell.engineRuns(api::kCommandSwitchRate); };
    s.request = [&shell](uint32_t rate, std::string& why) {
        if (!shell.engineRuns(api::kCommandSwitchRate)) {
            why = "the engine does not run engine.rate.switch";
            return false;
        }
        shell.invokeWith(QString::fromLatin1(api::kCommandSwitchRate), -1,
                         QString::fromStdString(api::switch_rate_argument(rate)));
        return true;
    };
    session.setRateSwitcher(std::move(s));
    shell.setReplyHook(api::kCommandSwitchRate, [&session](const CommandOutcome& r) {
        if (r.result == DispatchResult::Ok) return;
        session.rateSwitchRefused(QString::fromStdString(
            r.message.empty() ? dispatch_result_text(r.result) : r.message));
    });
}

}  // namespace sonora::ui
