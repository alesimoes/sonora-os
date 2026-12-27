// SPDX-License-Identifier: GPL-3.0-or-later
// The control thread's plugin side (plugin_hosting.h). Never on the audio
// thread: it allocates, starts processes and reads files.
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

namespace {

// ADR-0029 §6: makePath folders live outside the session folder, under the
// user's state directory, per engine run. Runs whose engine is gone (it
// crashed, or was killed) are removed first; a live engine's stay.
std::string make_run_dir(std::string root, std::string& why) {
    namespace fs = std::filesystem;
    if (root.empty()) {
        const char* state = std::getenv("XDG_STATE_HOME");
        const char* home = std::getenv("HOME");
        // XDG: a relative value is ignored.
        if (state && state[0] == '/') root = std::string(state) + "/sonora/plugin-scratch";
        else if (home && home[0] == '/') root = std::string(home) + "/.local/state/sonora/plugin-scratch";
    }
    if (root.empty()) {
        why = "neither XDG_STATE_HOME nor HOME names a folder";
        return {};
    }
    std::error_code ec;
    const fs::path base = fs::absolute(root, ec).lexically_normal();
    if (ec) {
        why = root + " is not a folder";
        return {};
    }
    for (fs::directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        const std::size_t dash = name.find('-');
        if (dash == 0 || dash == std::string::npos ||
            name.find_first_not_of("0123456789") != dash)
            continue;
        std::error_code type;
        if (!fs::is_directory(it->symlink_status(type)) || type) continue;
        if (platform::process_gone(std::strtoll(name.substr(0, dash).c_str(), nullptr, 10))) {
            std::error_code rm;
            fs::remove_all(it->path(), rm);
        }
    }
    // The pid and a count: two hostings of one engine (a backend reactivated)
    // never share a folder.
    static std::atomic<uint64_t> serial{0};
    const fs::path run = base / (std::to_string(platform::current_process_id()) + "-" + std::to_string(++serial));
    ec.clear();
    fs::create_directories(run, ec);
    if (ec) {
        why = run.string() + " could not be made: " + ec.message();
        return {};
    }
    return run.string();
}

}  // namespace

PluginHosting::PluginHosting(Session& session, PluginHostingConfig config, PluginScanner& scanner)
    : session_(session), config_(std::move(config)), scanner_(scanner) {
    plugin_client::ClientConfig cc;
    cc.block_frames = config_.block_frames;
    cc.max_stores = config_.max_stores;
    cc.max_nodes = config_.max_stores;
    cc.max_channels = 2 * config_.max_stores + 8;  // make-before-break doubles a chain briefly
    cc.max_chain_channels = 2;                     // item 4: the session's stereo planes
    client_ = std::make_unique<plugin_client::PluginClient>(cc);
    plugin_client::SupervisorConfig sc;
    sc.host_path = config_.host_path;
    sc.bundles = config_.bundles;
    sc.sample_rate = config_.sample_rate;
    sc.block_frames = config_.block_frames;
    sc.max_frames = std::max(config_.block_frames, config_.max_block_frames);
    sc.ready_timeout_ms = config_.ready_timeout_ms;
    sc.scratch_dir = config_.scratch_dir;
    supervisor_ = std::make_unique<plugin_client::HostSupervisor>(sc, *client_);
    ok_ = supervisor_->ok();
    why_ = supervisor_->why();
    for (uint32_t i = config_.max_stores; i-- > 0;) {
        free_stores_.push_back(i);
        free_nodes_.push_back(i);
    }
    runner_ = std::make_unique<PluginChainRunner>(*client_);
    session_.set_insert_chains(runner_.get());
    std::string why;
    run_dir_ = make_run_dir(config_.plugin_scratch_root, why);
    if (run_dir_.empty() && ok_)
        hold(0, "plug-ins cannot make files of their own this run (their scratch folder: " + why +
                    "); a plug-in that needs one may not work");
    followed_dir_ = session_dir();
}

