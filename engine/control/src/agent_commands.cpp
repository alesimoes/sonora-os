// SPDX-License-Identifier: GPL-3.0-or-later
//
// The mix agent's agent.* commands on the control thread (ADR-0337,
// ADR-0338, ADR-0341), apart from engine_control_server.cpp. AgentSession
// decides; this file is its host: the commit becomes the ModelRequest Apply
// an interface would send, and agent.command the CommandRequest the key
// router would, both through handle() as kAgentClient so they meet every
// engine check (record gate, plug-ins loading, structure lock). Nothing
// here runs on the audio thread: the audio thread sees only the plan the
// edit path publishes, as for any interface edit.
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

#include "agent_cmd.h"
#include "sonora/agent_files.h"
#include "sonora/agent_measure.h"
#include "agent_session_state.h"
#include "agent_track_commands.h"
#include "sonora/agent_import.h"
#include "sonora/api/agent_import_file.h"
#include "sonora/agent_session.h"
#include "sonora/api/agent_control.h"
#include "sonora/api/agent_operator.h"
#include "sonora/api/agent_policy.h"
#include "sonora/api/agent_ui_relay.h"
#include "sonora/api/wire.h"
#include "sonora/engine_control_server.h"
#include "sonora/plugin_scanner.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/session_file.h"
#include "sonora/session.h"
#include "sonora/session_files/session_folder.h"
#include "sonora/session_restore.h"

namespace sonora {

namespace {

const char* const kAgentCommands[] = {
    api::kCommandAgentBegin,   api::kCommandAgentRead,    api::kCommandAgentApply,
    api::kCommandAgentDiff,    api::kCommandAgentMeasure, api::kCommandAgentNote,
    api::kCommandAgentCommit,  api::kCommandAgentRollback, api::kCommandAgentApprove,
    api::kCommandAgentReject,  api::kCommandAgentCommand,  api::kCommandAgentChoice,
};

bool is_agent_command(const std::string& id) {
    for (const char* c : kAgentCommands) {
        if (id == c) return true;
    }
    return false;
}

class ServerAgentHost final : public AgentHost {
public:
    struct Deps {
        std::function<const model::Snapshot&()> document;
        std::function<bool(const model::Operation&, std::string&)> apply;
        std::function<bool()> recording;
        std::function<bool(const model::PluginRef&, api::PluginInfo&)> plugin_info;
        std::function<bool(const std::string&, const std::string&, int32_t, std::string&)> run;
        std::function<void(const api::EngineEvent&)> post;
        std::function<std::string()> session_dir;
        std::function<std::shared_ptr<const OfflineInsertsEnv>()> inserts;
        uint32_t declick_frames = 0;   // the live session's (ADR-0386)
        std::function<void(uint64_t, uint64_t, bool, const std::string&)> reply;
        std::function<bool(const api::AgentCommand&, const model::Snapshot&, AgentStagedOps&,
                           std::string&)>
            staged_ops;
    };
    explicit ServerAgentHost(Deps d) : d_(std::move(d)) {}
    const model::Snapshot& document() const override { return d_.document(); }
    bool apply_edit(const model::Operation& op, std::string& why) override {
        return d_.apply(op, why);
    }
    bool recording() const override { return d_.recording(); }
    bool plugin_info(const model::PluginRef& ref, api::PluginInfo& out) const override {
        return d_.plugin_info(ref, out);
    }
    bool run_command(const std::string& id, const std::string& argument, int32_t target,
                     std::string& message) override {
        return d_.run(id, argument, target, message);
    }
    bool file_overwrites(const std::string& id, const std::string& argument) const override {
        return agent_file_act_overwrites(id, argument);
    }
    bool staged_command_ops(const api::AgentCommand& c, const model::Snapshot& staged,
                            AgentStagedOps& out, std::string& why) override {
        return d_.staged_ops(c, staged, out, why);
    }
    bool start_measure(const model::Snapshot& staged, std::string& why) override {
        return measure_.start(staged, d_.session_dir(), d_.inserts(), why, d_.declick_frames);
    }
    MeasurePoll poll_measure(api::AgentMeasure& out, std::string& why) override {
        bool ok = false;
        if (!measure_.finished(ok, out, why)) return MeasurePoll::Running;
        return ok ? MeasurePoll::Done : MeasurePoll::Failed;
    }
    void cancel_measure() override { measure_.cancel(); }
    uint64_t now_ms() const override {
        return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                         std::chrono::steady_clock::now().time_since_epoch())
                                         .count());
    }
    void reply(uint64_t client, uint64_t seq, bool ok, const std::string& text) override {
        d_.reply(client, seq, ok, text);
    }
    void post(const api::EngineEvent& e) override { d_.post(e); }

private:
    Deps d_;
    AgentMeasureJob measure_;
};

}  // namespace

