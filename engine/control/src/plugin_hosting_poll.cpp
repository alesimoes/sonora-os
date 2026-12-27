// SPDX-License-Identifier: GPL-3.0-or-later
//
// PluginHosting: the control loop's turn, and the bindings the plan builder
// asks for.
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

// ---- the loop

PluginHosting::PollResult PluginHosting::poll(uint64_t now_ms, const model::Snapshot& doc, uint64_t oldest_live_epoch) {
    PollResult result;
    result.ops.swap(deferred_ops_);
    // A Save that renamed or moved the folder: a restart from now on names
    // the new one.
    follow_session_dir();
    // Loud once per rise: the rings were refused a lock (ADR-0237).
    if (supervisor_ && supervisor_->region_lock_failures() > memlock_said_) {
        memlock_said_ = supervisor_->region_lock_failures();
        const std::string text = memlock_failure_notice(memlock_said_);
        std::fprintf(stderr, "sonora: %s\n", text.c_str());
        hold(0, text);
    }
    // A probe that finished lets the chains waiting on it start.
    const bool probes_moved = poll_probes();
    start_probes();

    bool reshow = reshow_;
    reshow_ = false;
    for (auto& [track, cp] : chains_) {
        Chain& c = *cp;
        if (c.pending) {
            switch (c.pending->poll(now_ms)) {
                case SupervisedChain::Event::Swapped: {
                    // The new host is Ready: it replaces the old binding in
                    // the next plan; the old one leaves by epoch, after what
                    // it sent and the gestures it leaves open are taken.
                    if (take_messages(c, doc, result.ops)) result.replan = true;
                    close_gestures(c, doc, result.ops);
                    fail_state_requests(c.track, "its chain was rebuilt (an edit) before it answered");
                    editors_gone(c,
                                 c.reconfiguring ? "its plug-in chain was rebuilt to apply a setting; open it again"
                                                 : "its plug-in chain was rebuilt by an edit",
                                 true);
                    // An older one still named is named no more: a node
                    // bridges from the channel it replaces, not from that
                    // one's predecessor.
                    release_prev(c);
                    if (c.running && !c.running->down()) {
                        const plugin_client::InsertChainRef old = c.running->node();
                        c.prev_slot = old.channel_slot;
                        c.prev_generation = old.channel_generation;
                        if (c.reconfiguring)
                            c.prev_warm_frames =
                                reconfigure_settle_frames(config_.sample_rate) + c.pending->latency_frames();
                    }
                    retire(std::move(c.running), c.store, c.node);
                    if (c.prev_slot != kNone) retiring_.back().prev_of = c.track;
                    c.running = std::move(c.pending);
                    c.store = c.pstore;
                    c.node = c.pnode;
                    c.pstore = c.pnode = kNone;
                    c.running_spec = std::move(c.pending_spec);
                    c.pending_spec.clear();
                    c.running_doc = std::move(c.pending_doc);
                    c.pending_doc.clear();
                    c.ever_ready = true;
                    c.start_failed.clear();
                    c.failed_spec.clear();
                    c.restart_swapped = false;
                    c.restart_retire_epoch = 0;
                    // What the store was seeded with, not the document now:
                    // whatever moved while the host started is posted once a
                    // plan has the store (B2 on #80).
                    c.posted = std::move(c.pending_seeded);
                    c.pending_seeded.clear();
                    // A new store, seeded from the document: a standing
                    // override is posted to it with the rest (need_post).
                    c.solo_posted.clear();
                    c.state_lost = std::move(c.pending_state_lost);
                    c.pending_state_lost.clear();
                    c.work_noticed.clear();
                    c.unmapped_noticed.clear();
                    c.paths_noticed.clear();
                    c.lost_noticed = false;
                    note_refused_states(c, doc);
                    c.retry.clear();
                    c.store_epoch = 0;
                    c.named = false;
                    c.need_post = true;
                    reconfigured(c);
                    result.replan = true;
                    break;
                }
                case SupervisedChain::Event::Down: {
                    if (c.reconfiguring) {
                        // The running chain is untouched, so this is no
                        // fault of it: told, and not tried again.
                        reconfigure_failed(c, doc, prepared_values(c.pending_prepared), c.pending->why());
                        abandon_pending(c);
                        break;
                    }
                    if (c.pending->refused() && c.pending->refused_instance() >= 0 &&
                        uint32_t(c.pending->refused_instance()) < c.pending_spec.size()) {
                        // Change C: the refused instance stays out, the rest
                        // starts again.
                        const Member& m = c.pending_spec[uint32_t(c.pending->refused_instance())];
                        c.host_refused[m.insert] = (m.plugin.name.empty() ? m.plugin.id : m.plugin.name) +
                                                   " was refused: " + c.pending->why();
                        reshow = true;
                    } else {
                        c.start_failed = c.pending->why();
                        c.failed_spec = c.pending_spec;
                        result.replan = true;
                    }
                    abandon_pending(c);
                    break;
                }
                default: break;
            }
        }
        if (c.running) {
            bool host_lost = false;
            switch (c.running->poll(now_ms)) {
                case SupervisedChain::Event::Swapped:
                    // A restart is Ready (§5.3): the next plan names the new
                    // slot; the dead one leaves by epoch.
                    c.restart_swapped = true;
                    c.restart_retire_epoch = 0;
                    result.replan = true;
                    break;
                case SupervisedChain::Event::Restarting: host_lost = true; break;
                case SupervisedChain::Event::Down:
                    host_lost = true;
                    result.replan = true;
                    break;
                default: break;
            }
            if (take_messages(c, doc, result.ops)) result.replan = true;
            // The host died mid-gesture: its touches are in the store (kept
            // across the restart, change F), so the document gets them too.
            if (host_lost) {
                close_gestures(c, doc, result.ops);
                // What it answered is in hand; the rest never will be.
                fail_state_requests(c.track, "its plug-in host stopped before it answered");
                // A host killed for a broken contract (an OpenEditor it never
                // answered, kReplyTimeoutMs) says why.
                std::string why = c.running->restarting() ? "its plug-in host stopped and is restarting"
                                                          : "its plug-in host stopped";
                if (c.running->host() && !c.running->host()->protocol_fault().empty())
                    why += " (" + c.running->host()->protocol_fault() + ")";
                editors_gone(c, why, false);
            }
            if (c.need_post) post_values(c, doc);
            flush_retry(c);
            // The swap plan has played its bridge (two blocks; three asked,
            // or a quarter second of an engine whose backend is stopped;
            // a re-created chain's warm-up, and a few late blocks, before it):
            // one more plan, the first without the replaced chain, which
            // then leaves by epoch as any other.
            if (c.prev_slot != kNone && c.store_epoch != 0) {
                const PlaybackPlan* playing = session_.plans().current();
                if (playing != nullptr && playing->epoch >= c.store_epoch) {
                    const uint64_t blocks = session_.plans().blocks();
                    const uint64_t warm = c.prev_warm_frames;
                    const uint64_t warm_blocks = warm == 0 ? 0 : warm / std::max(config_.block_frames, 1u) + 9;
                    const uint64_t warm_ms = warm * 1000 / std::max(config_.sample_rate, 1u);
                    if (c.prev_ms == 0) {
                        c.prev_blocks = blocks;
                        c.prev_ms = now_ms != 0 ? now_ms : 1;
                    } else if (blocks >= c.prev_blocks + 3 + warm_blocks || now_ms - c.prev_ms >= 250 + warm_ms) {
                        release_prev(c);
                        result.replan = true;
                    }
                }
            }
            if (c.restart_swapped && c.restart_retire_epoch != 0 && oldest_live_epoch >= c.restart_retire_epoch) {
                c.running->retired();
                c.restart_swapped = false;
                c.restart_retire_epoch = 0;
            }
        }
        follow_reconfigure(c, doc, now_ms);
    }

    follow_state_requests(now_ms);

    // A change the audio thread dropped: posted for a plan it replaced
    // before the change was drained (the plan moved between the post and
    // the next callback, or a plan built was cancelled), or for a store no
    // runnable node of its plan names. The running chains' document values,
    // every one and the bypass included, posted again under the playing
    // plan, at most every 100 ms. Held changes for a plan not yet adopted
    // are not drops, so this does not fire while a plan waits for residency.
    // It cannot churn on its own: a re-post is dropped only if yet another
    // plan replaces the playing one before the next callback, so it repeats
    // only while plans keep being published, at 10 Hz at most.
    const uint64_t dropped = session_.plugin_params_dropped();
    if (dropped != dropped_seen_ && now_ms - last_repost_ms_ >= 100) {
        dropped_seen_ = dropped;
        last_repost_ms_ = now_ms;
        for (auto& [track, cp] : chains_) post_values(*cp, doc, true);
    }

    if (finish_tails(now_ms)) result.replan = true;

    // Retiring by epoch (item 2).
    for (auto it = retiring_.begin(); it != retiring_.end();) {
        Retiring& r = *it;
        if (r.first_epoch_without == 0 || oldest_live_epoch < r.first_epoch_without) {
            // Its hosts are still in watch(), Readable and, while frames
            // wait, Writable: one left unserviced would end every sleep of
            // the control thread at once (the #198 review's spin; ADR-0213).
            r.chain->poll_parked(now_ms);
            ++it;
            continue;
        }
        r.chain->request_stop(now_ms);
        if (!r.chain->stopped(now_ms)) {
            ++it;
            continue;
        }
        r.chain.reset();
        if (r.store != kNone) free_stores_.push_back(r.store);
        if (r.node != kNone) free_nodes_.push_back(r.node);
        it = retiring_.erase(it);
    }
    // Starts let go: reaped once they have exited, never waited for.
    for (auto it = stopping_.begin(); it != stopping_.end();)
        it = (*it)->stopped(now_ms) ? stopping_.erase(it) : std::next(it);
    // Hosts of a chain destroyed without being asked first; none on the
    // paths above, which ask, but reaped here rather than at teardown.
    if (supervisor_) supervisor_->reap(now_ms);

    if (reshow || probes_moved) show(doc, false);
    else recompute_faults(doc);
    // Gestures show() closed belong to this turn's operations.
    result.ops.insert(result.ops.end(), std::make_move_iterator(deferred_ops_.begin()),
                      std::make_move_iterator(deferred_ops_.end()));
    deferred_ops_.clear();
    return result;
}

