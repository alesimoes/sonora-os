// SPDX-License-Identifier: GPL-3.0-or-later
// The Mix Agent panel's model against the contract's fake agent session
// (ADR-0337/0338/0341): the status line, the profile request (Full only where
// the engine granted it), Review with Approve and Reject, destructive
// approvals that name the session trash, the recording hold as a held
// notice, the kill switch and the audit trail. No engine, no real Claude.
#include <algorithm>
#include <cstdio>
#include <string>

#include "sonora/api/agent_control.h"
#include "sonora/api/fake_agent_session.h"
#include "sonora/model/history.h"
#include "sonora/model/op_codec.h"
#include "sonora/ui_agent/agent_panel_model.h"
#include "sonora/ui_agent/agent_text.h"

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

using namespace sonora;
using namespace sonora::api;
using sonora::api::testing::FakeAgentSession;
namespace ua = sonora::ui_agent;

namespace {

const std::string kToken = "0123456789abcdef0123456789abcdef";

bool has(const std::string& text, const std::string& what) {
    return text.find(what) != std::string::npos;
}

// The panel's link to the fake: the operator's own commands go through
// operator_command(), the replies and the events it raised go back to the
// model, as the control adapter would deliver them.
struct Rig : ua::AgentLink {
    model::History live{model::new_session(model::SessionSettings{})};
    FakeAgentSession fake;
    ua::AgentPanelModel panel;
    std::size_t delivered = 0;
    std::vector<std::string> sent;
    int stopped = 0;
    std::string session;
    uint64_t base = 0;

    static FakeAgentSession::Config config(bool full) {
        FakeAgentSession::Config c;
        c.token = kToken;
        c.measure = {-13.1, -1.2, 8.0};
        c.full_allowed = full;
        c.commands["app.save_as"] = "saved";
        return c;
    }
    explicit Rig(bool full_allowed = false) : fake(live, config(full_allowed)) {
        panel.set_link(this);
        panel.set_stopper([this] { ++stopped; });
        panel.set_full_granted(full_allowed);
        panel.open();
    }

    void drain() {
        const auto& ev = fake.events();
        while (delivered < ev.size()) panel.on_event(ev[delivered++]);
    }
    void send(const std::string& command, const std::string& argument) override {
        sent.push_back(command);
        std::string text;
        const bool operator_only = command == kCommandAgentApprove ||
                                   command == kCommandAgentReject ||
                                   command == kCommandAgentChoice;
        const CommandRequest r = agent_request(command.c_str(), argument);
        const bool ok = operator_only ? fake.operator_command(r, text) : fake.command(r, text);
        drain();
        panel.on_reply(command, ok, text);
    }