PluginHosting::~PluginHosting() {
    // The runner leaves the session first; the caller has deactivated the
    // backend or seen a callback since (item 4), so no callback holds it.
    session_.set_insert_chains(nullptr);
    std::vector<SupervisedChain*> all;
    for (auto& [track, c] : chains_) {
        if (c->pending) all.push_back(c->pending.get());
        if (c->running) all.push_back(c->running.get());
    }
    for (Retiring& r : retiring_) all.push_back(r.chain.get());
    for (auto& s : stopping_) all.push_back(s.get());
    // Every stop asked first, then one grace for the whole set (M5 on #80):
    // N hung hosts cost 2 s, not 2 s each. stopped() signals the kill past
    // the grace without waiting; the loop's last half second lets the
    // kills be reaped, so the destructors below find nothing running.
    const uint64_t t0 = steady_ms();
    for (SupervisedChain* s : all) s->request_stop(t0);
    for (;;) {
        bool done = true;
        for (SupervisedChain* s : all) done = s->stopped(steady_ms()) && done;
        if (supervisor_) done = supervisor_->reap(steady_ms()) && done;
        if (done || steady_ms() - t0 >= 2500) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    chains_.clear();
    stopping_.clear();
    retiring_.clear();
    runner_.reset();
    supervisor_.reset();
    client_.reset();
    // Every host is gone: a scratch file a saved state needed was copied
    // into the session at its flush, so nothing here is the session's.
    if (!run_dir_.empty()) {
        std::error_code ec;
        std::filesystem::remove_all(run_dir_, ec);
    }
}

std::string PluginHosting::session_dir() const {
    const std::shared_ptr<const std::string> folder = session_.folder();
    if (!folder || folder->empty()) return {};
    std::error_code ec;
    const std::filesystem::path abs = std::filesystem::absolute(*folder, ec);
    return ec ? std::string() : abs.lexically_normal().string();
}

std::string PluginHosting::scratch_for(model::Id insert, const std::string& who) {
    if (run_dir_.empty()) return {};
    const std::filesystem::path dir =
        std::filesystem::path(run_dir_) / std::to_string(session_serial_) / std::to_string(insert);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec || !std::filesystem::is_directory(std::filesystem::symlink_status(dir, ec))) {
        // It runs without makePath, and the operator is told once.
        if (scratch_failed_.insert(insert).second)
            hold(insert, who + ": its scratch folder " + dir.string() +
                             " could not be made, so it cannot make files of its own");
        return {};
    }
    return dir.string();
}

void PluginHosting::follow_session_dir() {
    const std::string dir = session_dir();
    if (dir == followed_dir_) return;
    followed_dir_ = dir;
    for (auto& [track, c] : chains_) {
        if (c->running) c->running->set_session_dir(dir);
        if (c->pending) c->pending->set_session_dir(dir);
    }
}

uint32_t PluginHosting::take_store() {
    if (free_stores_.empty()) return kNone;
    const uint32_t s = free_stores_.back();
    free_stores_.pop_back();
    return s;
}

uint32_t PluginHosting::take_node() {
    if (free_nodes_.empty()) return kNone;
    const uint32_t n = free_nodes_.back();
    free_nodes_.pop_back();
    return n;
}

void PluginHosting::retire(std::unique_ptr<SupervisedChain> chain, uint32_t store, uint32_t node) {
    if (!chain) {
        if (store != kNone) free_stores_.push_back(store);
        if (node != kNone) free_nodes_.push_back(node);
        return;
    }
    retiring_.push_back(Retiring{std::move(chain), store, node, 0});
}