void PluginHosting::resolve(const model::TrackEdit& track, uint32_t, ChainBinding& b) {
    const auto it = chains_.find(track.id);
    if (!ok_) {
        // §5.5: hosting disabled plays every chain silent, faulted.
        b.channel_slot = kSilentChannelSlot;
        b.latency_frames = 0;
        return;
    }
    if (it == chains_.end()) return;  // unbound
    Chain& c = *it->second;
    if (c.running && !c.running->down()) {
        // Running, or restarting on the dead binding (change A).
        const plugin_client::InsertChainRef r = c.running->node();
        b.channel_slot = r.channel_slot;
        b.channel_generation = r.channel_generation;
        b.param_store = r.param_store;
        b.node_state = r.node_state;
        b.latency_frames = c.running->latency_frames();
        b.out_channels = uint16_t(r.out_channels);
        c.named = true;
        if (c.prev_slot != kNone) {
            b.prev_channel_slot = c.prev_slot;
            b.prev_channel_generation = c.prev_generation;
            c.prev_named = true;
        }
        return;
    }
    if (c.running) {
        // Down: silent at its last checked latency (change A).
        b.channel_slot = kSilentChannelSlot;
        b.node_state = c.node;
        b.latency_frames = c.running->latency_frames();
        b.out_channels = uint16_t(c.running->node().out_channels);
        return;
    }
    if (c.opened && !c.ever_ready && !c.nothing_to_run) {
        // Starting with the session (its probes or its host), or its start
        // failed: silent, nothing known yet (item 1).
        b.channel_slot = kSilentChannelSlot;
        b.latency_frames = 0;
        return;
    }
    if (!c.start_failed.empty()) {
        b.channel_slot = kSilentChannelSlot;
        b.latency_frames = 0;
    }
    // New on the track, or nothing left of it: unbound, dry and aligned.
}

