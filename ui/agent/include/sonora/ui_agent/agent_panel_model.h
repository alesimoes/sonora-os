// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Agent panel's state machine (ai.agent_protocol, slice U1). It reads
// EngineEvent AgentState / AgentAudit and the replies to the commands it
// sends, and it sends only the operator's own: agent.diff, agent.approve,
// agent.reject, agent.rollback and agent.choice. It never begins a job: the launcher (the
// Claude engine, ADR-0332) reads launch() for what the operator asked.
//
// Mode and profile are the engine's (agent.choice, api/agent_operator.h):
// set_review() and request_profile() ask it, and the chooser shows what it
// answered, never what was only pressed. The engine grants Full from its
// launch configuration: without the grant request_profile(Full) is refused
// with a held notice. A job that was already waiting when the interface
// started is shown from the engine's standing AgentState and agent.diff.
// Nothing here is on the audio thread.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/api/agent_control.h"
#include "sonora/api/agent_operator.h"
#include "sonora/api/messages.h"
#include "sonora/ui_agent/agent_view.h"

namespace sonora::ui_agent {

// How the panel's commands leave: the replies come back through
// AgentPanelModel::on_reply().
class AgentLink {
public:
    virtual ~AgentLink() = default;
    virtual void send(const std::string& command, const std::string& argument) = 0;
};

struct AgentLaunch {
    api::AgentMode mode = api::AgentMode::Auto;
    api::AgentProfile profile = api::AgentProfile::Careful;
};

class AgentPanelModel {
public:
    // Ends the agent process (the Claude engine's kill). The panel also asks
    // the engine to discard the staged work.
    using Stopper = std::function<void()>;

    void set_link(AgentLink* link) { link_ = link; }
    void set_stopper(Stopper s) { stopper_ = std::move(s); }
    // Whether this engine's launch configuration grants Full.
    void set_full_granted(bool granted);

    // Whether this engine has agent.choice; without it the choosers cannot
    // act and say so.
    void set_choice_supported(bool supported) { choice_supported_ = supported; }

    // A new interface: nothing of a previous one stays. Not for a window
    // opened again: the job it shows goes on meanwhile, and the engine does
    // not repeat its events.
    void open();
    // Asks the engine for the choice in force; the reply sets the choosers.
    void query_choice();

    // Mode and profile for the next job. Refused while a job is open.
    void set_review(bool review);
    void request_profile(api::AgentProfile p);
    AgentLaunch launch() const {
        return {review_ ? api::AgentMode::Review : api::AgentMode::Auto, profile_};
    }

    void on_event(const api::EngineEvent& e);
    void on_reply(const std::string& command, bool ok, const std::string& text);

    // approve(false) with destructive actions waiting only asks (needs_confirm).
    void approve(bool confirmed = false);
    void reject();
    void stop();
    void dismiss_notice() { notice_.clear(); }

    AgentView view() const;

private:
    bool job_open() const;
    uint32_t shown_ops() const;
    void on_state(const api::EngineEvent& e);
    void on_audit(const api::EngineEvent& e);
    void request_diff();
    void begin_session(uint64_t number);
    void send(const char* command);
    void send_choice(const api::AgentChoice& c);
    void adopt_choice(const std::string& text);
    void parse_diff(const std::string& text);
    std::string budget_text() const;

    AgentLink* link_ = nullptr;
    Stopper stopper_;
    bool choice_supported_ = true;
    bool full_granted_ = false;
    bool review_ = false;
    api::AgentProfile profile_ = api::AgentProfile::Careful;
    // Latched when the job starts, so the line shows what the job runs with.
    bool job_review_ = false;
    api::AgentProfile job_profile_ = api::AgentProfile::Careful;
    uint64_t session_ = 0;
    api::AgentState state_ = api::AgentState::Idle;
    uint32_t staged_ = 0;
    uint32_t steps_ = 0;
    uint32_t staged_rows_ = 0;
    bool stop_requested_ = false;
    std::string notice_;
    std::string result_;
    std::vector<std::string> diff_;
    std::vector<std::string> destructive_;
    std::vector<AuditRow> audit_;
};

}  // namespace sonora::ui_agent
