// SPDX-License-Identifier: GPL-3.0-or-later
// The plugin scan worker's loop and the control thread's side
// (plugin_scanner.h). Its own thread: it starts and reaps children, reads
// and writes the cache and walks bundles. Nothing here runs on the control
// thread but the few calls the header names, and nothing on the audio
// thread. The rest of the worker is in plugin_scanner_*.cpp.
#include "plugin_scanner_worker.h"

namespace sonora {

static_assert(api::is_blocked_refusal(kBlockedByOperator), "the operator's block is worded with the contract's prefix");

static_assert(uint32_t(pr::kParamAutomatable) == api::kParamAutomatable && uint32_t(pr::kParamToggle) == api::kParamToggle &&
                  uint32_t(pr::kParamEnum) == api::kParamEnum &&
                  uint32_t(pr::kParamLogarithmic) == api::kParamLogarithmic &&
                  uint32_t(pr::kParamPastCap) == api::kParamPastCap && pr::kKnownParamFlags == api::kKnownParamFlags,
              "the probe record and the catalog spell parameter flags alike");

// ---- the loop

// `chain_only`: between the bundles of a walk, only chain-start probes.
void PluginScanner::Worker::reap(bool chain_only) {
    // Once stopping, what ends is shutdown()'s, never a result.
    if (s.stop_.load(std::memory_order_acquire)) return;
    const uint64_t now = steady_ms();
    // The finished ones leave `jobs` first: handling one may walk
    // bundles and serve chain starts (service()), which reaps and starts
    // jobs of its own.
    std::vector<std::pair<std::unique_ptr<Job>, bool>> done;
    for (auto it = jobs.begin(); it != jobs.end();) {
        Job& j = **it;
        const bool running = (chain_only && j.catalog()) ? true : j.child->running();
        const bool timed_out = running && !(chain_only && j.catalog()) && now - j.started_ms >= j.timeout_ms;
        if (running && !timed_out) {
            ++it;
            continue;
        }
        if (timed_out) {
            j.child->kill();
            j.child->wait(-1);
        }
        done.emplace_back(std::move(*it), timed_out);
        it = jobs.erase(it);
    }
    for (auto& [jp, timed_out] : done) {
        Job& j = *jp;
        switch (j.kind) {
            case Job::Kind::Probe: finish_probe(j, timed_out); break;
            case Job::Kind::Bundles:
                finish_bundles(j, timed_out || !j.child->exited_normally() || j.child->exit_code() != 0);
                break;
            case Job::Kind::ListLv2:
            case Job::Kind::ListVst3:
                finish_list(j, timed_out || !j.child->exited_normally() || j.child->exit_code() != 0);
                break;
            case Job::Kind::WinePrefix: finish_wine(j, timed_out); break;
        }
    }
}

void PluginScanner::Worker::end_scan() {
    phase = Phase::Idle;
    rescan = false;
    catalog_queue.clear();
    probed_this_scan.clear();
    scanned_once = true;
    rebuild_api();
    save(true);
}

void PluginScanner::Worker::advance() {
    const bool list_running = std::any_of(jobs.begin(), jobs.end(), [](const auto& j) {
        return j->kind != Job::Kind::Probe;
    });
    // Change D: nothing of the catalog scan starts during a take. Read
    // here and again before every spawn (recording_now()).
    const bool may_start = !recording_now() && !stopping;
    switch (phase) {
        case Phase::Idle:
            if (scan_wanted && may_start) {
                if (!disabled.empty()) {
                    scan_wanted = false;
                    end_scan();
                    break;
                }
                if (rescan) run_only.clear();
                probed_this_scan.clear();
                wine_checked = false;
                wine_failed.clear();
                if (start_list(Job::Kind::Bundles)) {
                    scan_wanted = false;
                    phase = Phase::Bundles;
                }
            }
            break;
        case Phase::Bundles: break;  // finish_bundles moves it on
        case Phase::Enumerate:
            if (list_running) break;
            if (!may_start) break;
            // ADR-0017 Y4: the prefix before anything bridged runs. Its
            // job is not a probe, so list_running holds the phase.
            if (!wine_checked) {
                wine_checked = true;
                if (prepare_wine()) break;
            }
            if (!changed_lv2.empty() && !listed_lv2 && catalog_slot())
                listed_lv2 = start_list(Job::Kind::ListLv2);
            if (!changed_vst3.empty() && !listed_vst3 && catalog_slot())
                listed_vst3 = start_list(Job::Kind::ListVst3);
            if ((changed_lv2.empty() || listed_lv2) && (changed_vst3.empty() || listed_vst3) &&
                !std::any_of(jobs.begin(), jobs.end(), [](const auto& j) { return j->kind != Job::Kind::Probe; })) {
                phase = Phase::Probing;
                listed_lv2 = listed_vst3 = false;
            }
            break;
        case Phase::Probing: {
            while (!recording_now() && !stopping && !catalog_queue.empty() && catalog_slot()) {
                const Pending p = catalog_queue.front();
                catalog_queue.pop_front();
                // A rescan's blocked Windows plug-in, with no prefix to
                // run in: kept as it was cached.
                if (!wine_failed.empty() && is_bridged(p.bundle)) continue;
                start_probe(p.key, false, p.bundle);
            }
            const bool catalog_running =
                std::any_of(jobs.begin(), jobs.end(), [](const auto& j) { return j->catalog(); });
            if (catalog_queue.empty() && !catalog_running) {
                // Bundles whose plugins all answered are settled; any
                // left (a probe that never ran) are scanned next time.
                end_scan();
            }
            break;
        }
    }
    start_chain_probes();
    s.idle_.store(phase == Phase::Idle && !scan_wanted && jobs.empty() && chain_queue.empty() && ready,
                  std::memory_order_release);
}

// Chain-start probes: any free slot, the reserved one included.
// One of a Windows plug-in waits while its prefix is being created, and
// is refused for this run if it could not be (ADR-0017 Y4).
void PluginScanner::Worker::start_chain_probes() {
    const bool preparing = wine_preparing();
    for (auto it = chain_queue.begin(); it != chain_queue.end() && jobs.size() < s.slots_ && !stopping;) {
        const Key k = *it;
        std::string bundle;
        const auto b = chain_bundles.find(k);
        if (b != chain_bundles.end()) bundle = b->second;
        const bool windows = is_bridged(bundle);
        if (windows && preparing) {
            ++it;
            continue;
        }
        it = chain_queue.erase(it);
        if (b != chain_bundles.end()) chain_bundles.erase(b);
        if (windows && !wine_failed.empty()) refuse(k, "it runs under Wine, and " + wine_failed, bundle);
        else start_probe(k, true, bundle);
    }
}

void PluginScanner::Worker::take_inbox() {
    std::vector<Key> probes, forgets;
    bool want_rescan = false;
    std::vector<std::shared_ptr<const Catalog>> retired;
    std::vector<BlockChange> blocks;
    {
        std::lock_guard<std::mutex> l(s.exchange_mu_);
        retired.swap(s.retired_);
        probes.swap(s.in_probes_);
        forgets.swap(s.in_forgets_);
        blocks.swap(s.in_blocks_);
        want_rescan = s.in_rescan_;
        s.in_rescan_ = false;
    }
    if (want_rescan) {
        if (phase == Phase::Idle) {
            scan_wanted = true;
            rescan = true;
        } else if (!rescan) {
            // Joins the scan running: what it blocked is probed again
            // before it ends.
            rescan = true;
            run_only.clear();
            for (const auto& [path, b] : cache.bundles)
                for (const pr::Record& r : b.plugins)
                    if (r.outcome == pr::Outcome::Blocked && listed.count(path))
                        enqueue_catalog({r.uri, uint16_t(r.channels)}, path);
        }
    }
    // Before the probes asked with them, which then see the list.
    if (!blocks.empty()) apply_blocks(blocks);
    for (const Key& k : forgets) forget(k);
    for (const Key& k : probes) enqueue_chain(k);
}

// The operator's retry: the record is gone, so the chain's next ask
// probes it (the new answer goes back under the bundle that had it).
void PluginScanner::Worker::forget(const Key& k) {
    if (block_list.has(k.first)) return;  // the operator's to lift, not a retry's
    std::string bundle;
    if (!forget_probe_record(cache, run_only, k.first, k.second, bundle)) return;
    if (!bundle.empty()) chain_bundles[k] = bundle;
    probed_this_scan.erase(k);
    dirty = true;
    publish_wanted = true;
    urgent = true;
}

void PluginScanner::Worker::shutdown() {
    stopping = true;
    // Killed and reaped before the thread ends (change C); none of
    // these is cached, blocked or otherwise: we ended it.
    for (auto& j : jobs) j->child->kill();
    for (auto& j : jobs) {
        j->child->wait(-1);
        std::remove(j->out_path.c_str());
    }
    jobs.clear();
    save(true);
}

void PluginScanner::Worker::run() {
    std::string why;
    // The walk, the cache and every child at nice 10 and the idle I/O
    // class (changes A, D); children inherit it from birth.
    if (!platform::lower_current_thread(cfg.nice, cfg.idle_io, why))
        notice("the plug-in scan runs at normal priority: " + why);
    check_version();
    if (!disabled.empty()) notice(disabled);
    load_block_list();
    load();
    // The list may have been mended or deleted since the cache was
    // written.
    release_unblocked();
    ready = true;
    rebuild_api();
    publish();
    scan_wanted = cfg.scan_at_start;
    while (!s.stop_.load(std::memory_order_acquire)) {
        take_inbox();
        reap();
        advance();
        if (publish_wanted && (urgent || steady_ms() - published_ms >= kPublishEveryMs)) publish();
        if (phase == Phase::Idle) save(false);
        std::unique_lock<std::mutex> l(s.sleep_mu_);
        s.sleep_cv_.wait_for(l, kTurn, [&] { return s.stop_.load(std::memory_order_acquire); });
    }
    shutdown();
}

// ---- the control thread's side

PluginScanner::PluginScanner(PluginScannerConfig config) : config_(std::move(config)) {
    slots_ = config_.max_probes != 0 ? config_.max_probes : std::thread::hardware_concurrency() / 2;
    slots_ = std::max(2u, slots_);
    catalog_ = std::make_shared<Catalog>();
    thread_ = std::thread([this] { run(); });
}

PluginScanner::~PluginScanner() {
    stop_.store(true, std::memory_order_release);
    sleep_cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void PluginScanner::run() {
    Worker w(*this);
    w.run();
}

bool PluginScanner::exchange(bool recording) {
    const bool was = recording_.exchange(recording, std::memory_order_acq_rel);
    std::unique_lock<std::mutex> l(exchange_mu_, std::try_to_lock);
    if (!l.owns_lock()) {
        if (was != recording) sleep_cv_.notify_one();
        return false;
    }
    const bool wake = !want_probes_.empty() || !want_forgets_.empty() || want_rescan_ || !want_blocks_.empty() || recording != was;
    in_probes_.insert(in_probes_.end(), want_probes_.begin(), want_probes_.end());
    want_probes_.clear();
    in_forgets_.insert(in_forgets_.end(), want_forgets_.begin(), want_forgets_.end());
    want_forgets_.clear();
    in_blocks_.insert(in_blocks_.end(), want_blocks_.begin(), want_blocks_.end());
    want_blocks_.clear();
    in_rescan_ = in_rescan_ || want_rescan_;
    want_rescan_ = false;
    if (out_catalog_) {
        // Handed to the worker to free: the last reference to a large
        // catalog must not be dropped on the control thread.
        retired_.push_back(std::move(catalog_));
        catalog_ = std::move(out_catalog_);
    }
    notices_.insert(notices_.end(), out_notices_.begin(), out_notices_.end());
    out_notices_.clear();
    l.unlock();
    // Answered keys may be asked again (a rescan dropped them, say).
    for (auto it = asked_.begin(); it != asked_.end();)
        it = catalog_->find(it->first, it->second) ? asked_.erase(it) : std::next(it);
    if (wake) sleep_cv_.notify_one();
    return true;
}

void PluginScanner::probe(const std::string& host_id, uint16_t channels) {
    const Key k{host_id, channels};
    if (catalog_->find(host_id, channels) || !asked_.insert(k).second) return;
    want_probes_.push_back(k);
}

void PluginScanner::forget(const std::string& host_id, uint16_t channels) {
    const Key k{host_id, channels};
    asked_.erase(k);
    want_forgets_.push_back(k);
}

void PluginScanner::rescan() { want_rescan_ = true; }

void PluginScanner::set_blocked(const std::string& host_id, const std::string& name, bool blocked) {
    want_blocks_.push_back({host_id, name, blocked});
}

void PluginScanner::inject_catalog_for_test(std::shared_ptr<const Catalog> c) {
    std::shared_ptr<const Catalog> untaken;
    {
        std::lock_guard<std::mutex> l(exchange_mu_);
        untaken = std::move(out_catalog_);
        out_catalog_ = std::move(c);
    }
}

std::vector<std::string> PluginScanner::take_notices() {
    std::vector<std::string> out;
    out.swap(notices_);
    return out;
}

}  // namespace sonora
