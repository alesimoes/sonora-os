// SPDX-License-Identifier: GPL-3.0-or-later
//
// EngineAdapter on the control API (ADR-0007 M4, M7): every call goes to an
// api::EngineControl and its StateView: ui/client's SocketEngine on the real
// engine's socket, or FakeEngine (contracts/api/testing) when no engine is
// running and in the tests. Either way this class and everything above it
// are unchanged.
//
// The Qt interface is not given InProcessEngine: ADR-0007 §3 keeps Qt, Mesa
// and LLVM out of the process that holds the take, so the Qt UI meets the
// real engine across the process boundary M7 builds.
//
// The model path shares the engine's inbox with the command path, so it is
// separated here: model updates, and the replies to requests made through
// submitModel(), go to the model sink (ReplicaDocument), never to the
// status line's command replies.
//
// No Qt type here, so it is tested without a display.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "engine_adapter.h"
#include "sonora/api/engine_control.h"

namespace sonora::ui {

class ControlAdapter final : public EngineAdapter {
public:
    explicit ControlAdapter(api::EngineControl& engine) : engine_(engine) {}

    bool connect(std::string& error) override;
    const EngineInfo& info() const override { return info_; }
    uint64_t send(const std::string& command, const CommandContext& ctx) override;
    void poll(std::vector<CommandOutcome>& replies) override;
    void take_events(std::vector<EngineEvent>& out) override;
    void frame(EngineFrame& out) const override;
    float take_peak(uint32_t index) override;
    float take_bus_peak(uint32_t side) override;
    float take_post_peak(uint32_t index, uint32_t side) override;
    float take_aux_peak(uint32_t bus, uint32_t side) override;
    bool engine_alive(uint64_t now_ns) const override;
    uint64_t send_track_param(uint32_t track, api::ParamId param, float value,
                              api::Gesture gesture) override;
    uint64_t send_monitor_source(MonitorKind kind, uint64_t strip_id) override;
    uint64_t send_monitor_reset() override;
    bool read_scope(ScopeCopy& out) const override;
    uint64_t send_send_level(uint64_t send, float linear) override;
    uint64_t send_aux_gain(uint64_t bus, float linear,
                           api::Gesture gesture = api::Gesture::Move) override;
    uint64_t send_plugin_parameter(uint64_t insert, const std::string& key, float value) override;
    bool take_catalog(api::PluginCatalog& out) override;
    bool take_telemetry(std::vector<api::PluginTelemetry>& out) override;

    using ModelSink = std::function<void(const std::vector<api::ModelUpdate>& updates,
                                         const std::vector<api::CommandReply>& replies)>;
    // Called from poll() with what arrived for the model, possibly nothing.
    void setModelSink(ModelSink sink) { model_sink_ = std::move(sink); }
    // Called from poll() with each SessionFolder event (ADR-0018 §4), before
    // the model sink: the engine announces a Save As's new folder before its
    // reply, and the reply's handler decides from the folder whether the
    // session moved. The shell's own sessionFolder signal comes only after
    // poll() returns, too late for a reply in the same poll.
    using FolderSink = std::function<void(const std::string& folder, bool untitled)>;
    void setFolderSink(FolderSink sink) { folder_sink_ = std::move(sink); }
    uint64_t submitModel(const api::ModelRequest& request);