void PluginHosting::abandon_pending(Chain& c) {
    if (c.pending) {
        // Never bound: no plan names it, so it needs no epoch, only a stop
        // the control thread does not wait for (M5 on #80).
        c.pending->request_stop(steady_ms());
        stopping_.push_back(std::move(c.pending));
    }
    retire(nullptr, c.pstore, c.pnode);
    c.pstore = c.pnode = kNone;
    c.pending_spec.clear();
    c.pending_doc.clear();
    c.pending_seeded.clear();
    c.pending_state_lost.clear();
    c.pending_prepared.clear();
    c.reconfiguring = false;
}

bool PluginHosting::bridging() const {
    for (const auto& [track, c] : chains_)
        if (c->prev_slot != kNone) return true;
    // A tail no plan names yet waits for a build, not for blocks.
    for (const auto& [track, t] : tails_)
        if (t.epoch != 0) return true;
    return false;
}

void PluginHosting::release_tail(model::Id track) {
    if (tails_.erase(track) == 0) return;
    for (Retiring& r : retiring_)
        if (r.tail_of == track) r.tail_of = 0;
}

bool PluginHosting::resolve_tail(model::Id strip, ChainBinding& b) {
    const auto it = tails_.find(strip);
    if (it == tails_.end()) return false;
    b.prev_channel_slot = it->second.slot;
    b.prev_channel_generation = it->second.generation;
    b.node_state = it->second.node;
    b.out_channels = it->second.out_channels;
    it->second.named = true;
    return true;
}

bool PluginHosting::finish_tails(uint64_t now_ms) {
    const PlaybackPlan* playing = session_.plans().current();
    const uint64_t blocks = session_.plans().blocks();
    bool replan = false;
    for (auto it = tails_.begin(); it != tails_.end();) {
        Tail& t = it->second;
        const model::Id track = it->first;
        ++it;
        if (t.epoch == 0 || playing == nullptr || playing->epoch < t.epoch) continue;
        if (t.ms == 0) {
            t.blocks = blocks;
            t.ms = now_ms != 0 ? now_ms : 1;
        } else if (blocks >= t.blocks + 3 || now_ms - t.ms >= 250) {
            // Two blocks play it out; as for a bridge, three asked, or a
            // quarter second of an engine whose backend is stopped.
            release_tail(track);
            replan = true;
        }
    }
    return replan;
}

void PluginHosting::release_prev(Chain& c) {
    c.prev_slot = kNone;
    c.prev_named = false;
    c.prev_blocks = 0;
    c.prev_ms = 0;
    c.prev_warm_frames = 0;
    for (Retiring& r : retiring_)
        if (r.prev_of == c.track) r.prev_of = 0;
}

void PluginHosting::drop_chain(Chain& c, bool play_out) {
    release_prev(c);
    release_tail(c.track);
    const bool tail = play_out && c.running && !c.running->down();
    if (tail) {
        const plugin_client::InsertChainRef old = c.running->node();
        Tail t;
        t.slot = old.channel_slot;
        t.generation = old.channel_generation;
        t.node = old.node_state;
        t.out_channels = uint16_t(old.out_channels);
        tails_[c.track] = t;
    }
    fail_state_requests(c.track, "its chain was removed or rebuilt before it answered");
    editors_gone(c, "its plug-in chain was removed", true);
    abandon_pending(c);
    retire(std::move(c.running), c.store, c.node);
    if (tail) retiring_.back().tail_of = c.track;
    c.store = c.node = kNone;
    c.running_spec.clear();
    c.running_doc.clear();
    c.posted.clear();
    c.retry.clear();
    c.live.clear();
    c.prepared.clear();
    c.gate.reset();
    drop_capture(c);
    c.solo = 0;
    c.solo_posted.clear();
    c.open_touches.clear();
    c.store_epoch = 0;
    c.named = false;
    c.need_post = false;
    c.restart_swapped = false;
    c.restart_retire_epoch = 0;
    c.state_lost.clear();
    c.work_noticed.clear();
    c.unmapped_noticed.clear();
    c.paths_noticed.clear();
    c.lost_noticed = false;
}

