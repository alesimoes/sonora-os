// SPDX-License-Identifier: GPL-3.0-or-later
//
// What EngineControlServer's source files share (engine_control_server*.cpp).
// Private to engine/control.
#pragma once

#include <chrono>
#include <cstdint>
#include <string>

#include "sonora/api/wire.h"
#include "sonora/engine_control_server.h"
#include "sonora/frame_text.h"
#include "sonora/model/replication.h"
#include "sonora/plugin_scanner.h"

namespace sonora {

inline namespace server_detail {

inline uint64_t steady_ns() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
}

inline api::ModelUpdate to_wire(const model::ReplicationUpdate& u) {
    api::ModelUpdate m;
    switch (u.kind) {
        case model::ReplicationUpdate::Kind::Op: m.kind = api::ModelUpdateKind::Op; break;
        case model::ReplicationUpdate::Kind::Undo: m.kind = api::ModelUpdateKind::Undo; break;
        case model::ReplicationUpdate::Kind::Redo: m.kind = api::ModelUpdateKind::Redo; break;
        case model::ReplicationUpdate::Kind::Snapshot:
            m.kind = api::ModelUpdateKind::Snapshot;
            break;
        case model::ReplicationUpdate::Kind::SnapshotHeader:
            m.kind = api::ModelUpdateKind::SnapshotHeader;
            break;
        case model::ReplicationUpdate::Kind::SnapshotPart:
            m.kind = api::ModelUpdateKind::SnapshotPart;
            break;
    }
    m.part_count = u.part_count;
    m.part_bytes = u.part_bytes;
    m.revision = u.revision;
    m.undo_floor = u.undo_floor;
    m.next_id = u.next_id;
    m.bytes = u.bytes;
    m.label = u.label;
    return m;
}

// What a loop take refuses of a transport change, or "". The wraps keep to
// the A and B the take's files give, which recovery reads back (ADR-0016
// §1, §5); and a mode changed under the take would have every screen show
// one the take is not in.
inline std::string loop_take_refusal(const model::Transport& was, const model::Transport& now) {
    if (now.loop != was.loop) {
        return "the loop range cannot change while loop record runs (from " +
               frame_text(static_cast<uint64_t>(was.loop[0])) + " to " +
               frame_text(static_cast<uint64_t>(was.loop[1])) + "); stop ends the take";
    }
    if (now.loop_playback != was.loop_playback) {
        return "loop playback cannot change while loop record runs; stop ends the take";
    }
    if (now.loop_record != was.loop_record) {
        return "the record mode cannot change while loop record runs; stop ends the take";
    }
    return {};
}

// What a take refuses of the punch range, or "". The take copied it when it
// started and its files' Description names it, which recovery reads back; a
// change saved under it would leave the session saying a range the take did
// not use. The rolls are in no file, so a change waits for the next roll.
inline std::string take_punch_refusal(const model::Transport& was, const model::Transport& now) {
    if (now.quick_punch != was.quick_punch || now.rolls_on != was.rolls_on) {
        return "a take is recording; the record mode changes after Stop";
    }
    if (now.punch == was.punch) return {};
    return "a take is recording; the punch range changes after Stop";
}

// This engine hosts no plugin until engine/plugin_client lands (ADR-0012
// checklist 4). It says so rather than accept an insert it would play dry
// or silent with nothing on screen to say why: an operation that would
// start a host is NotImplemented, its catalog is empty, every insert a
// loaded session holds shows faulted, and the health flag is up.
const char* const kNoHosting =
    "plugin hosting is not in this engine yet (engine/plugin_client, ADR-0012 checklist 4)";

// By index and by ordered key, not by a walk of the whole catalog: a
// compound of 256 inserts against thousands of plugins is one turn
// (rt-engineer on #95).
inline const api::PluginInfo* catalog_find(const PluginScanner::Catalog& c, model::PluginFormat format,
                                    const std::string& id) {
    return c.find_plugin(static_cast<api::PluginFormat>(format), id);
}

inline std::string host_id(const model::PluginRef& p) {
    return p.format == model::PluginFormat::Vst3 ? "vst3:" + p.id : p.id;
}

inline uint64_t steady_ms_now() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
}

}  // namespace server_detail

// --- Snapshots off the document thread (ADR-0015 §4) ---------------------------

struct EngineControlServer::SnapshotJob {
    // The document's history as it was asked for; it shares every state with
    // the document, so the copy is a few hundred pointers. Freed once encoded.
    std::unique_ptr<model::History> history;
    uint64_t generation = 0;
    uint64_t revision = 0;
    // Clients whose `held` still has it to send; the control thread's alone.
    std::size_t holders = 0;
    // The worker's results, read by the control thread once `done` is seen.
    std::atomic<bool> done{false};
    bool ok = false;
    std::string error;
    uint64_t floor = 0;
    bool floor_followed = false;
    // Header, parts, window: each message's frames, shared by every client.
    std::vector<std::vector<EngineControlServer::Frame>> messages;
};

}  // namespace sonora
