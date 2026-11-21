// SPDX-License-Identifier: GPL-3.0-or-later
// The scan worker: queues and starting children (plugin_scanner.h).
#include "plugin_scanner_worker.h"

namespace sonora {

void PluginScanner::Worker::notice(const std::string& text) {
    std::lock_guard<std::mutex> l(s.exchange_mu_);
    s.out_notices_.push_back(text);
}

std::string PluginScanner::Worker::scratch(const char* what) {
    return cfg.scratch_dir + "/sonora-scan-" + what + "-" + std::to_string(platform::current_process_id()) + "-" +
           std::to_string(std::random_device{}()) + std::to_string(std::random_device{}()) + ".out";
}

// `skip_vst3`: --list --only-given scans every VST3 bundle it is given,
// so an unchanged extra one is left out.
void PluginScanner::Worker::add_bundles(std::vector<std::string>& argv, bool skip_vst3) const {
    for (const std::string& b : cfg.bundles) {
        if (skip_vst3 && b.size() > 5 && b.compare(b.size() - 5, 5, ".vst3") == 0) continue;
        argv.push_back("--bundle");
        argv.push_back(b);
    }
    argv.push_back("--engine-pid");
    argv.push_back(std::to_string(platform::current_process_id()));
}

bool PluginScanner::Worker::spawn(Job& j, std::vector<std::string> argv) {
    platform::ChildProcess::Options o;
    o.stdout_path = j.out_path;
    o.nice = cfg.nice;
    o.idle_io = cfg.idle_io;
    // Finding 1 on #95: a Ctrl+C or a signal to the engine's group is
    // not the probe's to receive.
    o.own_group = true;
    std::string error;
    j.child = platform::ChildProcess::spawn(argv, o, error);
    if (!j.child) {
        std::remove(j.out_path.c_str());
        notice("the plug-in scan could not start " + argv.front() + ": " + error);
        return false;
    }
    j.started_ms = steady_ms();
    const uint32_t n = uint32_t(jobs.size()) + 1;
    if (n > s.peak_children_.load(std::memory_order_relaxed)) s.peak_children_.store(n, std::memory_order_release);
    return true;
}

uint32_t PluginScanner::Worker::catalog_jobs() const {
    uint32_t n = 0;
    for (const auto& j : jobs) n += j->catalog() ? 1 : 0;
    return n;
}

// ---- queues

bool PluginScanner::Worker::in_flight(const Key& k) const {
    for (const auto& j : jobs)
        if (j->kind == Job::Kind::Probe && j->key == k) return true;
    return false;
}

void PluginScanner::Worker::enqueue_catalog(const Key& k, const std::string& bundle) {
    if (probed_this_scan.count(k) || in_flight(k)) return;
    for (const Pending& p : catalog_queue)
        if (p.key == k) return;
    if (std::find(chain_queue.begin(), chain_queue.end(), k) != chain_queue.end()) return;
    // Cached and valid already, from a bundle not being enumerated.
    if (known(k) && !rescan && !settling.count(bundle)) return;
    catalog_queue.push_back({k, bundle});
}

void PluginScanner::Worker::enqueue_chain(const Key& k) {
    for (auto it = unvalidated.begin(); it != unvalidated.end(); ++it) {
        const bool has = std::any_of(it->second.plugins.begin(), it->second.plugins.end(),
                                     [&](const pr::Record& r) { return same_key(r, k); });
        if (has) {
            validate(it->first);
            break;
        }
    }
    if (known(k)) {
        // Answered already: the next publish has it.
        publish_wanted = true;
        urgent = true;
        return;
    }
    chain_asked.insert(k);
    for (auto& j : jobs)
        if (j->kind == Job::Kind::Probe && j->key == k) {
            j->chain = true;  // joins the probe in flight
            return;
        }
    if (std::find(chain_queue.begin(), chain_queue.end(), k) != chain_queue.end()) return;
    // Ahead of the scan: a catalog probe queued for it moves here.
    std::string bundle;
    for (auto it = catalog_queue.begin(); it != catalog_queue.end(); ++it)
        if (it->key == k) {
            bundle = it->bundle;
            catalog_queue.erase(it);
            break;
        }
    if (!bundle.empty()) chain_bundles[k] = bundle;
    chain_queue.push_back(k);
}

// A probe that cannot run is refused, not blocked: nothing of the
// plugin's ran, and the next start may succeed.
void PluginScanner::Worker::refuse(const Key& k, const std::string& why, const std::string& bundle) {
    pr::Record r = blocked(k, why);
    r.outcome = pr::Outcome::Refused;
    // Run-only, so the refusal is not cached and the next start probes
    // again; the marker is set here because store() cannot find the
    // bundle of a record it is not told one for.
    if (r.format == "vst3" && is_bridged(bundle)) r.bridge = "yabridge";
    store(k, std::move(r), std::string());
    settle_one(bundle);
}

void PluginScanner::Worker::start_probe(const Key& k, bool chain, const std::string& bundle) {
    if (const auto b = block_list.plugins.find(k.first); b != block_list.plugins.end()) {
        // Nothing of it runs. Cached under its bundle, so the bundle
        // settles and the plug-in stays listed for the operator to
        // unblock; with none known, for this run.
        pr::Record r = blocked(k, kBlockedByOperator);
        r.name = b->second;
        probed_this_scan.insert(k);
        store(k, std::move(r), bundle);
        settle_one(bundle);
        return;
    }
    if (!disabled.empty()) {
        refuse(k, disabled, bundle);
        return;
    }
    auto j = std::make_unique<Job>();
    j->kind = Job::Kind::Probe;
    j->key = k;
    j->chain = chain;
    j->bundle = bundle;
    j->out_path = scratch("probe");
    j->timeout_ms = cfg.probe_timeout_ms;
    std::vector<std::string> argv = {cfg.host_path, "--probe", k.first, "--channels", std::to_string(k.second)};
    add_bundles(argv);
    if (!spawn(*j, argv)) {
        refuse(k, "its probe could not start", bundle);
        return;
    }
    probed_this_scan.insert(k);
    s.probes_started_.fetch_add(1, std::memory_order_acq_rel);
    if (!chain) s.catalog_probes_.fetch_add(1, std::memory_order_acq_rel);
    jobs.push_back(std::move(j));
}

bool PluginScanner::Worker::start_list(Job::Kind kind) {
    if (recording_now() || stopping) return false;
    auto j = std::make_unique<Job>();
    j->kind = kind;
    j->out_path = scratch("list");
    j->timeout_ms = cfg.list_timeout_ms;
    std::vector<std::string> argv = {cfg.host_path, "--list", "--json"};
    if (kind == Job::Kind::Bundles) {
        argv.push_back("--bundles-only");
    } else if (kind == Job::Kind::ListLv2) {
        argv.insert(argv.end(), {"--format", "lv2"});
    } else {
        // Only the changed VST3 bundles: listing one runs its code.
        argv.insert(argv.end(), {"--format", "vst3", "--only-given"});
        for (const std::string& b : changed_vst3) {
            argv.push_back("--bundle");
            argv.push_back(b);
        }
    }
    add_bundles(argv, kind == Job::Kind::ListVst3);
    if (!spawn(*j, argv)) {
        if (kind == Job::Kind::Bundles) end_scan();
        return false;
    }
    s.lists_started_.fetch_add(1, std::memory_order_acq_rel);
    jobs.push_back(std::move(j));
    return true;
}

}  // namespace sonora
