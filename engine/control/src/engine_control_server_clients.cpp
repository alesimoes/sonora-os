// SPDX-License-Identifier: GPL-3.0-or-later
//
// EngineControlServer: its clients: attaching, framing what they send, sending to them.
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

namespace {

// The length of the message a frame belongs to, from its header (wire.h).
std::size_t message_length(const std::string& frame) {
    if (frame.size() < api::wire::kFrameHeaderBytes) return 0;
    std::size_t v = 0;
    for (int i = 0; i < 4; ++i) {
        v |= static_cast<std::size_t>(static_cast<uint8_t>(frame[i])) << (8 * i);
    }
    return v;
}

}  // namespace

void EngineControlServer::post_event(const api::EngineEvent& event) {
    std::string bytes;
    api::wire::encode(event, bytes);
    remember(event, bytes);
    send(bytes);
}

void EngineControlServer::post_transient(const api::EngineEvent& event) {
    std::string bytes;
    api::wire::encode(event, bytes);
    send(bytes);
}

void EngineControlServer::set_inputs_connected(uint32_t count, bool none_is_a_problem) {
    publisher_->set_inputs_connected(count);
    publisher_->set_health(api::kHealthNoInputs, count == 0 && none_is_a_problem);
}

void EngineControlServer::send_to(Client& client, const std::string& bytes) {
    if (!client.held.empty()) {
        if (client.overflowed) return;
        if (client.held_bytes + bytes.size() > opts_.max_held_bytes) {
            client.overflowed = overflowed_ = true;
            return;
        }
        Held h;
        h.bytes = bytes;
        client.held_bytes += bytes.size();
        client.held.push_back(std::move(h));
        return;
    }
    write_to(client, bytes);
}

void EngineControlServer::write_to(Client& client, const std::string& bytes) {
    if (!client.out) return;
    // Cannot fail for what the server sends: a Snapshot is trimmed to
    // kMaxModelBytes, under kMaxMessageBytes.
    std::vector<std::string> frames;
    std::string error;
    if (!api::wire::split_frames(bytes, frames, error)) return;
    for (std::string& f : frames) client.out(std::make_shared<const std::string>(std::move(f)));
}

void EngineControlServer::send_frames(Client& client, const std::vector<Frame>& frames) {
    if (!client.held.empty()) {
        if (client.overflowed) return;
        std::size_t size = 0;
        for (const Frame& f : frames) size += f->size();
        if (client.held_bytes + size > opts_.max_held_bytes) {
            client.overflowed = overflowed_ = true;
            return;
        }
        Held h;
        h.frames = frames;
        client.held_bytes += size;
        client.held.push_back(std::move(h));
        return;
    }
    write_frames(client, frames);
}

void EngineControlServer::write_frames(Client& client, const std::vector<Frame>& frames) {
    if (!client.out) return;
    for (const Frame& f : frames) client.out(f);
}

void EngineControlServer::send_to(ClientId id, const std::string& bytes) {
    const auto it = clients_.find(id);
    if (it != clients_.end()) send_to(it->second, bytes);
}

void EngineControlServer::send(const std::string& bytes) {
    for (auto& [id, client] : clients_) send_to(client, bytes);
}

EngineControlServer::ClientId EngineControlServer::attach(Outbound out, Refuse refuse,
                                                          Queued queued) {
    Inbound in;
    in.kind = Inbound::Kind::Attach;
    in.out = std::move(out);
    in.refuse = std::move(refuse);
    in.queued = std::move(queued);
    ClientId id = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        id = next_client_++;
        in.client = id;
        if (stopping_ || !running()) return id;
        backlog_[id] = 0;
        inbound_.push_back(std::move(in));
    }
    wake_.notify();
    return id;
}

void EngineControlServer::detach(ClientId client) {
    Inbound in;
    in.kind = Inbound::Kind::Detach;
    in.client = client;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        backlog_.erase(client);
        if (stopping_ || !running()) return;
        inbound_.push_back(std::move(in));
    }
    wake_.notify();
    room_.notify_all();
}

void EngineControlServer::deliver(ClientId client, std::string frame) {
    Inbound in;
    in.kind = Inbound::Kind::Frame;
    in.client = client;
    const std::size_t n = frame.size();
    in.bytes = std::move(frame);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_ || !running()) return;
        const auto b = backlog_.find(client);
        if (b != backlog_.end()) {
            b->second += n;
            if (b->second > peak_backlog_.load(std::memory_order_relaxed)) {
                peak_backlog_.store(b->second, std::memory_order_release);
            }
        }
        inbound_.push_back(std::move(in));
    }
    wake_.notify();
}

EngineControlServer::Room EngineControlServer::wait_for_room(ClientId client, int timeout_ms) {
    std::unique_lock<std::mutex> lock(mutex_);
    const auto settled = [this, client]() {
        if (stopping_) return true;
        const auto b = backlog_.find(client);
        return b == backlog_.end() || b->second < opts_.max_client_backlog_bytes;
    };
    if (!room_.wait_for(lock, std::chrono::milliseconds(timeout_ms), settled)) return Room::Full;
    if (stopping_ || backlog_.find(client) == backlog_.end()) return Room::Gone;
    return Room::Ok;
}

