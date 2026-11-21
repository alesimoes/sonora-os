// SPDX-License-Identifier: GPL-3.0-or-later
//
// Runs the optional Claude request off the interface thread (ADR-0307 §5,
// ADR-0155). One request per Suggest, on one worker QThread; the answer comes
// back as a signal on the interface thread. Nothing here is reachable from
// the audio thread, and the interface never blocks on the network.
//
// What the runner guarantees, because a control that lies is worse than one
// that is missing:
//   - switch off: ready() says SwitchedOff, no key is read and no transport
//     is built, so there is no connection to speak of;
//   - the key is read on the interface thread, handed to one job and dropped
//     with it; it is not logged and not in any body (the transport gets it
//     as a separate argument);
//   - cancel drops the answer when it arrives; it does not abort a call that
//     is already on the wire (the transport's 30 s deadline ends it);
//   - a timeout is an API error line, a refusal is a reason, never silence.
#pragma once

#include <QObject>
#include <QThread>
#include <cstdint>
#include <string>

#include "assistant_prefs.h"
#include "claude_job.h"
#include "sonora/assistant/key_store.h"

namespace sonora::ui {

class AssistantRunner : public QObject {
    Q_OBJECT

public:
    // `prefs`, `keys` outlive the runner. `factory` builds the real transport
    // on the worker, on the first request that gets past the checks.
    AssistantRunner(AssistantPrefsStore& prefs, assistant::KeyStore& keys,
                    TransportFactory factory, QObject* parent = nullptr);
    // Waits for a call still on the wire: bounded by the transport's deadline.
    ~AssistantRunner() override;

    // SwitchedOff, NoKey or None: whether a request would be made at all.
    assistant::Unavailable ready() const;
    // Starts one request and returns its ticket. The answer arrives as
    // answered(ticket, ...) unless cancel() or a newer ask() came first.
    std::uint64_t ask(const std::string& features_json, const std::string& intent,
                      const model::Snapshot& at);
    // Drops the answer of the request in flight, if any.
    void cancel();
    bool busy() const { return current_ != 0; }

    // The features and intent of the last ask(), for "What is sent".
    const std::string& last_features() const { return last_features_; }
    const std::string& last_intent() const { return last_intent_; }
    // A new session: what was last asked is about another session.
    void forget_last() {
        last_features_.clear();
        last_intent_.clear();
    }

    AssistantPrefsStore& prefs() { return prefs_; }
    assistant::KeyStore& keys() { return keys_; }

signals:
    void answered(quint64 ticket, const sonora::ui::ClaudeAnswer& answer);

private:
    AssistantPrefsStore& prefs_;
    assistant::KeyStore& keys_;
    TransportFactory factory_;
    QThread thread_;
    QObject* worker_ = nullptr;   // lives on thread_
    std::uint64_t next_ticket_ = 0;
    std::uint64_t current_ = 0;
    std::string last_features_;
    std::string last_intent_;
};

}  // namespace sonora::ui

Q_DECLARE_METATYPE(sonora::ui::ClaudeAnswer)
