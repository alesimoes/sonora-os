// SPDX-License-Identifier: GPL-3.0-or-later
#include "assistant_runner.h"

#include <QMetaObject>
#include <algorithm>
#include <utility>

namespace sonora::ui {

AssistantRunner::AssistantRunner(AssistantPrefsStore& prefs, assistant::KeyStore& keys,
                                 TransportFactory factory, QObject* parent)
    : QObject(parent), prefs_(prefs), keys_(keys), factory_(std::move(factory)) {
    worker_ = new QObject;
    worker_->moveToThread(&thread_);
    thread_.start();
}

AssistantRunner::~AssistantRunner() {
    thread_.quit();
    thread_.wait();
    delete worker_;
}

assistant::Unavailable AssistantRunner::ready() const {
    if (!prefs_.enabled()) return assistant::Unavailable::SwitchedOff;
    if (!keys_.has_key()) return assistant::Unavailable::NoKey;
    return assistant::Unavailable::None;
}

std::uint64_t AssistantRunner::ask(const std::string& features_json, const std::string& intent,
                                   const model::Snapshot& at) {
    ClaudeJob job;
    job.settings.enabled = prefs_.enabled();
    // Read only while the switch is on, and only here, on the interface
    // thread: the worker never touches the store.
    if (job.settings.enabled && !keys_.load(job.key)) job.key.clear();
    job.transport = factory_;
    job.model = prefs_.model();
    job.features_json = features_json;
    job.intent = intent;
    job.at = at;
    last_features_ = features_json;
    last_intent_ = intent;

    const std::uint64_t ticket = ++next_ticket_;
    current_ = ticket;
    QMetaObject::invokeMethod(
        worker_,
        [this, ticket, job = std::move(job)]() mutable {
            ClaudeAnswer answer = run_claude_job(job);
            // Best effort: the key does not outlive the request in this job.
            std::fill(job.key.begin(), job.key.end(), '\0');
            QMetaObject::invokeMethod(
                this,
                [this, ticket, answer = std::move(answer)]() {
                    if (ticket != current_) return;   // cancelled or superseded
                    current_ = 0;
                    emit answered(ticket, answer);
                },
                Qt::QueuedConnection);
        },
        Qt::QueuedConnection);
    return ticket;
}

void AssistantRunner::cancel() { current_ = 0; }

}  // namespace sonora::ui
