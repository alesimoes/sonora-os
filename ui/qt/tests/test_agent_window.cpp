// SPDX-License-Identifier: GPL-3.0-or-later
// The Mix Agent panel's Qt face over the contract's fake agent session: the
// controller carries the operator's approve and the engine's events, and
// AgentWindow.qml shows what it says (the status line, Full only when
// granted, the held notice, the Review box with its trash text).
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <cstdio>

#include "agent_panel_controller.h"
#include "register_types.h"
#include "sonora/api/agent_control.h"
#include "sonora/api/fake_agent_session.h"
#include "sonora/model/history.h"
#include "sonora/model/op_codec.h"

using namespace sonora;
using namespace sonora::ui;
using sonora::api::testing::FakeAgentSession;

namespace {

int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

const std::string kToken = "0123456789abcdef0123456789abcdef";

QObject* find_item(QQuickItem* it, const QString& name) {
    if (it->objectName() == name) return it;
    for (QQuickItem* c : it->childItems())
        if (QObject* hit = find_item(c, name)) return hit;
    return nullptr;
}
QObject* find(QObject* root, const char* name) {
    auto* item = qobject_cast<QQuickItem*>(root);
    return item ? find_item(item, QString::fromLatin1(name)) : nullptr;
}

struct Rig {
    model::History live{model::new_session(model::SessionSettings{})};
    FakeAgentSession fake;
    AgentPanelController panel;
    std::size_t delivered = 0;
    std::string session;

    static FakeAgentSession::Config config() {
        FakeAgentSession::Config c;
        c.token = kToken;
        return c;
    }
    Rig() : fake(live, config()) {
        panel.setSender([this](const std::string& command, const std::string& argument) {
            std::string text;
            const api::CommandRequest r = api::agent_request(command.c_str(), argument);
            const bool operator_only =
                command == api::kCommandAgentApprove || command == api::kCommandAgentReject ||
                command == api::kCommandAgentChoice;
            const bool ok = operator_only ? fake.operator_command(r, text) : fake.command(r, text);
            drain();
            panel.onReply(command, ok, text);
        });
        panel.toggleOpen();
    }
    void drain() {
        while (delivered < fake.events().size()) panel.onEvent(fake.events()[delivered++]);
    }
    void review_job() {
        api::AgentBegin b{kToken, "mix", api::AgentMode::Review, api::AgentJob::General,
                          api::AgentProfile::Careful};
        std::string text;
        fake.command(api::agent_request(api::kCommandAgentBegin, api::encode_agent_begin(b)), text);
        api::AgentBeginReply br;
        std::string why;
        api::decode_agent_begin_reply(text, br, why);
        session = br.session;
        model::AddBus bus;
        bus.bus = live.current().next_id;
        bus.name = "Drum Verb";
        std::string bytes, error;
        model::encode_operation(model::Operation(bus), bytes, error);
        api::AgentApply a{session, "bus.add", "room", {bytes}};
        fake.command(api::agent_request(api::kCommandAgentApply, api::encode_agent_apply(a)), text);
        api::AgentCommit c{session, br.base_revision, "done"};
        fake.command(api::agent_request(api::kCommandAgentCommit, api::encode_agent_commit(c)), text);
        drain();
    }
};

void the_window_shows_the_status_and_hides_full_unless_granted() {
    Rig r;
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/AgentWindow.qml")));
    QVariantMap props;
    props.insert("controller", QVariant::fromValue(static_cast<QObject*>(&r.panel)));
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(o != nullptr);
    if (o == nullptr) return;
    QObject* status = find(o, "agentStatus");
    CHECK(status != nullptr);
    if (status) CHECK(status->property("text").toString().startsWith("No agent job"));
    QObject* full = find(o, "agentFull");
    CHECK(full != nullptr && !full->property("visible").toBool());
    r.panel.setFullGranted(true);
    CHECK(full != nullptr && full->property("visible").toBool());

    // A Review job: the box, the diff and the buttons appear; Approve applies.
    r.review_job();
    CHECK(find(o, "agentReviewBox")->property("visible").toBool());
    CHECK(find(o, "agentApprove") != nullptr && find(o, "agentReject") != nullptr);
    CHECK(find(o, "agentDiff0") != nullptr);
    CHECK(!find(o, "agentConfirm")->property("visible").toBool());
    if (status) CHECK(status->property("text").toString().contains("Waiting for your review"));
    r.panel.approve(false);
    CHECK(!find(o, "agentReviewBox")->property("visible").toBool());
    CHECK(find(o, "agentResult")->property("text").toString() == "Mix agent applied 1 change: done");
    delete o;
}

// The job came to wait with the window closed: the pill says so, and opening
// the window shows the Approve button, however often it is closed.
void a_job_that_waits_is_seen_with_the_window_closed() {
    Rig r;
    r.panel.toggleOpen();
    CHECK(!r.panel.isOpen());
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QVariantMap props;
    props.insert("controller", QVariant::fromValue(static_cast<QObject*>(&r.panel)));
    QQmlComponent window(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/AgentWindow.qml")));
    QQmlComponent waiting(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/AgentWaitingPill.qml")));
    QObject* o = window.createWithInitialProperties(props);
    QObject* pill = waiting.createWithInitialProperties(props);
    if (pill == nullptr) std::fprintf(stderr, "%s\n", qPrintable(waiting.errorString()));
    CHECK(o != nullptr && pill != nullptr);
    if (o == nullptr || pill == nullptr) return;
    // An item without a parent never turns visible again once hidden.
    QQuickWindow shell;
    shell.resize(900, 700);
    qobject_cast<QQuickItem*>(o)->setParentItem(shell.contentItem());
    qobject_cast<QQuickItem*>(pill)->setParentItem(shell.contentItem());
    CHECK(!pill->property("visible").toBool());
    r.review_job();
    CHECK(pill->property("visible").toBool());
    for (int i = 0; i < 2; ++i) {
        r.panel.toggleOpen();
        CHECK(r.panel.isOpen() && !pill->property("visible").toBool());
        CHECK(find(o, "agentReviewBox")->property("visible").toBool());
        CHECK(find(o, "agentDiff0") != nullptr);
        if (i == 0) r.panel.toggleOpen();
    }
    r.panel.approve(false);
    CHECK(find(o, "agentResult")->property("text").toString() == "Mix agent applied 1 change: done");
    CHECK(!pill->property("visible").toBool());
    delete pill;
    delete o;
}

void a_refusal_is_a_held_notice_not_a_timed_line() {
    Rig r;
    r.panel.onReply(api::kCommandAgentApprove, false, api::kAgentOperatorOnly);
    CHECK(r.panel.view().value("notice").toString().contains("Only you can approve"));
    r.panel.dismissNotice();
    CHECK(r.panel.view().value("notice").toString().isEmpty());
}

void with_no_engine_the_panel_says_so() {
    AgentPanelController panel;
    panel.toggleOpen();
    // Nothing to approve, so nothing is sent and nothing is said; stopping a
    // job that does not exist is the same.
    panel.approve(true);
    panel.stop();
    CHECK(panel.view().value("notice").toString().isEmpty());
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    the_window_shows_the_status_and_hides_full_unless_granted();
    a_job_that_waits_is_seen_with_the_window_closed();
    a_refusal_is_a_held_notice_not_a_timed_line();
    with_no_engine_the_panel_says_so();
    if (failures == 0) std::printf("test_ui_agent_window: all passed\n");
    return failures == 0 ? 0 : 1;
}
