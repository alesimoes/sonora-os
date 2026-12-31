// SPDX-License-Identifier: GPL-3.0-or-later
//
// EngineControlServer: the document shown to the engine after a change.
#include "sonora/engine_control_server.h"
#include "engine_control_server_internal.h"
#include "sonora/missing_source.h"
#include "sonora/mix_assist_service.h"
#include "sonora/balance_commands.h"
#include "sonora/monitor_tap_follower.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <utility>
#include <variant>
#include <vector>

#include "bounce_range.h"
#include "sonora/active_folder.h"
#include "sonora/api/consolidate_argument.h"
#include "sonora/api/audio_device.h"
#include "sonora/api/autosave_restore.h"
#include "sonora/api/engine_rate.h"
#include "sonora/api/plugin_editor.h"
#include "sonora/api/plugin_graphs.h"
#include "sonora/api/wire.h"
#include "sonora/plugin_telemetry.h"
#include "sonora/audio_backend.h"
#include "sonora/bounce_offline_inserts.h"
#include "sonora/closed_take.h"
#include "sonora/consolidate_batch.h"
#include "sonora/elastic/elastic_commands.h"
#include "sonora/elastic/library_stretcher.h"
#include "sonora/factory_preset_reader.h"
#include "sonora/ltc_sync_control.h"
#include "sonora/device_set_control.h"
#include "sonora/varispeed_command.h"
#include "sonora/frame_text.h"
#include "sonora/group_arm.h"
#include "sonora/model/insert_strips.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/replication.h"
#include "sonora/model/session_file.h"
#include "sonora/playback_controller.h"
#include "sonora/revision_kind.h"
#include "sonora/plugin_block_list.h"
#include "sonora/plugin_editors.h"
#include "sonora/plugin_hosting.h"
#include "sonora/plugin_scanner.h"
#include "sonora/sample_edit.h"
#include "sonora/session.h"
#include "sonora/session_files/session_folder.h"
#include "sonora/session_files/tonematch_assets.h"
#include "sonora/session_saver.h"

namespace sonora {

void EngineControlServer::send_update(const model::ReplicationUpdate& update) {
    std::string out;
    api::wire::encode(to_wire(update), out);
    send(out);
}

void EngineControlServer::show_document(bool mix_changed) {
    const model::Snapshot& doc = document_->current();
    if (mix_changed) apply_mix();
    // Before the plan: a strip the document no longer has is off the tap
    // before its buffers can go (ADR-0354 §4).
    if (monitor_follower_) monitor_follower_->follow(doc);
    // Likewise the Reference view's sources (ADR-0419).
    if (balance_) balance_->follow(doc);
    std::string why;
    if (playback_->show(doc, why)) {
        unplayable_said_.clear();
        if (hosting_) hosting_->built(playback_->last_built_epoch());
        say_missing_media();
        // Once per change in the count, not per edit: the operator needs to
        // know MIDI is silent, not to be told so at every nudge.
        const uint32_t silent = playback_->last_report().silent_midi_tracks;
        if (silent != silent_midi_said_) {
            silent_midi_said_ = silent;
            if (silent > 0) {
                api::EngineEvent e;
                e.kind = api::EventKind::Notice;
                e.text = "playback: " + std::to_string(silent) +
                         (silent == 1 ? " MIDI or instrument track plays"
                                      : " MIDI or instrument tracks play") +
                         " nothing yet; this version edits and saves MIDI but does not play it";
                post_event(e);
            }
        }
    } else {
        // What plays does not change; the operator must know the edit is
        // not what is heard, once per fault: every edit while it lasts
        // fails the same way, and 250 moves of a fader were 250 notices.
        if (why == unplayable_said_) return;
        unplayable_said_ = why;
        api::EngineEvent e;
        e.kind = api::EventKind::Notice;
        e.text = "playback: the session as edited cannot be played: " + why;
        post_event(e);
    }
}

void EngineControlServer::warn_midi_budget() {
    const model::History& h = document_->history();
    const uint64_t max = h.midi_max_entries();
    const uint64_t now = h.current_midi_entries();
    // now >= 0.9 max, in integers.
    const bool high = now * 10 >= max * 9;
    if (high && !midi_warned_) {
        api::EngineEvent e;
        e.kind = api::EventKind::Notice;
        e.text = "MIDI holds " + std::to_string(now) + " of the " + std::to_string(max) +
                 " notes and events this engine allows (midi_max_entries): past it undo history"
                 " goes first, then edits and take placements are refused";
        post_event(e);
    }
    midi_warned_ = high;
}

void EngineControlServer::document_changed_by_engine(
    const std::vector<model::ReplicationUpdate>& updates) {
    for (const model::ReplicationUpdate& u : updates) send_update(u);
    // As for a client's edit: the chains follow the document, then the plan
    // is built from it.
    if (hosting_) hosting_->show(document_->current(), false);
    show_document(false);
    show_inserts(false);
}

}  // namespace sonora