bool PluginHosting::resolve_lane(const model::TrackEdit& track, model::Id insert, const std::string& key,
                                 LaneTarget& target) const {
    if (!ok_) return false;
    const auto it = chains_.find(track.id);
    if (it == chains_.end()) return false;
    const Chain& c = *it->second;
    // What resolve() binds a store for; a down chain plays silent, with no
    // store a change could reach.
    if (!c.running || c.running->down() || !c.running->host()) return false;
    const pc::Loaded& l = c.running->host()->loaded();
    for (uint32_t i = 0; i < c.running_spec.size() && i < l.instances.size(); ++i) {
        if (c.running_spec[i].insert != insert) continue;
        const auto& keys = l.instances[i].params;
        const auto d = std::find_if(keys.begin(), keys.end(), [&](const pc::ParamDesc& p) { return p.key == key; });
        if (d == keys.end()) return false;
        target.instance = i;
        target.param = uint32_t(d - keys.begin());
        target.min = d->min;
        target.max = d->max;
        target.stepped = d->stepped;
        return true;
    }
    return false;
}

void PluginHosting::built(uint64_t epoch) {
    last_built_epoch_ = epoch;
    for (Retiring& r : retiring_) {
        if (r.first_epoch_without != 0) continue;
        // Named in this plan as a previous binding: not built without it.
        const auto owner = r.prev_of != 0 ? chains_.find(r.prev_of) : chains_.end();
        if (owner != chains_.end() && owner->second->prev_named) continue;
        const auto tail = r.tail_of != 0 ? tails_.find(r.tail_of) : tails_.end();
        if (tail != tails_.end() && tail->second.named) continue;
        r.first_epoch_without = epoch;
    }
    // A tail no build named (its strip is gone, or bound again) is over.
    for (auto it = tails_.begin(); it != tails_.end();) {
        Tail& t = it->second;
        const model::Id track = it->first;
        ++it;
        if (!t.named) {
            release_tail(track);
            continue;
        }
        t.named = false;
        if (t.epoch == 0) t.epoch = epoch;
    }
    for (auto& [track, c] : chains_) {
        c->prev_named = false;
        if (c->restart_swapped && c->restart_retire_epoch == 0) c->restart_retire_epoch = epoch;
        // The first plan with the running store: changes for it are tagged
        // from here on (post_epoch).
        if (c->named && c->store_epoch == 0) c->store_epoch = epoch;
        c->named = false;
    }
}

void PluginHosting::watch(std::vector<platform::WaitSet::Watch>& out) const {
    out.clear();
    if (!supervisor_) return;
    std::vector<plugin_client::HostWatch> hosts;
    supervisor_->watch(hosts);
    for (const plugin_client::HostWatch& h : hosts)
        out.push_back({h.handle, h.writable ? platform::WaitSet::When::Writable : platform::WaitSet::When::Readable});
}

}  // namespace sonora