bool PluginHosting::kill_host_for_test(model::Id track) {
    const auto it = chains_.find(track);
    if (it == chains_.end() || !it->second->running || !it->second->running->host()) return false;
    it->second->running->host()->signal_kill();
    return true;
}

uint64_t PluginHosting::work_refused(model::Id insert) const {
    const auto it = work_refused_.find(insert);
    return it == work_refused_.end() ? 0 : it->second;
}

uint64_t PluginHosting::param_unmapped(model::Id insert) const {
    const auto it = param_unmapped_.find(insert);
    return it == param_unmapped_.end() ? 0 : it->second;
}

uint64_t PluginHosting::touches_lost(model::Id track) const {
    const auto it = touches_lost_.find(track);
    return it == touches_lost_.end() ? 0 : it->second;
}

std::vector<std::string> PluginHosting::take_notices() {
    std::vector<std::string> out;
    out.swap(notices_);
    return out;
}

void PluginHosting::hold(model::Id insert, std::string text) {
    held_[insert] = std::move(text);
    held_new_.push_back(insert);
}

std::vector<std::string> PluginHosting::take_held_notices() {
    std::vector<std::string> out;
    for (const model::Id insert : held_new_) {
        const auto it = held_.find(insert);
        if (it != held_.end()) out.push_back(it->second);
    }
    held_new_.clear();
    return out;
}

uint32_t PluginHosting::insert_flags(model::Id insert) const {
    uint32_t flags = 0;
    for (const auto& [track, cp] : chains_) {
        const Chain& c = *cp;
        if (c.missing.count(insert)) flags |= api::kInsertMissing;
        const bool member = std::any_of(c.running_spec.begin(), c.running_spec.end(),
                                        [&](const Member& m) { return m.insert == insert; });
        if (member && c.running) {
            if (c.running->restarting()) flags |= api::kInsertRestarting;
            else if (!c.running->down()) flags |= api::kInsertRunning;
        } else if (c.pending && std::any_of(c.pending_spec.begin(), c.pending_spec.end(),
                                            [&](const Member& m) { return m.insert == insert; })) {
            flags |= api::kInsertRestarting;
        }
    }
    if (faults_.count(insert) && !(flags & api::kInsertMissing)) flags |= api::kInsertFaulted;
    return flags;
}

bool PluginHosting::chain_ready(model::Id track) const {
    if (!ok_) return false;
    const auto it = chains_.find(track);
    if (it == chains_.end()) return false;
    const Chain& c = *it->second;
    if (!c.running || c.pending || c.running->starting() || c.running->restarting() ||
        c.running->down()) {
        return false;
    }
    // It plays a setting the document no longer has.
    if (reconfigure_waiting(c, shown_)) return false;
    const plugin_client::InsertChainRef ref = c.running->node();
    if (ref.channel_slot == plugin_client::kNoSlot) return false;
    for (const Member& m : c.running_spec) {
        if (faults_.count(m.insert)) return false;
    }
    return true;
}

bool PluginHosting::render_solo(model::Id track, model::Id insert) {
    const auto it = chains_.find(track);
    if (!ok_ || it == chains_.end()) return false;
    Chain& c = *it->second;
    if (!c.running || c.running->down() || !c.running->host()) return false;
    const auto target = std::find_if(c.running_spec.begin(), c.running_spec.end(),
                                     [&](const Member& m) { return m.insert == insert; });
    // An insert the running host left out (missing, refused) prints nothing.
    if (target == c.running_spec.end()) return false;
    if (c.solo != insert) {
        c.solo = insert;
        post_values(c, shown_);
    }
    flush_retry(c);
    if (c.need_post || !c.retry.empty()) return false;
    plugin_client::HostProcess& h = *c.running->host();
    for (uint32_t i = 0; i < c.running_spec.size(); ++i) {
        if (i >= plugin::kMaxInstances) return false;
        const model::Id id = c.running_spec[i].insert;
        const model::InsertMix* m = shown_.mix.find_insert(id);
        const float want = id != insert || (m != nullptr && m->bypass) ? 1.f : 0.f;
        if (h.header().bypass[i].load(std::memory_order_relaxed) != want) return false;
    }
    return true;
}

