// SPDX-License-Identifier: GPL-3.0-or-later
//
// EngineControlServer: why a request is refused as the session stands.
#include "sonora/engine_control_server.h"
#include "engine_control_server_internal.h"
#include "sonora/missing_source.h"
#include "sonora/mix_assist_service.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <utility>
#include <variant>
#include <vector>

#include "bounce_range.h"
#include "insert_width_refusal.h"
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
#include "sonora/insert_shape.h"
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

namespace {

// ADR-0012, amendment of 2026-10-19, item 6: an insert a client adds names
// a plugin the catalog does not have yet, while the first scan of this run
// has not completed.
const char* const kScanRunning = "the plug-in scan is still running";

// A ReplaceInsert's plug-in goes where the one it replaces is.
std::uint8_t slot_of(const model::TrackEdit& strip, model::Id replaced, std::uint8_t slot) {
    for (const model::Insert& in : strip.inserts)
        if (replaced != 0 && in.id == replaced) return in.slot;
    return slot;
}

}  // namespace

std::string EngineControlServer::transport_refusal(const model::Snapshot& doc,
                                                   model::MemberRef member) const {
    const auto* set = member.get_if<model::SetSettings>();
    if (set == nullptr || !take_open_or_requested()) return {};
    std::string why = take_punch_refusal(doc.settings.transport, set->settings.transport);
    if (!why.empty() || !session_.loop_take_running()) return why;
    return loop_take_refusal(doc.settings.transport, set->settings.transport);
}

std::string EngineControlServer::structure_lock(std::vector<bool>& pinned) const {
    pinned.clear();
    // A take about to start has its rows already (#162 review B2).
    if (playback_->record_requested()) return model::take_starting_track_refusal();
    // A closing take's files are placed on the document's tracks at their
    // engine rows once they are in (closed_take.cpp): every row stays, the
    // tracks that recorded it armed or not (#162 review B2).
    if (const int take = session_.closing_take()) return model::take_closing_track_refusal(take);
    if (session_.transport().state() != TransportState::Recording &&
        session_.recording_take() == 0) {
        return {};
    }
    // Arming is fixed for a take: the armed rows are the ones it records.
    const auto& tracks = session_.tracks();
    pinned.assign(tracks.size(), false);
    for (std::size_t i = 0; i < tracks.size(); ++i) pinned[i] = tracks[i]->rec_armed();
    return {};
}

std::string EngineControlServer::structure_refusal(const model::Snapshot& doc,
                                                   model::MemberRef member) const {
    std::vector<model::Id> after;
    if (!model::track_order_after(doc, member, after)) return {};
    const std::size_t engine_tracks = session_.tracks().size();
    if (after.size() > doc.edit->tracks.size() && after.size() > engine_tracks) {
        return "the engine was started with " + std::to_string(engine_tracks) +
               " tracks and the session has them all; delete a track before adding another";
    }
    std::vector<bool> pinned;
    if (std::string locked = structure_lock(pinned); !locked.empty()) return locked;
    return model::pinned_track_refusal(*doc.edit, after, pinned, "is recording", "stop recording");
}

std::string EngineControlServer::playlist_refusal(const model::EditState& now,
                                                  const std::vector<model::Id>& changed) const {
    if (changed.empty()) return {};
    if (playback_->record_requested()) return model::take_starting_playlist_refusal();
    // A closing take is placed on whatever playlist is active when its
    // files are in, on every track that recorded it, armed or not by then.
    if (const int take = session_.closing_take()) return model::take_closing_playlist_refusal(take);
    if (session_.transport().state() != TransportState::Recording &&
        session_.recording_take() == 0) {
        return {};
    }
    const auto& tracks = session_.tracks();
    std::vector<bool> pinned(tracks.size(), false);
    for (std::size_t i = 0; i < tracks.size(); ++i) pinned[i] = tracks[i]->rec_armed();
    return model::pinned_playlist_refusal(now, changed, pinned);
}