    // Preferences engine settings (ADR-0204): the set's seq, or 0 when the
    // backend has no settings path. Each Report that arrives goes to the
    // sink from poll(), the ones answering a set and the unasked ones alike.
    uint64_t send_settings(const api::EngineSettingsSet& request) {
        return engine_.send_settings(request);
    }
    using SettingsSink = std::function<void(const api::EngineSettingsReport& report)>;
    void setSettingsSink(SettingsSink sink) { settings_sink_ = std::move(sink); }
    // Each AudioDevices and AudioOutput event (ADR-0248), from poll(), for the
    // Preferences' device rows; they are not among take_events()'s.
    using DeviceSink = std::function<void(const api::EngineEvent& event)>;
    void setDeviceSink(DeviceSink sink) { device_sink_ = std::move(sink); }
    // Each DeviceSet event (ADR-0289, protocol 102), raw, for the Interfaces
    // panel: api::decode_device_set() reads its text there.
    using InterfacesSink = std::function<void(const api::EngineEvent& event)>;
    void setInterfacesSink(InterfacesSink sink) { interfaces_sink_ = std::move(sink); }
    // Each LtcSync event (ADR-0124, protocol 96), raw, for the Sync window:
    // api::read_ltc_sync_event() reads it there.
    using LtcSink = std::function<void(const api::EngineEvent& event)>;
    void setLtcSink(LtcSink sink) { ltc_sink_ = std::move(sink); }
    // Each MissingMedia event (ADR-0301, protocol 104), raw, for the
    // missing-media model: api::from_event() reads it there. Not among
    // take_events()'s.
    using MissingMediaSink = std::function<void(const api::EngineEvent& event)>;
    void setMissingMediaSink(MissingMediaSink sink) { missing_media_sink_ = std::move(sink); }
    // Each AgentState and AgentAudit event (ADR-0337, protocol 110), raw, for
    // the Mix Agent panel; they are not among take_events()'s. The replies to
    // the panel's own agent.* commands go to the reply sink, not to the
    // shell's status line: a refusal there is the panel's held notice.
    using AgentSink = std::function<void(const api::EngineEvent& event)>;
    void setAgentSink(AgentSink sink) { agent_sink_ = std::move(sink); }
    // Each InterfaceCommand event (ADR-0380 U2, protocol 126), raw: the
    // agent's view, window and tool commands, for agent_ui_relay.h to run.
    // Not among take_events()'s.
    using InterfaceCommandSink = std::function<void(const api::EngineEvent& event)>;
    void setInterfaceCommandSink(InterfaceCommandSink sink) {
        interface_command_sink_ = std::move(sink);
    }
    using AgentReplySink = std::function<void(const std::string& command, bool ok,
                                              const std::string& message)>;
    void setAgentReplySink(AgentReplySink sink) { agent_reply_sink_ = std::move(sink); }
    // The replies to loudness.monitor.source and .reset (ADR-0354), for the
    // loudness monitor's held notice: an engine's "no such strip" must stay
    // on the window, not flash on the status line.
    using MonitorReplySink = std::function<void(const std::string& command, bool ok,
                                                const std::string& message)>;
    void setMonitorReplySink(MonitorReplySink sink) { monitor_reply_sink_ = std::move(sink); }
    // Each BalanceSpectra (ADR-0419), for the Reference view, from poll().
    using BalanceSink = std::function<void(const api::BalanceSpectra& spectra)>;
    void setBalanceSink(BalanceSink sink) { balance_sink_ = std::move(sink); }
    // balance.analysis.set and .reset; the replies go to the sink below, so a
    // refusal is held on the view and not flashed on the status line.
    uint64_t send_balance_analysis(bool enabled);
    uint64_t send_balance_reset();
    using BalanceReplySink = std::function<void(bool ok, const std::string& message)>;
    void setBalanceReplySink(BalanceReplySink sink) { balance_reply_sink_ = std::move(sink); }
    // Each Bounce event is offered here first: true keeps it from
    // take_events(), for Mix Balance's own pre-fader renders (ADR-0315), which
    // are not the Bounce window's. It must not send while it is called.
    using BounceClaim = std::function<bool(const api::EngineEvent& event)>;
    void setBounceClaim(BounceClaim claim) { bounce_claim_ = std::move(claim); }

    // Which connection to the engine is up: 0 for none, and a new value for
    // each new one (SocketEngine's greetings). An engine in this process has
    // no connection to lose and needs no probe.
    using ConnectionProbe = std::function<uint64_t()>;
    // Told, after the model sink, when the connection went (false) or was
    // replaced (true). Every request without a reply by then is lost: its
    // seq is forgotten and a lost command is reported on the status line.
    using LinkSink = std::function<void(bool up)>;
    void watchConnection(ConnectionProbe probe, LinkSink sink);
    // link_error()'s source: SocketEngine::link_problem on the real engine.
    using LinkError = std::function<std::string()>;
    void setLinkError(LinkError probe) { link_error_ = std::move(probe); }
    std::string link_error() const override { return link_error_ ? link_error_() : std::string(); }

    // Requests unanswered are remembered up to this many each, the oldest
    // forgotten first, so an engine that never answers costs bounded memory.
    static constexpr std::size_t kMaxAwaiting = 1024;
    std::size_t awaiting_model_replies() const { return model_seqs_.size(); }
    std::size_t awaiting_command_replies() const { return pending_.size(); }
    // The backend itself, for a screenshot scene that scripts the fake.
    api::EngineControl& backend() { return engine_; }

private:
    // The monitor tap's readings into the frame (control_adapter_monitor.cpp).
    void fill_monitor_tap(EngineFrame& out) const;

    api::EngineControl& engine_;
    EngineInfo info_;
    ModelSink model_sink_;
    FolderSink folder_sink_;
    SettingsSink settings_sink_;
    BalanceSink balance_sink_;
    BalanceReplySink balance_reply_sink_;
    DeviceSink device_sink_;
    InterfacesSink interfaces_sink_;
    LtcSink ltc_sink_;
    MissingMediaSink missing_media_sink_;
    AgentSink agent_sink_;
    InterfaceCommandSink interface_command_sink_;
    AgentReplySink agent_reply_sink_;
    MonitorReplySink monitor_reply_sink_;
    BounceClaim bounce_claim_;
    ConnectionProbe probe_;
    LinkSink link_sink_;
    LinkError link_error_;
    uint64_t connection_ = 0;
    std::set<uint64_t> model_seqs_;             // model requests awaiting a reply
    std::vector<api::CommandReply> model_replies_;
    struct Awaited {
        std::string name;   // the command, or what a live change moved, for the status line
        bool live = false;  // a live parameter (CommandOutcome::live)
    };
    std::map<uint64_t, Awaited> pending_;
    void await(uint64_t seq, std::string name, bool live);
    api::Inbox inbox_;
    std::vector<EngineEvent> events_;   // received, not yet taken
    api::PluginCatalog catalog_;        // the latest received
    bool catalog_new_ = false;          // and not yet taken
    // Telemetry frames received and not yet taken; capped, the oldest
    // dropped, so a shell that stops taking them does not grow this.
    std::vector<api::PluginTelemetry> telemetry_;
    mutable api::StateFrame state_;     // kept, so a tick does not allocate
};

}  // namespace sonora::ui