void EngineControlServer::forget(ClientId id) {
    if (agent_) agent_->client_gone(id);
    // A ride its client left before releasing (ADR-0009 §4 item 3): only
    // the tracks it was the last to ride, so a ride another client holds
    // stays where it is.
    for (auto it = riders_.begin(); it != riders_.end();) {
        if (it->second == id) {
            // Gain and pan both.
            playback_->apply_gain(document_->current(), it->first);
            // Nor a touch it never released, which would hold the track off
            // its lanes for good.
            playback_->touch(document_->current(), it->first, kAutoVolume, false);
            playback_->touch(document_->current(), it->first, kAutoPan, false);
            playback_->touch(document_->current(), it->first, kAutoTrim, false);
            it = riders_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = trim_rides_.begin(); it != trim_rides_.end();) {
        if (it->second.rider == id) {
            if (!playback_->tracks_moving() && it->first < session_.tracks().size()) {
                session_.tracks()[it->first]->set_trim(it->second.before);
            }
            playback_->touch(document_->current(), it->first, kAutoTrim, false);
            it = trim_rides_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = send_riders_.begin(); it != send_riders_.end();) {
        if (it->second == id) {
            playback_->restore_ride(document_->current(), it->first);
            it = send_riders_.erase(it);
        } else {
            ++it;
        }
    }
    large_.erase(id);
    handled_.erase(id);
    loads_.erase(id);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        backlog_.erase(id);
    }
    room_.notify_all();
}

void EngineControlServer::frame(ClientId id, std::string bytes) {
    const auto it = clients_.find(id);
    if (it == clients_.end()) return;
    Client& c = it->second;
    const bool needs_slot = c.reassembler.idle() &&
                            message_length(bytes) > opts_.large_message_bytes &&
                            large_.size() >= opts_.max_large_in_flight;
    if (c.parked.empty() && !needs_slot) {
        feed(id, c, bytes);
        return;
    }
    // Behind its own parked frames too, so the client's order holds.
    if (c.parked.empty()) parked_.push_back(id);
    c.parked.push_back(std::move(bytes));
}

void EngineControlServer::feed(ClientId id, Client& c, const std::string& bytes) {
    handled_[id] += bytes.size();
    if (c.reassembler.idle() && message_length(bytes) > opts_.large_message_bytes) {
        large_.insert(id);
        if (large_.size() > peak_large_.load(std::memory_order_relaxed)) {
            peak_large_.store(large_.size(), std::memory_order_release);
        }
    }
    std::string message, error;
    // `c` may be gone once refuse() or handle() returns.
    switch (c.reassembler.add(bytes, message, error)) {
        case api::wire::Reassembler::Result::Partial: return;
        case api::wire::Reassembler::Result::Error:
            large_.erase(id);
            refuse(id, "a frame out of place: " + error);
            return;
        case api::wire::Reassembler::Result::Complete:
            large_.erase(id);
            handle(id, message);
            return;
    }
}

void EngineControlServer::unpark() {
    while (!parked_.empty() && large_.size() < opts_.max_large_in_flight) {
        const ClientId id = parked_.front();
        bool waits = false;
        for (;;) {
            const auto it = clients_.find(id);
            if (it == clients_.end() || it->second.parked.empty()) break;
            Client& c = it->second;
            if (c.reassembler.idle() &&
                message_length(c.parked.front()) > opts_.large_message_bytes &&
                large_.size() >= opts_.max_large_in_flight) {
                waits = true;
                break;
            }
            const std::string bytes = std::move(c.parked.front());
            c.parked.pop_front();
            feed(id, c, bytes);
        }
        if (waits) break;
        parked_.pop_front();
    }
}

void EngineControlServer::release_handled() {
    if (handled_.empty()) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& [id, n] : handled_) {
            const auto b = backlog_.find(id);
            if (b != backlog_.end()) b->second -= std::min(n, b->second);
        }
    }
    handled_.clear();
    room_.notify_all();
}

void EngineControlServer::refuse(ClientId id, const std::string& why) {
    const auto it = clients_.find(id);
    if (it == clients_.end()) return;
    refused_.fetch_add(1, std::memory_order_acq_rel);
    // A client with no transport to close (InProcessEngine) loses the
    // message and stays; one on a socket is dropped, since a peer that
    // frames wrongly cannot be resynchronised.
    if (!it->second.refuse) return;
    const Refuse r = std::move(it->second.refuse);
    forget(id);
    clients_.erase(it);
    client_count_.store(clients_.size(), std::memory_order_release);
    r(why);
}

void EngineControlServer::take(Inbound& in) {
    switch (in.kind) {
        case Inbound::Kind::Attach: {
            Client& c = clients_[in.client];
            c.out = std::move(in.out);
            c.refuse = std::move(in.refuse);
            c.queued = std::move(in.queued);
            client_count_.store(clients_.size(), std::memory_order_release);
            greet(in.client);
            return;
        }
        case Inbound::Kind::Detach:
            forget(in.client);
            clients_.erase(in.client);
            client_count_.store(clients_.size(), std::memory_order_release);
            // The last interface gone: its edits reach the autosave now, not a period later.
            if (clients_.empty() && opts_.final_autosave) autosave_soon_ = true;
            return;
        case Inbound::Kind::Frame: frame(in.client, std::move(in.bytes)); return;
    }
}

void EngineControlServer::reply(ClientId to, uint64_t seq, DispatchResult result,
                                const std::string& message, uint64_t restored_at_ms) {
    if (to == kAgentClient) {
        if (agent_reply_.active && !agent_reply_.got) {
            agent_reply_.got = true;
            agent_reply_.result = result;
            agent_reply_.message = message;
        }
        return;
    }
    api::CommandReply r;
    r.seq = seq;
    r.result = result;
    r.message = message;
    r.restored_from_autosave_at = restored_at_ms;
    std::string bytes;
    api::wire::encode(r, bytes);
    send_to(to, bytes);
}

}  // namespace sonora