std::string EngineControlServer::step_refusal(bool undo) const {
    const model::History& h = document_->history();
    if (undo ? !h.can_undo() : !h.can_redo()) return {};
    const auto& target = h.step_edit(undo ? h.undo_depth() - 1 : h.undo_depth() + 1);
    const model::EditState& now = *document_->current().edit;
    if (std::string refused = playlist_refusal(now, model::active_playlist_changes(now, *target));
        !refused.empty()) {
        return refused;
    }
    const std::vector<model::Id> after = model::track_order(*target);
    if (after == model::track_order(now)) return {};
    std::vector<bool> pinned;
    if (std::string locked = structure_lock(pinned); !locked.empty()) return locked;
    return model::pinned_track_refusal(now, after, pinned, "is recording", "stop recording");
}

std::string EngineControlServer::catalog_refusal(const model::Snapshot& doc, model::MemberRef member) const {
    const model::PluginRef* ref = nullptr;
    const model::TrackEdit* on = nullptr;
    if (const auto* k = member.get_if<model::SetInsertKey>()) {
        // ADR-0058 §1: only a plug-in with a side-chain input takes a key.
        // One the catalog and this run's probes do not know is let through:
        // it is out of the chain anyway, and apply() judges the rest.
        if (k->key_bus == 0 || !scanner_) return {};
        for (const auto& t : doc.edit->tracks)
            for (const model::Insert& in : t->inserts)
                if (in.id == k->insert) ref = &in.plugin;
        if (ref == nullptr) return {};
        const auto& c = scanner_->catalog();
        uint32_t keys = 1;
        std::string name = ref->name;
        if (const api::PluginInfo* p = catalog_find(*c, ref->format, ref->id)) {
            keys = p->key_inputs;
            name = p->name;
        } else if (const plugin::probe::Record* rec = c->any_probe(host_id(*ref))) {
            keys = rec->sidechain_in;
        }
        if (keys != 0) return {};
        return std::string(model::insert_key_refusal::kNoKeyInput) + ": " + name +
               " cannot be keyed by a bus";
    }
    // A return's or the Master's chain is stereo, as its TrackEdit says
    // (ADR-0244).
    std::shared_ptr<const model::TrackEdit> strip;
    const auto strip_of = [&](model::Id id) {
        if (id == model::kMasterOutput) {
            strip = model::master_chain_track(*doc.edit);
            return;
        }
        for (const model::Bus& b : doc.edit->buses)
            if (b.id == id) strip = model::bus_chain_track(b);
    };
    std::uint8_t slot = 0;
    model::Id replaced = 0;
    if (const auto* a = member.get_if<model::AddInsert>()) {
        ref = &a->plugin;
        slot = a->slot;
        for (const auto& t : doc.edit->tracks)
            if (t->id == a->track) on = t.get();
        if (on == nullptr) strip_of(a->track);
    } else if (const auto* r = member.get_if<model::ReplaceInsert>()) {
        ref = &r->plugin;
        model::StripInsertAt at;
        replaced = r->insert;
        if (model::find_strip_insert(*doc.edit, r->insert, at)) {
            if (at.kind == model::StripKind::Track) {
                on = doc.edit->tracks[at.strip].get();
            } else {
                strip_of(model::strip_op_id(*doc.edit, at));
            }
        }
    } else {
        return {};
    }
    if (on == nullptr) on = strip.get();
    // apply() names a track or insert that is not there.
    if (on == nullptr) return {};
    if (!scanner_) return kNoHosting;
    const auto& c = scanner_->catalog();
    if (!c->disabled.empty()) return c->disabled;
    if (const api::PluginInfo* p = catalog_find(*c, ref->format, ref->id)) {
        // The catalog's refusal words (§8).
        if (!p->usable) return p->name + " cannot be used: " + p->refusal;
        // ADR-0367: judged at its slot of the chain, which a widening insert
        // before it may have made stereo.
        return insert_width_refusal(*c, *on, slot_of(*on, replaced, slot), replaced,
                                    api::InsertShape{p->inputs, p->outputs, p->widen}, p->name);
    }
    // Not in the catalog sent: a probe this run finished for it (a chain
    // start, or the scan running) is as good.
    if (const plugin::probe::Record* rec = c->any_probe(host_id(*ref))) {
        const std::string name = rec->name.empty() ? ref->id : rec->name;
        if (!rec->ok()) return name + " cannot be used: " + rec->reason;
        return insert_width_refusal(*c, *on, slot_of(*on, replaced, slot), replaced, record_shape(*rec), name);
    }
    if (!c->scanned) return kScanRunning;
    return "no plugin " + ref->id + " is installed";
}

}  // namespace sonora