    bool begin(AgentMode mode, AgentProfile profile, AgentJob job = AgentJob::General) {
        AgentBegin b{kToken, "mix this session", mode, job, profile};
        std::string text;
        if (!fake.command(agent_request(kCommandAgentBegin, encode_agent_begin(b)), text)) return false;
        AgentBeginReply r;
        std::string why;
        decode_agent_begin_reply(text, r, why);
        session = r.session;
        base = r.base_revision;
        drain();
        return true;
    }
    bool stage_bus() {
        model::AddBus bus;
        bus.bus = live.current().next_id;
        bus.name = "Drum Verb";
        bus.mix.gain_db = -6.0f;
        std::string bytes, error, text;
        if (!model::encode_operation(model::Operation(bus), bytes, error)) return false;
        AgentApply a{session, "bus.add", "a room for the drums", {bytes}};
        const bool ok = fake.command(agent_request(kCommandAgentApply, encode_agent_apply(a)), text);
        drain();
        return ok;
    }
    bool commit() {
        AgentCommit c{session, base, "done"};
        std::string text;
        const bool ok = fake.command(agent_request(kCommandAgentCommit, encode_agent_commit(c)), text);
        drain();
        return ok;
    }
    bool run(const char* command) {
        AgentCommand c{session, command, command, "", "because"};
        std::string text;
        const bool ok = fake.command(agent_request(kCommandAgentCommand, encode_agent_command(c)), text);
        drain();
        return ok;
    }
};

void auto_job_shows_status_budget_audit_and_result() {
    Rig r;
    ua::AgentView v = r.panel.view();
    CHECK(!v.connected && v.phase == "No job" && has(v.status, "No agent job"));
    CHECK(r.begin(AgentMode::Auto, AgentProfile::Careful));
    CHECK(r.stage_bus());
    v = r.panel.view();
    CHECK(v.connected && v.phase == "Running" && v.mode == "Apply automatically" &&
          v.profile == "Careful");
    CHECK(has(v.budget, "Changes 1 of 256") && has(v.budget, "steps 1 of 200"));
    CHECK(has(v.status, "Agent connected") && has(v.status, "Running") && has(v.status, "Careful"));
    CHECK(v.audit.size() == 1 && v.audit[0].verdict == "Staged" && v.audit[0].tool == "bus.add" &&
          v.audit[0].reason == "a room for the drums");
    CHECK(v.can_stop && !v.can_approve && !v.choosers_enabled);
    CHECK(r.commit());
    v = r.panel.view();
    CHECK(!v.connected && v.phase == "Done" && v.result == "Mix agent applied 1 change: done");
    CHECK(v.choosers_enabled && !v.can_stop);
}

void full_is_requested_and_never_offered_when_not_granted() {
    Rig r(false);
    ua::AgentView v = r.panel.view();
    CHECK(!v.full_selectable && !v.full_chosen);
    CHECK(has(v.profile_note, "not granted"));
    r.panel.request_profile(AgentProfile::Full);
    v = r.panel.view();
    CHECK(!v.full_chosen && r.panel.launch().profile == AgentProfile::Careful);
    CHECK(has(v.notice, "Full control was not granted"));

    Rig g(true);
    v = g.panel.view();
    CHECK(v.full_selectable && !v.full_chosen);
    g.panel.request_profile(AgentProfile::Full);
    v = g.panel.view();
    CHECK(v.full_chosen && v.notice.empty() && g.panel.launch().profile == AgentProfile::Full);
    g.panel.set_review(true);
    CHECK(g.panel.launch().mode == AgentMode::Review);
    CHECK(g.begin(AgentMode::Review, AgentProfile::Full));
    CHECK(g.stage_bus());
    v = g.panel.view();
    CHECK(v.profile == "Full" && v.mode == "Review first" && has(v.budget, "of 4096"));
    // Not while a job is open.
    g.panel.request_profile(AgentProfile::Careful);
    CHECK(g.panel.launch().profile == AgentProfile::Full && !g.panel.view().notice.empty());
    // A new interface starts from Auto and Careful until it asks the engine.
    g.panel.open();
    CHECK(g.panel.launch().profile == AgentProfile::Careful &&
          g.panel.launch().mode == AgentMode::Auto && g.panel.view().audit.empty());
}

void review_shows_the_diff_and_approve_applies_one_undo_step() {
    Rig r;
    r.panel.set_review(true);
    CHECK(r.begin(AgentMode::Review, AgentProfile::Careful));
    CHECK(r.stage_bus());
    const uint64_t before = r.live.current().revision;
    CHECK(r.commit());
    ua::AgentView v = r.panel.view();
    CHECK(v.phase == "Waiting for your review" && v.can_approve && v.can_reject && v.can_stop);
    CHECK(!v.diff.empty() && !v.diff[0].empty());
    CHECK(r.live.current().revision == before);
    CHECK(v.approve_label == "Approve and apply" && !v.needs_confirm);
    r.panel.approve();
    v = r.panel.view();
    CHECK(v.phase == "Done" && v.result == "Mix agent applied 1 change: done" && v.diff.empty());
    CHECK(r.live.current().revision != before);
}

void reject_leaves_the_document_untouched() {
    Rig r;
    CHECK(r.begin(AgentMode::Review, AgentProfile::Careful));
    CHECK(r.stage_bus());
    const uint64_t before = r.live.current().revision;
    CHECK(r.commit());
    r.panel.reject();
    const ua::AgentView v = r.panel.view();
    CHECK(v.phase == "Discarded" && has(v.result, "Nothing from this job was applied"));
    CHECK(r.live.current().revision == before && v.diff.empty());
}

// ADR-0341 C3: the destructive command is held at once, so the operator
// approves it (naming the trash) before the job goes on to its commit.
void destructive_actions_ask_first_and_name_the_trash() {
    Rig r(true);
    CHECK(r.begin(AgentMode::Review, AgentProfile::Full));
    CHECK(!r.run("app.save_as"));
    ua::AgentView v = r.panel.view();
    CHECK(v.phase == "Waiting for your review");
    CHECK(v.destructive.size() == 1 && has(v.destructive[0], "app.save_as"));
    CHECK(v.needs_confirm && has(v.approve_label, "including 1 deletion"));
    CHECK(has(v.destructive_text, "trash") && has(v.destructive_text, "never erased"));
    CHECK(std::any_of(v.audit.begin(), v.audit.end(),
                      [](const ua::AuditRow& a) { return has(a.text, "app.save_as"); }));
    const std::size_t sent_before = r.sent.size();
    r.panel.approve();   // first press only asks
    CHECK(r.sent.size() == sent_before && has(r.panel.view().notice, "trash"));
    CHECK(r.panel.view().phase == "Waiting for your review");
    CHECK(r.fake.ran().empty());
    r.panel.approve(true);
    CHECK(r.fake.ran().size() == 1 && r.fake.ran()[0].command == "app.save_as");
    CHECK(r.panel.view().phase == "Running" && r.panel.view().destructive.empty());
    CHECK(r.stage_bus());
    CHECK(r.commit());
    CHECK(!r.panel.view().needs_confirm);
    r.panel.approve();
    CHECK(r.panel.view().phase == "Done" && r.panel.view().destructive.empty());
}

void recording_hold_is_a_held_notice_until_transport_stops() {
    Rig r;
    CHECK(r.begin(AgentMode::Auto, AgentProfile::Careful));
    CHECK(r.stage_bus());
    r.fake.set_recording(true);
    CHECK(r.commit());
    r.drain();
    ua::AgentView v = r.panel.view();
    CHECK(v.phase == "Held until recording stops" && has(v.notice, "Recording is running"));
    CHECK(v.connected && v.can_stop);
    r.fake.set_recording(false);
    r.drain();
    v = r.panel.view();
    CHECK(v.phase == "Done" && v.notice.empty() && !v.result.empty());
}

void the_kill_switch_stops_the_process_and_discards() {
    Rig r;
    CHECK(r.begin(AgentMode::Auto, AgentProfile::Careful));
    CHECK(r.stage_bus());
    const uint64_t before = r.live.current().revision;
    r.panel.stop();
    CHECK(r.stopped == 1);
    const ua::AgentView v = r.panel.view();
    CHECK(v.phase == "Discarded" && has(v.result, "Stopped") && !v.can_stop);
    CHECK(r.live.current().revision == before);
    r.panel.stop();   // nothing open: no second kill
    CHECK(r.stopped == 1);
}

void a_refusal_is_held_in_plain_words_and_an_unreadable_event_is_not_dropped() {
    Rig r;
    r.panel.on_reply(kCommandAgentApprove, false, kAgentOperatorOnly);
    CHECK(has(r.panel.view().notice, "Only you can approve"));
    r.panel.dismiss_notice();
    CHECK(r.panel.view().notice.empty());
    EngineEvent bad;
    bad.kind = EventKind::AgentState;
    bad.flags = 999;
    r.panel.on_event(bad);
    CHECK(has(r.panel.view().notice, "cannot read"));
    CHECK(ua::plain_refusal("something new").find("something new") != std::string::npos);
    // Approve with nothing to review sends nothing.
    r.panel.approve(true);
    CHECK(r.sent.empty());
}

// The choosers are the engine's: what is pressed reaches it, and the job runs
// that way whatever the agent asked.
void the_choice_reaches_the_engine() {
    Rig r(true);
    r.panel.query_choice();
    CHECK(r.panel.view().full_chosen && !r.panel.view().review_chosen);
    r.panel.set_review(true);
    r.panel.request_profile(AgentProfile::Careful);
    CHECK(r.panel.view().review_chosen && !r.panel.view().full_chosen);
    CHECK(!r.begin(AgentMode::Auto, AgentProfile::Full));
    CHECK(r.begin(AgentMode::Auto, AgentProfile::Careful));
    CHECK(r.panel.view().mode == "Review first");
    CHECK(r.stage_bus());
    CHECK(r.commit());
    CHECK(r.panel.view().can_approve);

    // An engine without agent.choice: said, not pretended.
    ua::AgentPanelModel old;
    old.set_choice_supported(false);
    old.set_review(true);
    CHECK(!old.view().review_chosen && has(old.view().notice, "older"));
}

// The interface started while a command was already held: only the standing
// state reaches it, and the reply to agent.diff names what waits.
void a_job_already_waiting_is_shown_with_what_it_waits_for() {
    Rig r(true);
    CHECK(r.begin(AgentMode::Auto, AgentProfile::Full));
    CHECK(!r.run("app.save_as"));
    r.panel.open();   // the new interface's model: it saw none of the above
    CHECK(!r.panel.view().can_approve);
    r.panel.on_event(r.fake.events().back());
    const ua::AgentView v = r.panel.view();
    CHECK(v.can_approve && v.needs_confirm);
    CHECK(v.destructive.size() == 1 && has(v.destructive[0], "app.save_as"));
    CHECK(v.profile == "Full");
    r.panel.approve(true);
    CHECK(r.fake.ran().size() == 1 && r.panel.view().phase == "Running");
}

}  // namespace

int main() {
    auto_job_shows_status_budget_audit_and_result();
    full_is_requested_and_never_offered_when_not_granted();
    review_shows_the_diff_and_approve_applies_one_undo_step();
    reject_leaves_the_document_untouched();
    destructive_actions_ask_first_and_name_the_trash();
    recording_hold_is_a_held_notice_until_transport_stops();
    the_kill_switch_stops_the_process_and_discards();
    a_refusal_is_held_in_plain_words_and_an_unreadable_event_is_not_dropped();
    the_choice_reaches_the_engine();
    a_job_already_waiting_is_shown_with_what_it_waits_for();
    if (failures == 0) std::printf("test_ui_agent_panel: all passed\n");
    return failures == 0 ? 0 : 1;
}