void EngineControlServer::install_agent_commands() {
    ServerAgentHost::Deps d;
    d.document = [this]() -> const model::Snapshot& { return document_->current(); };
    d.apply = [this](const model::Operation& op, std::string& why) {
        api::ModelRequest m;
        m.action = api::ModelAction::Apply;
        if (!model::encode_operation(op, m.op, why)) return false;
        std::string request;
        api::wire::encode(m, request);
        return agent_handle(request, why);
    };
    d.recording = [this]() { return takes_in_flight(); };
    d.plugin_info = [this](const model::PluginRef& ref, api::PluginInfo& out) {
        if (!scanner_) return false;
        // Held for the lookup: the scanner may publish a new catalogue.
        const std::shared_ptr<const PluginScanner::Catalog> c = scanner_->catalog();
        const api::PluginInfo* p =
            c ? c->find_plugin(static_cast<api::PluginFormat>(ref.format), ref.id) : nullptr;
        if (p == nullptr) return false;
        out = *p;
        return true;
    };
    d.run = [this](const std::string& id, const std::string& argument, int32_t target,
                   std::string& message) { return agent_run(id, argument, target, message);
    };
    d.post = [this](const api::EngineEvent& e) {
        // Audits are many: the clients attached now see them; the state
        // stands for a client that attaches later.
        if (e.kind == api::EventKind::AgentState) post_event(e);
        else post_transient(e);
    };
    d.session_dir = [this]() { return *session_.folder(); };
    d.inserts = [this]() { return offline_inserts_env(); };
    d.declick_frames = session_.config().playback.declick_frames;
    d.reply = [this](uint64_t client, uint64_t seq, bool ok, const std::string& text) {
        reply(client, seq, ok ? DispatchResult::Ok : DispatchResult::Failed, text);
    };
    d.staged_ops = [this](const api::AgentCommand& c, const model::Snapshot& staged,
                          AgentStagedOps& out, std::string& why) {
        return agent_staged_ops(c, staged, out, why);
    };
    agent_link_ = std::make_unique<ServerAgentHost>(std::move(d));
    agent_ = std::make_unique<AgentSession>(*agent_link_, opts_.agent);
    if (!agent_->enabled()) return;
    // In the registry only so Hello lists them; take_agent() answers.
    for (const char* id : kAgentCommands) {
        registry_.install(id, ExplainingHandler([](const CommandContext&, std::string& why) {
                              why = "the agent session answers before the registry";
                              return false;
                          }));
    }
}

bool EngineControlServer::take_agent(ClientId from, const api::CommandRequest& r) {
    if (!agent_ || !is_agent_command(r.command)) return false;
    std::string text;
    bool deferred = false;
    const bool ok = agent_->command(from, r, text, deferred);
    // A measure render answers from follow() when it ends.
    if (deferred) return true;
    reply(from, r.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, text);
    return true;
}

bool EngineControlServer::agent_handle(const std::string& request, std::string& message) {
    agent_reply_ = AgentReply{};
    agent_reply_.active = true;
    handle(kAgentClient, request);
    const AgentReply got = agent_reply_;
    agent_reply_ = AgentReply{};
    // Not answered yet: a play waiting for its plug-ins, a record waiting
    // for its take, a save on the saver. Started; its events say the rest.
    if (!got.got) {
        message = "started; the engine reports the outcome as events";
        return true;
    }
    message = got.message;
    if (got.result == DispatchResult::Ok) return true;
    if (message.empty()) message = dispatch_result_text(got.result);
    return false;
}

bool EngineControlServer::agent_run(const std::string& id, const std::string& argument,
                                    int32_t target, std::string& message) {
    if (is_agent_command(id)) {
        message = std::string(api::kAgentPolicy) + ": " + id + " is not a session command";
        return false;
    }
    // The interface sends its undo as a ModelRequest, not as the command.
    if (id == "edit.undo" || id == "edit.redo") {
        api::ModelRequest m;
        m.action = id == "edit.undo" ? api::ModelAction::Undo : api::ModelAction::Redo;
        std::string request;
        api::wire::encode(m, request);
        return agent_handle(request, message);
    }
    if (id == "app.save" || id == "app.save_as" || id == "app.save_copy_in") {
        return agent_save(id, argument, message);
    }
    // The catalogue's import is the interface's browser (Interface domain);
    // for the agent the engine converts the file and applies the edit.
    if (id == "session.import_audio") {
        AgentImport got;
        if (!agent_import_audio(*session_.folder(), argument, document_->current(),
                                takes_in_flight(), got, message)) {
            return false;
        }
        api::ModelRequest m;
        m.action = api::ModelAction::Apply;
        if (!model::encode_operation(model::Operation(std::move(got.edit)), m.op, message)) {
            return false;
        }
        std::string request;
        api::wire::encode(m, request);
        return agent_handle(request, message);
    }
    // Interface-domain ids have no engine handler: the document is edited
    // the way the interface would (agent_session_state.h).
    if (is_agent_session_state_command(id)) {
        std::string request;
        if (!agent_session_state_request(id, argument, document_->current(), request, message)) {
            return false;
        }
        return agent_handle(request, message);
    }
    // Mute, solo and input monitor are the interface's: the engine edits
    // the document the way it would (agent_track_commands.h).
    if (is_agent_track_mix_command(id)) {
        std::string request;
        if (!agent_track_mix_request(id, target, document_->current(), request, message)) {
            return false;
        }
        return agent_handle(request, message);
    }
    if (id == "track.arm" || id == "track.disarm") return agent_arm(id, target, message);
    // ADR-0380 U2: a view, window, tool or selection id is the interface's;
    // every attached interface runs it on its own registry. Nothing here
    // changes the document.
    if (api::agent_command_relayed(id)) {
        post_transient(api::interface_command_event({id, argument, target}, 0));
        message = "sent to the interface: " + id;
        return true;
    }
    api::CommandRequest c;
    c.command = id;
    c.argument = argument;
    c.target = target;
    std::string request;
    api::wire::encode(c, request);
    return agent_handle(request, message);
}

