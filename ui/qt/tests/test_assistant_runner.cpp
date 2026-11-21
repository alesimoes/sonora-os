// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Claude job and the runner (claude.assistant, slice U1) against a
// FakeTransport: no test opens a socket or needs a key.
//   - switch off: no transport is built, no key is read, no call is made;
//   - switch on without a key: a reason, not a call;
//   - a scripted reply becomes steps in the engine's member shape;
//   - a refused reply keeps its reason; a timeout is an API error;
//   - the key reaches the transport and no body, log or answer;
//   - a cancelled answer is dropped, never delivered later.
#include <QGuiApplication>
#include <QTest>
#include <QtGlobal>
#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "assistant_rig.h"
#include "assistant_runner.h"
#include "sonora/assistant/key_store.h"

// The transport's own default model, where this build has the network half.
#if __has_include("messages_api.h")
#include "messages_api.h"
#define HAVE_MESSAGES_API 1
#endif

using namespace sonora;
using namespace sonora::ui;
using namespace assistant_rig;

namespace {

int failures = 0;

const char* const kKey = "sk-test-0123456789abcdef";

// Counts the reads the runner makes, to prove an off switch reads nothing.
class CountingKeys final : public assistant::KeyStore {
public:
    bool has_key() const override { return inner_.has_key(); }
    bool load(std::string& key) const override {
        ++loads;
        return inner_.load(key);
    }
    bool save(const std::string& key, std::string& error) override { return inner_.save(key, error); }
    void clear() override { inner_.clear(); }
    mutable int loads = 0;

private:
    assistant::MemoryKeyStore inner_;
};

struct Job {
    assistant::FakeTransport transport;
    int built = 0;
    std::string built_for;
    ClaudeJob job;
    model::Snapshot at = session();
    Job() {
        job.settings.enabled = true;
        job.key = kKey;
        job.features_json = features(at);
        job.at = at;
        job.model = "a-model";
        job.transport = [this](const std::string& model) -> std::unique_ptr<assistant::HttpTransport> {
            ++built;
            built_for = model;
            return std::make_unique<Forward>(transport);
        };
    }
};

void switch_off_builds_nothing() {
    Job j;
    j.job.settings.enabled = false;
    j.transport.reply(200, claude_reply());
    const ClaudeAnswer a = run_claude_job(j.job);
    CHECK(a.why == assistant::Unavailable::SwitchedOff && a.steps.empty());
    CHECK(j.built == 0 && j.transport.calls() == 0);
}

void no_key_is_a_reason_not_a_call() {
    Job j;
    j.job.key.clear();
    const ClaudeAnswer a = run_claude_job(j.job);
    CHECK(a.why == assistant::Unavailable::NoKey);
    CHECK(j.built == 0 && j.transport.calls() == 0);
}

void a_scripted_reply_becomes_steps_in_the_engines_shape() {
    Job j;
    j.job.intent = "vocal forward";
    j.transport.reply(200, claude_reply());
    const ClaudeAnswer a = run_claude_job(j.job);
    CHECK(a.why == assistant::Unavailable::None);
    CHECK(a.steps.size() == 1 && a.steps[0].id == "claude.1");
    CHECK(a.steps[0].title == "Lift the vocal 1.5 dB");
    CHECK(a.base_revision == j.at.revision);
    CHECK(a.steps[0].members.size() == 1);
    model::Operation op;
    std::string why;
    CHECK(model::decode_operation(a.steps[0].members[0], op, why));
    const auto* set = op.get_if<model::SetMix>();
    CHECK(set != nullptr && set->mix.track == 1 && set->mix.gain_db == 1.5f);
    CHECK(j.transport.calls() == 1 && j.built == 1 && j.built_for == "a-model");
    // The intent is data in the body; the key is a separate argument.
    CHECK(j.transport.last_body().find("vocal forward") != std::string::npos);
    CHECK(j.transport.last_key() == kKey);
    CHECK(j.transport.last_body().find(kKey) == std::string::npos);
    CHECK(a.detail.find(kKey) == std::string::npos);
}

void a_refused_reply_keeps_its_reason() {
    Job j;
    j.transport.reply(200, R"({"steps":[{"op":"set_master_gain","gain_db":24}]})");
    ClaudeAnswer a = run_claude_job(j.job);
    // An op outside the four a reply may use refuses the whole reply.
    CHECK(a.why == assistant::Unavailable::BadReply && a.steps.empty());
    CHECK(!a.detail.empty());
    j.transport.reply(200, "nope");
    CHECK(run_claude_job(j.job).why == assistant::Unavailable::BadReply);
    j.transport.reply(401, "");
    CHECK(run_claude_job(j.job).why == assistant::Unavailable::BadKey);
    j.transport.fail(assistant::TransportStatus::Offline);
    CHECK(run_claude_job(j.job).why == assistant::Unavailable::Offline);
}

void a_timeout_is_an_api_error() {
    Job j;
    j.transport.fail(assistant::TransportStatus::Timeout);
    const ClaudeAnswer a = run_claude_job(j.job);
    CHECK(a.why == assistant::Unavailable::ApiError && a.steps.empty());
}

void features_that_do_not_read_are_refused_by_name() {
    Job j;
    j.job.features_json = "{not json";
    j.transport.reply(200, claude_reply());
    const ClaudeAnswer a = run_claude_job(j.job);
    CHECK(a.why == assistant::Unavailable::ApiError);
    CHECK(a.detail.find("session features") != std::string::npos);
    CHECK(j.transport.calls() == 0);
}

void a_build_with_no_transport_says_it_has_no_tls() {
    Job j;
    j.job.transport = {};
    const ClaudeAnswer a = run_claude_job(j.job);
    CHECK(a.why == assistant::Unavailable::NoTls && a.steps.empty());
    CHECK(std::string(assistant::unavailable_text(a.why)) == "Claude: this build has no TLS");
    // The transport's own refusal reads the same, and nothing was sent.
    Job k;
    k.transport.fail(assistant::TransportStatus::NoTls);
    CHECK(run_claude_job(k.job).why == assistant::Unavailable::NoTls);
}

void the_default_model_is_the_transports_own() {
#ifdef HAVE_MESSAGES_API
    CHECK(std::string(kDefaultAssistantModel) == assistant::kDefaultClaudeModel);
#endif
    CHECK(MemoryAssistantPrefs().model() == kDefaultAssistantModel);
}

void the_intent_is_cut_on_a_character() {
    std::string text;
    for (int i = 0; i < 400; ++i) text += "\xC3\xA9";   // 400 two-byte characters
    const std::string cut = clamp_intent(text);
    CHECK(cut.size() == 600);
    CHECK(clamp_intent("short") == "short");
}

struct Runner {
    MemoryAssistantPrefs prefs;
    CountingKeys keys;
    assistant::FakeTransport transport;
    std::atomic<int> built{0};
    std::string built_for;
    AssistantRunner runner{
        prefs, keys, [this](const std::string& model) -> std::unique_ptr<assistant::HttpTransport> {
            ++built;
            built_for = model;
            return std::make_unique<Forward>(transport);
        }};
    std::vector<std::pair<quint64, ClaudeAnswer>> answers;
    model::Snapshot at = session();
    Runner() {
        QObject::connect(&runner, &AssistantRunner::answered, &runner,
                         [this](quint64 ticket, const ClaudeAnswer& a) {
                             answers.emplace_back(ticket, a);
                         });
    }
    // Returns as soon as `count` answers are in; the wait is on the event.
    bool wait_for(std::size_t count) {
        return QTest::qWaitFor([&] { return answers.size() >= count; }, std::chrono::seconds(20));
    }
};

void the_runner_with_the_switch_off_reads_nothing() {
    Runner r;
    std::string err;
    r.keys.save(kKey, err);
    r.transport.reply(200, claude_reply());
    CHECK(r.runner.ready() == assistant::Unavailable::SwitchedOff);
    r.runner.ask(features(r.at), "", r.at);
    CHECK(r.wait_for(1));
    CHECK(r.answers.size() == 1 && r.answers[0].second.why == assistant::Unavailable::SwitchedOff);
    CHECK(r.built == 0 && r.transport.calls() == 0 && r.keys.loads == 0);
}

void the_runner_answers_on_the_interface_thread() {
    Runner r;
    std::string err;
    r.keys.save(kKey, err);
    r.prefs.set_enabled(true);
    r.transport.reply(200, claude_reply());
    CHECK(r.runner.ready() == assistant::Unavailable::None);
    const quint64 ticket = r.runner.ask(features(r.at), "vocal forward", r.at);
    CHECK(r.runner.busy());
    CHECK(r.wait_for(1));
    CHECK(r.answers[0].first == ticket && r.answers[0].second.steps.size() == 1);
    // The model the operator named is the one the transport is built for.
    CHECK(r.built_for == kDefaultAssistantModel);
    CHECK(!r.runner.busy());
    CHECK(r.runner.last_intent() == "vocal forward" && !r.runner.last_features().empty());
    r.runner.forget_last();
    CHECK(r.runner.last_features().empty());
}

void no_key_is_a_line_and_the_transport_is_untouched() {
    Runner r;
    r.prefs.set_enabled(true);
    CHECK(r.runner.ready() == assistant::Unavailable::NoKey);
    r.runner.ask(features(r.at), "", r.at);
    CHECK(r.wait_for(1));
    CHECK(r.answers[0].second.why == assistant::Unavailable::NoKey);
    CHECK(r.built == 0 && r.transport.calls() == 0);
}

void a_cancelled_answer_is_dropped() {
    Runner r;
    std::string err;
    r.keys.save(kKey, err);
    r.prefs.set_enabled(true);
    r.transport.reply(200, claude_reply());
    const quint64 first = r.runner.ask(features(r.at), "", r.at);
    r.runner.cancel();
    CHECK(!r.runner.busy());
    // The worker takes jobs in order, so the second answer arriving means the
    // first was already delivered, or dropped: it must have been dropped.
    const quint64 second = r.runner.ask(features(r.at), "", r.at);
    CHECK(r.wait_for(1));
    CHECK(r.answers.size() == 1 && r.answers[0].first == second && second != first);
}

QStringList* g_log = nullptr;
void capture(QtMsgType, const QMessageLogContext&, const QString& msg) { g_log->append(msg); }

void the_key_is_in_no_log() {
    QStringList log;
    g_log = &log;
    const QtMessageHandler previous = qInstallMessageHandler(capture);
    {
        Runner r;
        std::string err;
        r.keys.save(kKey, err);
        r.prefs.set_enabled(true);
        r.transport.fail(assistant::TransportStatus::Failed);
        r.runner.ask(features(r.at), "", r.at);
        CHECK(r.wait_for(1));
        CHECK(r.answers[0].second.detail.find(kKey) == std::string::npos);
    }
    qInstallMessageHandler(previous);
    g_log = nullptr;
    for (const QString& line : log) CHECK(!line.contains(QLatin1String(kKey)));
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    switch_off_builds_nothing();
    no_key_is_a_reason_not_a_call();
    a_scripted_reply_becomes_steps_in_the_engines_shape();
    a_refused_reply_keeps_its_reason();
    a_timeout_is_an_api_error();
    features_that_do_not_read_are_refused_by_name();
    a_build_with_no_transport_says_it_has_no_tls();
    the_default_model_is_the_transports_own();
    the_intent_is_cut_on_a_character();
    the_runner_with_the_switch_off_reads_nothing();
    the_runner_answers_on_the_interface_thread();
    no_key_is_a_line_and_the_transport_is_untouched();
    a_cancelled_answer_is_dropped();
    the_key_is_in_no_log();
    if (failures == 0) std::printf("test_ui_assistant_runner: all passed\n");
    return failures == 0 ? 0 : 1;
}
