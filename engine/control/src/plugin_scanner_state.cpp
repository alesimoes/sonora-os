// SPDX-License-Identifier: GPL-3.0-or-later
// The scan worker: start-up and what it keeps (version check, block list,
// cache load and save, fingerprints) (plugin_scanner.h).
#include "plugin_scanner_worker.h"

namespace sonora {

// ---- start-up

void PluginScanner::Worker::check_version() {
    const std::string out = scratch("version");
    platform::ChildProcess::Options o;
    o.stdout_path = out;
    o.own_group = true;
    std::string error;
    auto child = platform::ChildProcess::spawn({cfg.host_path, "--version"}, o, error);
    if (!child) {
        disabled = "the plug-in scan is disabled: " + error;
        return;
    }
    if (!child->wait(int(kVersionTimeoutMs))) {
        child->kill();
        child->wait(-1);
        std::remove(out.c_str());
        disabled = "the plug-in scan is disabled: " + cfg.host_path + " --version did not answer";
        return;
    }
    std::string answer, unread;
    if (!read_file_checked(out, answer, unread)) {
        std::remove(out.c_str());
        disabled = "the plug-in scan is disabled: " + cfg.host_path + " --version's answer could not be read (" +
                   unread + ")";
        return;
    }
    const std::vector<std::string> l = lines_of(answer);
    std::remove(out.c_str());
    host_line = l.empty() ? std::string() : l.front();
    uint32_t v = 0;
    if (!pr::parse_probe_version(host_line, v)) {
        disabled = "the plug-in scan is disabled: " + cfg.host_path + " names no probe record version (" +
                   host_line + "); this engine reads version " + std::to_string(pr::kProbeRecordVersion);
    } else if (v != pr::kProbeRecordVersion) {
        disabled = "the plug-in scan is disabled: " + cfg.host_path + " writes probe record " +
                   std::to_string(v) + "; this engine reads version " + std::to_string(pr::kProbeRecordVersion);
    }
}

// Before the cache, so no plug-in on it is ever probed at start.
void PluginScanner::Worker::load_block_list() {
    if (cfg.block_list_path.empty()) return;
    std::string why;
    if (load_plugin_block_list(cfg.block_list_path, block_list, why) != BlockListLoad::Unreadable) return;
    // A setting, not regenerable: kept for the operator to mend, never
    // written over by the next block.
    const std::string aside = cfg.block_list_path + ".unreadable";
    std::error_code ec;
    std::filesystem::rename(cfg.block_list_path, aside, ec);
    if (ec) {
        block_list_writable = false;
        notice(why + "; no plug-in is blocked, and what is blocked now is kept for this run only");
    } else {
        notice(why + "; it is kept as " + aside + ", and no plug-in is blocked");
    }
}

void PluginScanner::Worker::save_block_list() {
    if (cfg.block_list_path.empty()) {
        if (!said_no_block_path)
            notice("the plug-in block list cannot be saved: neither XDG_CONFIG_HOME nor HOME names a folder, so it "
                   "holds for this run only");
        said_no_block_path = true;
        return;
    }
    std::string why;
    if (!block_list_writable)
        notice("the plug-in block list is kept for this run only: " + cfg.block_list_path + " is unreadable");
    else if (!save_plugin_block_list(cfg.block_list_path, block_list, why))
        notice("the plug-in block list could not be written, and holds for this run only: " + why);
}

// The record as clients and chain starts see it: refused while the
// operator blocks the plug-in, its probe kept for when they unblock it.
pr::Record PluginScanner::Worker::shown(const pr::Record& r) const {
    const auto it = block_list.plugins.find(r.uri);
    if (it == block_list.plugins.end() || r.outcome == pr::Outcome::NotInstalled) return r;
    pr::Record b = r;
    b.outcome = pr::Outcome::Blocked;
    b.reason = kBlockedByOperator;
    if (b.name.empty()) b.name = it->second;
    return b;
}

// Stand-ins for plug-ins no longer blocked go, and each is probed when
// the scan may (change D): queued, with a scan wanted if none runs.
void PluginScanner::Worker::release_unblocked() {
    bool queued = false;
    for (auto& [path, b] : cache.bundles) {
        for (auto it = b.plugins.begin(); it != b.plugins.end();) {
            if (!stand_in(*it) || block_list.has(it->uri)) {
                ++it;
                continue;
            }
            const Key k{it->uri, uint16_t(it->channels)};
            it = b.plugins.erase(it);
            dirty = true;
            probed_this_scan.erase(k);
            enqueue_catalog(k, path);
            queued = true;
        }
    }
    // A chain start asks again, and is probed then.
    for (auto it = run_only.begin(); it != run_only.end();)
        it = stand_in(it->second) && !block_list.has(it->first.first) ? run_only.erase(it) : std::next(it);
    if (queued && phase == Phase::Idle) scan_wanted = true;
    publish_wanted = true;
}

void PluginScanner::Worker::apply_blocks(const std::vector<BlockChange>& changes) {
    bool changed = false;
    for (const BlockChange& c : changes) {
        if (c.blocked) {
            if (block_list.plugins.size() >= kMaxBlockedPlugins && !block_list.has(c.id)) {
                notice("the plug-in block list is full (" + std::to_string(kMaxBlockedPlugins) + "): " + c.name +
                       " is not blocked");
                continue;
            }
            changed = block_list.plugins.emplace(c.id, c.name).second || changed;
        } else {
            changed = block_list.plugins.erase(c.id) > 0 || changed;
        }
    }
    if (!changed) return;
    save_block_list();
    release_unblocked();
    rebuild_api();
}

void PluginScanner::Worker::load() {
    cache.host = host_line;
    cache.build = cfg.build_id;
    if (cfg.cache_path.empty()) return;
    std::string why;
    switch (load_plugin_cache(cfg.cache_path, host_line, cfg.build_id, cache, why)) {
        case CacheLoad::Loaded: break;
        case CacheLoad::Missing: break;
        case CacheLoad::Discarded:
            // Said once; the scan that follows is a full one.
            notice(why + "; it is discarded and every plug-in is scanned again");
            dirty = true;
            break;
    }
    // Entries an older engine cached for answers it could not read.
    if (const std::size_t n = drop_unreadable_answers(cache)) {
        notice(std::to_string(n) + (n == 1 ? " plug-in was" : " plug-ins were") +
               " cached as refused only because the engine could not read the probe's answer; " +
               (n == 1 ? "it is" : "they are") + " probed again");
        dirty = true;
    }
    if (const std::size_t n = drop_uncategorised_lv2(cache)) {
        notice(std::to_string(n) + " LV2 plug-in" + (n == 1 ? " was" : "s were") +
               " cached without categories by a scan that could not see the LV2 specification; " +
               (n == 1 ? "it is" : "they are") + " probed again");
        dirty = true;
    }
    // A cached bundle whose files changed since is dropped, so no chain
    // starts from what it used to be (the scan probes it). One bundle
    // at a time, with chain-start requests served between them (finding
    // 5 on #95): a chain asking for a plugin of a bundle not yet checked
    // has that bundle checked at once.
    unvalidated.swap(cache.bundles);
    while (!unvalidated.empty() && !s.stop_.load(std::memory_order_acquire)) {
        validate(unvalidated.begin()->first);
        service();
    }
    unvalidated.clear();
}

void PluginScanner::Worker::validate(const std::string& path) {
    const auto it = unvalidated.find(path);
    if (it == unvalidated.end()) return;
    if (it->second.fingerprint.matches(fingerprint(path))) cache.bundles.insert(*it);
    else dirty = true;
    unvalidated.erase(it);
}

BundleFingerprint PluginScanner::Worker::fingerprint(const std::string& path) const {
    s.fingerprints_.fetch_add(1, std::memory_order_acq_rel);
    if (cfg.fingerprint_delay_ms_for_test)
        std::this_thread::sleep_for(std::chrono::milliseconds(cfg.fingerprint_delay_ms_for_test));
    return fingerprint_bundle(path);
}

// Between the bundles of a walk (finding 5 on #95, change E): chain-start
// requests taken, chain probes reaped and started, their answers
// published. Nothing of the catalog scan moves here.
void PluginScanner::Worker::service() {
    std::vector<Key> probes;
    {
        std::lock_guard<std::mutex> l(s.exchange_mu_);
        probes.swap(s.in_probes_);
    }
    for (const Key& k : probes) enqueue_chain(k);
    reap(true);
    start_chain_probes();
    if (publish_wanted && urgent) publish();
}

void PluginScanner::Worker::save(bool now) {
    if (!dirty || cfg.cache_path.empty()) return;
    const uint64_t t = steady_ms();
    if (!now && t - saved_ms < kSaveEveryMs) return;
    saved_ms = t;
    // A bundle still settling keeps its incomplete fingerprint on
    // disk: enumerated again at the next start.
    std::string why;
    if (save_plugin_cache(cfg.cache_path, cache, why)) dirty = false;
    else notice("the plug-in catalog cache could not be written: " + why);
}

}  // namespace sonora
