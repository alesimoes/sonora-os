// SPDX-License-Identifier: GPL-3.0-or-later
// The agent session tests' shared rig: a History as the live document, the
// server faked (edits, commands, measure renders, replies, events).
#pragma once

#include <cstdio>
#include <string>
#include <vector>

#include "sonora/agent_session.h"
#include "sonora/command.h"
#include "sonora/model/history.h"
#include "sonora/model/op_codec.h"

inline int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

using namespace sonora;
using namespace sonora::api;

namespace agent_rig {

inline const std::string kToken = "0123456789abcdef0123456789abcdef";
constexpr uint64_t kAgent = 7;
constexpr uint64_t kOperator = 2;

inline bool mentions(const std::string& text, const std::string& what) {
    return text.find(what) != std::string::npos;
}

inline std::string bytes(const model::Operation& op) {
    std::string out, error;
    if (!model::encode_operation(op, out, error)) std::fprintf(stderr, "encode: %s\n", error.c_str());
    return out;
}

class FakeHost : public AgentHost {
public:
    explicit FakeHost(model::History& h) : h_(h) {}
    const model::Snapshot& document() const override { return h_.current(); }
    bool apply_edit(const model::Operation& op, std::string& why) override {
        ++edits;
        return h_.apply(op, why);
    }
    bool recording() const override { return recording_now; }
    bool plugin_info(const model::PluginRef& ref, PluginInfo& out) const override {
        if (ref.id != plugin.id) return false;
        out = plugin;
        return true;
    }
    bool run_command(const std::string& id, const std::string&, int32_t target,
                     std::string& message) override {
        ran.push_back(id);
        targets.push_back(target);
        // As agent_run() sends them: the interface's undo and redo.
        if (id == "edit.undo" || id == "edit.redo") return id == "edit.undo" ? h_.undo() : h_.redo();
        message = "ran " + id;
        return true;
    }
    bool start_measure(const model::Snapshot& staged, std::string& why) override {
        if (!measure_ok_start) {
            why = std::string(kAgentPolicy) + ": measure.render: no audio";
            return false;
        }
        ++measures;
        measured_revision = staged.revision;
        measured_buses = staged.edit->buses.size();
        return true;
    }
    MeasurePoll poll_measure(AgentMeasure& out, std::string&) override {
        if (!measure_ready) return MeasurePoll::Running;
        out = {-14.0, -1.0, 9.0};
        return MeasurePoll::Done;
    }
    void cancel_measure() override { ++cancels; }
    uint64_t now_ms() const override { return clock_ms; }
    void reply(uint64_t client, uint64_t seq, bool ok, const std::string& text) override {
        replies.push_back({client, seq, ok, text});
    }
    void post(const EngineEvent& e) override { events.push_back(e); }

    struct Reply {
        uint64_t client;
        uint64_t seq;
        bool ok;
        std::string text;
    };
    PluginInfo plugin;   // the one plug-in the catalogue knows
    bool recording_now = false;
    bool measure_ok_start = true;
    bool measure_ready = true;
    uint64_t clock_ms = 0;
    int measures = 0;
    int cancels = 0;
    uint64_t measured_revision = 0;
    std::size_t measured_buses = 0;
    std::vector<Reply> replies;
    int edits = 0;
    std::vector<std::string> ran;
    std::vector<int32_t> targets;
    std::vector<EngineEvent> events;

private:
    model::History& h_;
};

inline model::History operator_session(model::Id& kick) {
    model::History h(model::new_session(model::SessionSettings{}));
    model::Id next = h.current().next_id;
    model::AddTrack add;
    add.track = next++;
    add.playlist = next++;
    add.name = "Kick";
    add.playlist_name = "Kick.01";
    add.mix.input = {0};
    std::string error;
    if (!h.apply(model::Operation(add), error)) std::fprintf(stderr, "setup: %s\n", error.c_str());
    kick = add.track;
    return h;
}

inline model::AddBus verb_bus(model::Id id) {
    model::AddBus bus;
    bus.bus = id;
    bus.name = "Drum Verb";
    bus.mix.gain_db = -6.0f;
    return bus;
}

struct Job {
    AgentSession& s;
    uint64_t client = kAgent;
    AgentJob kind = AgentJob::General;
    std::string session;
    uint64_t base = 0;

    bool begin(AgentMode mode, AgentProfile profile, std::string& text,
               const std::string& token = kToken) {
        AgentBegin b{token, "mix this session", mode, kind, profile};
        if (!s.command(client, agent_request(kCommandAgentBegin, encode_agent_begin(b)), text)) {
            return false;
        }
        AgentBeginReply r;
        std::string why;
        decode_agent_begin_reply(text, r, why);
        session = r.session;
        base = r.base_revision;
        return true;
    }
    bool apply(const char* tool, std::vector<model::Operation> ops, std::string& text,
               uint64_t from = kAgent) {
        AgentApply a{session, tool, "because", {}};
        for (const auto& op : ops) a.members.push_back(bytes(op));
        return s.command(from, agent_request(kCommandAgentApply, encode_agent_apply(a)), text);
    }
    bool simple(const char* command, std::string& text, uint64_t from = kAgent) {
        return s.command(from, agent_request(command, encode_agent_session(session)), text);
    }
    bool commit(std::string& text) {
        AgentCommit c{session, base, "done"};
        return s.command(client, agent_request(kCommandAgentCommit, encode_agent_commit(c)), text);
    }
    // Starts the render; the reply comes through the host from follow().
    bool measure(std::string& text, uint64_t seq = 41) {
        CommandRequest r = agent_request(kCommandAgentMeasure, encode_agent_session(session));
        r.seq = seq;
        bool deferred = false;
        const bool ok = s.command(client, r, text, deferred);
        return ok && deferred;
    }
    // A CommandTarget::Track id carries track 0 (ADR-0348), any other none.
    bool run(const char* command, std::string& text) {
        const CommandSpec* spec = find_command(command);
        const int32_t target = spec && spec->target == CommandTarget::Track ? 0 : -1;
        AgentCommand c{session, command, command, "", "why", target};
        return s.command(client, agent_request(kCommandAgentCommand, encode_agent_command(c)), text);
    }
};

}  // namespace agent_rig
