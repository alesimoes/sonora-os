// SPDX-License-Identifier: GPL-3.0-or-later
//
// PluginHosting: reading plug-in states out of the hosts (a flush).
#include "sonora/plugin_hosting.h"
#include "plugin_hosting_internal.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <random>
#include <sstream>
#include <thread>
#include <tuple>

#include "sonora/api/state_block.h"
#include "sonora/json/json.h"
#include "sonora/model/insert_strips.h"
#include "sonora/plan_builder.h"
#include "sonora/plugin_editor_link.h"
#include "sonora/platform/process.h"
#include "sonora/plugin/host_control.h"
#include "sonora/plugin/probe_record.h"
#include "sonora/plugin_chain_runner.h"
#include "sonora/plugin_client/host_supervisor.h"
#include "sonora/plugin_client/plugin_client.h"
#include "sonora/plugin_scanner.h"
#include "sonora/session.h"
#include "sonora/sha256.h"

namespace sonora {

// ---- FlushPluginState (§8)

uint64_t PluginHosting::request_states(model::Id only, const model::Snapshot& doc, bool no_copy,
                                       model::Id only_track) {
    const uint64_t id = next_flush_++;
    Flush& f = flushes_[id];
    f.id = id;
    // ADR-0029 §6: the hosts save the files a state names into the session
    // folder, and name them relative to it.
    f.save_dir = session_dir();
    for (auto& [track, cp] : chains_) {
        Chain& c = *cp;
        if (only_track != 0 && c.track != only_track) continue;
        const model::TrackEdit* t = nullptr;
        for (const auto& tp : strips(doc))
            if (tp->id == c.track) t = tp.get();
        for (uint32_t i = 0; i < c.running_spec.size(); ++i) {
            const model::Id insert = c.running_spec[i].insert;
            if (only != 0 && insert != only) continue;
            // A swap would fail this read: the re-creation starts again
            // once it is answered.
            defer_reconfigure(c);
            std::string who = "insert " + std::to_string(insert);
            if (t) {
                for (const model::Insert& in : t->inserts)
                    if (in.id == insert) who = where(*t, in);
            }
            if (!c.running || c.running->down()) {
                f.failed.push_back(who + ": its plug-in host is down, so its state could not be read");
                continue;
            }
            if (c.running->restarting() || !c.running->host()) {
                f.failed.push_back(who + ": its plug-in host is restarting; save again once it runs");
                continue;
            }
            ask_state(f, c, i, who, no_copy);
        }
    }
    send_due_states(steady_ms());
    finish_flush_if_done(id);
    return id;
}

void PluginHosting::ask_state(const Flush& f, Chain& c, uint32_t instance, const std::string& who, bool no_copy) {
    if (next_state_request_ == 0) next_state_request_ = 1;
    const uint32_t request = next_state_request_++;
    pc::GetState ask;
    ask.request = request;
    ask.instance = instance;
    ask.save_dir = f.save_dir;
    // During a take the hosts copy and hash nothing (ADR-0029 §6): no
    // bulk I/O competes with the disk thread.
    ask.flags = no_copy ? pc::kGetStateNoCopy : 0u;
    PluginStateRequests::Request r;
    r.flush = f.id;
    r.insert = c.running_spec[instance].insert;
    r.track = c.track;
    r.host = c.running->host();
    r.where = who;
    pc::encode(ask, r.frame);
    // A save that may copy plugin files waits for them (host_control.h)
    // and goes one host at a time (ADR-0151 §1); each deadline starts
    // when its host begins on it (plugin_hosting_state.h).
    r.timeout_ms = pc::state_reply_timeout_ms(ask);
    r.copies = !ask.save_dir.empty() && !(ask.flags & pc::kGetStateNoCopy);
    state_requests_.add(request, std::move(r));
}

void PluginHosting::send_due_states(uint64_t now_ms) {
    // A send that fails frees the copying turn, so ask again until none is due.
    for (auto due = state_requests_.due(now_ms); !due.empty(); due = state_requests_.due(now_ms)) {
        for (auto& [request, frame] : due) {
            const PluginStateRequests::Request* r = state_requests_.find(request);
            std::string e;
            if (!r || r->host->send(frame, e)) continue;
            const PluginStateRequests::Request gone = state_requests_.remove(request, now_ms);
            flushes_[gone.flush].failed.push_back(gone.where + ": its state could not be asked for: " + e);
            finish_flush_if_done(gone.flush);
        }
    }
}

void PluginHosting::take_state_reply(model::Id track, const std::string& bytes) {
    pc::State m;
    std::string e;
    if (!pc::decode(bytes, m, e)) return;
    // The supervisor accepted it as the answer to a GetState this host has
    // outstanding; ids are unique across hosts, so it is the one asked.
    PluginStateRequests::Request r;
    if (!state_requests_.answered(m.request, track, steady_ms(), r)) return;
    Flush& f = flushes_[r.flush];
    switch (m.status) {
        case pc::StateStatus::Ok: {
            // The host's list is untrusted: each file is checked against the
            // rule a session file is (model::plugin_file_problem, the byte
            // caps included) before anything is joined to the folder. The
            // saver checks each is there with its size and syncs it.
            StateRead read;
            read.insert = r.insert;
            std::string bad;
            for (const pc::StateFile& file : m.files) {
                read.files.push_back(model::PluginFileRef{file.path, file.sha256, file.bytes});
                const std::string why = model::plugin_file_problem(read.files.back());
                if (!why.empty() && bad.empty()) bad = file.path.substr(0, 256) + ": " + why;
            }
            if (bad.empty()) bad = model::plugin_files_problem(read.files);
            if (!bad.empty()) {
                f.failed.push_back(r.where + ": the plug-in's state names a file the session cannot hold (" + bad +
                                   ")");
                break;
            }
            read.sha256 = sha256_hex(m.bytes);
            read.bytes = std::move(m.bytes);
            f.states.push_back(std::move(read));
            break;
        }
        case pc::StateStatus::Empty: {
            StateRead read;
            read.insert = r.insert;
            f.states.push_back(std::move(read));
            break;
        }
        case pc::StateStatus::Failed:
            f.failed.push_back(r.where + ": the plug-in could not save its state" +
                               (m.text.empty() ? std::string() : " (" + m.text + ")"));
            break;
    }
    // The copying turn this answer frees goes to the next host waiting.
    send_due_states(steady_ms());
    finish_flush_if_done(r.flush);
}

void PluginHosting::fail_state_requests(model::Id track, const std::string& why) {
    fail_file_sets(track, why);
    std::set<uint64_t> touched;
    for (const PluginStateRequests::Request& r : state_requests_.remove_track(track)) {
        flushes_[r.flush].failed.push_back(r.where + ": " + why);
        touched.insert(r.flush);
    }
    if (!touched.empty()) send_due_states(steady_ms());
    for (const uint64_t f : touched) finish_flush_if_done(f);
}

void PluginHosting::follow_state_requests(uint64_t now_ms) {
    // host_control.h: a GetState unanswered past state_reply_timeout_ms (the
    // one its host is serving; one still queued has not started its clock)
    // is a hung host, killed; the crash path restarts it from the session's
    // last saved state. `host` is still the bound one: anything that unbinds
    // it fails its requests first.
    for (const PluginStateRequests::Request& r : state_requests_.late(now_ms)) {
        r.host->signal_kill();
        fail_state_requests(r.track, "its plug-in did not hand over its state within " +
                                         std::to_string(r.timeout_ms / 1000) + " s, so its host was restarted");
    }
}

void PluginHosting::finish_flush_if_done(uint64_t flush) {
    if (state_requests_.flush_pending(flush)) return;
    const auto it = flushes_.find(flush);
    if (it == flushes_.end()) return;
    Flush done = std::move(it->second);
    flushes_.erase(it);
    if (!done.for_reconfigure) {
        flushes_done_.push_back(std::move(done));
        return;
    }
    // Nobody waits for one whose chain gave it up (drop_capture).
    for (auto& [track, c] : chains_) {
        if (c->capture != flush) continue;
        c->capture = 0;
        c->captured = std::move(done);
        return;
    }
}

std::vector<PluginHosting::Flush> PluginHosting::take_flushes() {
    std::vector<Flush> out;
    out.swap(flushes_done_);
    return out;
}

std::vector<model::Operation> PluginHosting::states_saved(const Flush& flush, const model::Snapshot& doc) {
    std::vector<model::Operation> ops;
    for (const StateRead& s : flush.states) {
        if (!insert_in(doc, s.insert)) continue;
        std::optional<model::StateRef> want;
        if (!s.sha256.empty())
            want = model::StateRef{model::plugin_state_file(s.sha256), s.sha256, s.bytes.size(), s.files};
        // The host hashed each file as it wrote it, and the saver made them
        // durable: a restart need not hash them again.
        plugin_files_.trust(s.files);
        const model::InsertMix* m = doc.mix.find_insert(s.insert);
        const std::optional<model::StateRef> have = m ? m->state : std::nullopt;
        if (!(have == want)) ops.push_back(model::SetInsertState{s.insert, want});
        // A restart of whichever chain holds the insert now restores this,
        // the state the document is about to name.
        for (auto& [track, cp] : chains_) {
            Chain& c = *cp;
            for (uint32_t i = 0; c.running && i < c.running_spec.size(); ++i)
                if (c.running_spec[i].insert == s.insert) c.running->set_state(i, s.bytes);
            for (uint32_t i = 0; c.pending && i < c.pending_spec.size(); ++i)
                if (c.pending_spec[i].insert == s.insert) c.pending->set_state(i, s.bytes);
        }
    }
    return ops;
}

}  // namespace sonora