void PluginHosting::render_unsolo(model::Id track) {
    const auto it = chains_.find(track);
    if (it == chains_.end() || it->second->solo == 0) return;
    Chain& c = *it->second;
    c.solo = 0;
    // Forced, as for a dropped change: the hosts end where the document
    // says, whatever part of the override reached them.
    post_values(c, shown_, true);
}

uint64_t PluginHosting::chain_misses(model::Id track) const {
    const auto it = chains_.find(track);
    if (it == chains_.end() || !it->second->running) return 0;
    const plugin_client::InsertChainRef ref = it->second->running->node();
    if (ref.channel_slot == plugin_client::kNoSlot) return 0;
    const plugin_client::SlotStatus s = client_->slot_status(ref.channel_slot);
    const plugin_client::NodeStatus n = client_->node_status(ref.node_state);
    return s.misses + s.nonfinite_blocks + n.silent_blocks;
}

void PluginHosting::late_chains_into(std::vector<LateChain>& out) const {
    out.clear();
    if (!ok_) return;
    for (const auto& [strip, c] : chains_) {
        if (!c->running) continue;
        const plugin_client::InsertChainRef ref = c->running->node();
        if (ref.channel_slot == plugin_client::kNoSlot) continue;
        out.push_back({strip, client_->slot_status(ref.channel_slot).misses});
    }
}

uint32_t PluginHosting::loading() const {
    // A chain opened with the session is loading until its host is Ready,
    // its start failed, or nothing of it is left to run. With hosting
    // disabled none will ever start, so none is loading (#83 review item 1).
    if (!ok_) return 0;
    uint32_t n = 0;
    for (const auto& [track, c] : chains_)
        n += c->opened && !c->ever_ready && c->start_failed.empty() && !c->nothing_to_run ? 1 : 0;
    return n;
}

uint32_t PluginHosting::hosts() const {
    uint32_t n = 0;
    const auto count = [](SupervisedChain* s) -> uint32_t {
        if (!s) return 0;
        uint32_t k = 0;
        if (s->host() && s->host()->running()) ++k;
        return k + (s->starting() ? 1u : 0u);
    };
    for (const auto& [track, c] : chains_) n += count(c->running.get()) + count(c->pending.get());
    for (const Retiring& r : retiring_) n += count(r.chain.get());
    for (const auto& s : stopping_) n += count(s.get());
    return n;
}

void PluginHosting::read_telemetry(std::vector<TelemetryRead>& out) {
    for (auto& [track, cp] : chains_) {
        Chain& c = *cp;
        if (!c.running || c.running->down() || !c.running->host()) continue;
        plugin_client::HostProcess& h = *c.running->host();
        if (!h.has_telemetry()) continue;
        for (uint32_t i = 0; i < c.running_spec.size(); ++i) {
            TelemetryRead r;
            if (!h.read_telemetry(i, r.snapshot)) continue;
            r.insert = c.running_spec[i].insert;
            r.plugin = c.running_spec[i].plugin;
            r.block = h.telemetry_block(i);
            out.push_back(std::move(r));
        }
    }
}

const std::vector<std::shared_ptr<const model::TrackEdit>>& PluginHosting::strips(
    const model::Snapshot& doc) const {
    if (strips_of_ == doc.edit) return strips_;
    // Held, so the address is never another state's while it is the key.
    strips_of_ = doc.edit;
    strips_ = doc.edit->tracks;
    for (const model::Bus& b : doc.edit->buses) {
        if (!b.inserts.empty()) strips_.push_back(model::bus_chain_track(b));
    }
    if (!doc.edit->master_inserts.empty()) strips_.push_back(model::master_chain_track(*doc.edit));
    return strips_;
}

}  // namespace sonora