// ADR-0380 §4 and E2: the import and the document commands the job stages. The copy is made here, on the
// control thread as session.import_audio's is, never on the audio or the
// disk-writer thread; the ops reach the document only with the commit.
bool EngineControlServer::agent_staged_ops(const api::AgentCommand& c, const model::Snapshot& staged,
                                           AgentStagedOps& out, std::string& why) {
    // ADR-0380 E2: the document commands, built on the staged copy.
    if (c.command != "session.import_audio") return agent_cmd_ops(c, staged, out, why);
    api::AgentImportFile req;
    if (!api::decode_agent_import_file(c.argument, req, why)) {
        why = std::string(api::kAgentPolicy) + ": " + why;
        return false;
    }
    std::string written;
    return agent_import_file(*session_.folder(), req, staged, takes_in_flight(), out, written, why);
}

// track.arm and track.disarm have no handler of their own: the engine's
// track.toggle_arm runs only when the track is not already where it was
// asked to be, and "alone" keeps the group's other tracks as they are
// (the agent names each track it arms). Every check of the toggle (the
// take running, a track that may not record) still applies.
bool EngineControlServer::agent_arm(const std::string& id, int32_t target, std::string& message) {
    if (target < 0 || static_cast<std::size_t>(target) >= session_.tracks().size()) {
        message = target < 0 ? std::string(api::kAgentPolicy) + ": " + id + " needs a track"
                             : "there is no track " + std::to_string(target + 1);
        return false;
    }
    const bool want = id == "track.arm";
    if (session_.tracks()[static_cast<std::size_t>(target)]->rec_armed() == want) {
        message = want ? "already armed" : "already disarmed";
        return true;
    }
    api::CommandRequest c;
    c.command = "track.toggle_arm";
    c.argument = "alone";
    c.target = target;
    std::string request;
    api::wire::encode(c, request);
    return agent_handle(request, message);
}

// The interface sends the file's bytes with a Save; the agent has none, so
// the engine writes the document it holds. A Save As over an existing file
// first moves that file to its session's trash (ADR-0341 section 6).
bool EngineControlServer::agent_save(const std::string& id, const std::string& argument,
                                     std::string& message) {
    const std::string file = argument.empty() && id == "app.save" ? session_file_ : argument;
    if (file.empty() || !std::filesystem::path(file).is_absolute()) {
        message = std::string(api::kAgentPolicy) + ": " + id +
                  " needs the session file as an absolute path ending in \".sonora\"";
        return false;
    }
    const std::string active = *session_.folder();
    message = agent_take_source_refusal(active, file, takes_in_flight());
    if (!message.empty()) return false;
    model::WriteInfo info;
    info.written_by = "sonora-engine (mix agent)";
    // Read before a Save As moves its target to the trash. Above the session's
    // own file too, as the interface's Save As is.
    info.save_generation = session_restore::next_save_generation(file);
    if (!session_file_.empty() && session_file_ != file) {
        info.save_generation =
            std::max(info.save_generation, session_restore::next_save_generation(session_file_));
    }
    std::string bytes;
    if (!model::serialize(document_->current(), info, bytes, message)) return false;
    api::ModelRequest m;
    if (id == "app.save") {
        m.action = api::ModelAction::Save;
        m.op = api::wire::encode_save(file, bytes);
    } else {
        std::string moved;
        if (!agent_trash(session_files::session_folder_of(file), active, file, takes_in_flight(),
                         moved, message)) {
            return false;
        }
        m.action = api::ModelAction::SaveAs;
        m.op = api::wire::encode_save_as(file, id == "app.save_copy_in" ? api::kSaveAsCopy : 0u,
                                         bytes);
    }
    std::string request;
    api::wire::encode(m, request);
    return agent_handle(request, message);
}

}  // namespace sonora
