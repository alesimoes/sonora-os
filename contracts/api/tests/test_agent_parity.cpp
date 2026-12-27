// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0380 E2/T2/U2: the document commands the engine stages are catalogue
// ids that no longer wait for the operator; the view commands it relays are
// catalogue ids that edit nothing and never pass for a document command;
// the relay's wire event round-trips and refuses any other id; the device
// and rate commands run in Full but not while recording.
#include <cstdio>
#include <iterator>
#include <set>
#include <string>

#include "sonora/api/agent_policy.h"
#include "sonora/api/agent_ui_relay.h"
#include "sonora/api/wire.h"
#include "sonora/command.h"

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

namespace {

bool mentions(const std::string& text, const char* what) {
    return text.find(what) != std::string::npos;
}

void staged_commands_are_not_held() {
    for (const AgentCommandTool& t : kAgentStagedCommands) {
        CHECK(find_command(t.command) != nullptr);
        CHECK(agent_command_mapped(t.tool, t.command));
        CHECK(!agent_command_held(t.tool, t.command, true));
        CHECK(!agent_command_relayed(t.command));
    }
    // The deletions the plan names: staged, so undo takes them back.
    for (const char* id : {"track.delete", "vca.delete", "track.playlist_delete_unused",
                           "edit.cut", "edit.clear", "edit.delete_time", "clip.gain_line_clear"}) {
        CHECK(agent_command_staged(id, id));
        CHECK(!agent_command_held(id, id, false));
    }
    // A destructive id the engine does not stage still waits.
    CHECK(agent_command_held("track.commit", "track.commit", false));
    for (const char* op : {"RemoveVca", "RemoveFolder", "RemoveGroup", "RemoveTrack"}) {
        CHECK(agent_op_removes(op));
    }
}

void relayed_commands_edit_nothing() {
    std::size_t n = 0;
    for (const char* id : kAgentUiCommands) {
        ++n;
        CHECK(find_command(id) != nullptr);
        CHECK(!agent_command_destructive(id));
        CHECK(!agent_command_staged(id, id));
        CHECK(agent_command_relayed(id));
        CHECK(agent_command_mapped(kAgentUiCommandTool, id));
    }
    // 77 since the five insert-chain edits left the relay (ADR-0380 review).
    CHECK(n >= 77);
    // The relay tool never carries a document command.
    CHECK(!agent_command_mapped(kAgentUiCommandTool, "track.delete"));
    CHECK(!agent_command_mapped(kAgentUiCommandTool, "transport.play"));
    std::string why;
    CHECK(check_agent_command(AgentProfile::Full, AgentMode::Auto, kAgentUiCommandTool, "zoom.in",
                              false, why));
    CHECK(!check_agent_command(AgentProfile::Full, AgentMode::Auto, kAgentUiCommandTool,
                               "zoom.in", true, why) &&
          mentions(why, kAgentRecording));
    CHECK(!check_agent_command(AgentProfile::Careful, AgentMode::Auto, kAgentUiCommandTool,
                               "zoom.in", false, why) &&
          mentions(why, kAgentPolicy));
    CHECK(agent_command_mapped("sync.tracks", "edit.sync_tracks"));
}

// ADR-0380 review: a relayed id runs on the interface's live document, so
// none may be one the job stages, holds, deletes with, or that the
// interface runs as a document edit (kAgentInterfaceDocumentCommands).
void no_relayed_command_edits_the_document() {
    std::set<std::string> edits;
    for (const char* id : kAgentInterfaceDocumentCommands) edits.insert(id);
    for (const char* id : kAgentDestructiveCommands) edits.insert(id);
    for (const AgentCommandTool& t : kAgentStagedCommands) edits.insert(t.command);
    for (const AgentHeldFileAct& a : kAgentHeldFileActs) edits.insert(a.command);
    for (const char* id : kAgentUiCommands) {
        if (edits.count(id) != 0) std::fprintf(stderr, "relayed but edits the document: %s\n", id);
        CHECK(edits.count(id) == 0);
    }
    for (const char* id : kAgentInterfaceDocumentCommands) {
        CHECK(find_command(id) != nullptr);
        CHECK(!agent_command_relayed(id));
        std::string why;
        for (const char* tool : {id, kAgentUiCommandTool}) {
            CHECK(!check_agent_command(AgentProfile::Full, AgentMode::Auto, tool, id, false, why) &&
                  mentions(why, kAgentPolicy) && mentions(why, "insert.remove"));
        }
    }
}

void devices_run_in_full() {
    std::string why;
    for (const char* id : {"engine.rate.switch", "audio.device.select", "audio.device.list",
                           "audio.output.select",
                           "devices.set_master"}) {
        CHECK(check_agent_command(AgentProfile::Full, AgentMode::Auto, id, id, false, why));
        CHECK(!check_agent_command(AgentProfile::Full, AgentMode::Auto, id, id, true, why) &&
              mentions(why, kAgentRecording));
    }
    CHECK(!check_agent_command(AgentProfile::Full, AgentMode::Auto, "app.quit", "app.quit", false,
                               why) &&
          mentions(why, kAgentPolicy));
}

void relay_event_round_trips() {
    const InterfaceCommand c{"track.height", "large", 3};
    const EngineEvent e = interface_command_event(c, 7);
    CHECK(e.kind == EventKind::InterfaceCommand && e.insert == 7);
    std::string bytes, why;
    wire::encode(e, bytes);
    EngineEvent back;
    CHECK(wire::decode(bytes, back, why));
    InterfaceCommand got;
    CHECK(read_interface_command(back, got, why) && got == c);

    const InterfaceCommand bare{"zoom.in", "", -1};
    CHECK(read_interface_command(interface_command_event(bare, 1), got, why) && got == bare);

    // Only a relayed id crosses: the interface runs what it is sent.
    EngineEvent forged = interface_command_event({"track.delete", "", 0}, 1);
    wire::encode(forged, bytes);
    CHECK(!wire::decode(bytes, back, why) && mentions(why, "track.delete"));
    forged = interface_command_event(bare, 1);
    forged.flags = 1;
    CHECK(!read_interface_command(forged, got, why));
    forged = interface_command_event(bare, 1);
    forged.track = -2;
    CHECK(!read_interface_command(forged, got, why));
}

}  // namespace

int main() {
    staged_commands_are_not_held();
    relayed_commands_edit_nothing();
    no_relayed_command_edits_the_document();
    devices_run_in_full();
    relay_event_round_trips();
    if (failures != 0) return 1;
    std::puts("agent_parity: ok");
    return 0;
}
