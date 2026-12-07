// SPDX-License-Identifier: GPL-3.0-or-later
// The scan worker: what a finished child left (probe, bundle walk,
// enumeration) (plugin_scanner.h).
#include "plugin_scanner_worker.h"

namespace sonora {

pr::Record PluginScanner::Worker::blocked(const Key& k, const std::string& why) const {
    pr::Record r;
    r.host = host_line;
    r.uri = k.first;
    r.format = format_of(k.first);
    r.channels = k.second;
    r.outcome = pr::Outcome::Blocked;
    r.reason = why;
    return r;
}

void PluginScanner::Worker::settle_one(const std::string& bundle) {
    const auto it = settling.find(bundle);
    if (it == settling.end()) return;
    if (it->second.second > 0) --it->second.second;
    if (it->second.second == 0) {
        cache.bundles[bundle].fingerprint = it->second.first;
        settling.erase(it);
        dirty = true;
    }
}

// A probe that ended because something asked processes to stop (our
// own shutdown, a Ctrl+C, systemd's stop of the whole cgroup) said
// nothing about the plugin (change C, finding 1 on #95).
bool PluginScanner::Worker::stopped_by_signal(platform::ChildProcess& c) const {
    if (c.exited_normally()) return false;
    const int sig = c.signal_number();
    return sig == SIGINT || sig == SIGTERM || sig == SIGHUP || sig == SIGQUIT;
}

void PluginScanner::Worker::finish_probe(Job& j, bool timed_out) {
    pr::Record r;
    std::string why;
    std::string out;
    std::string unread;
    const bool read = read_file_checked(j.out_path, out, unread);
    std::remove(j.out_path.c_str());
    if (!timed_out && (s.stop_.load(std::memory_order_acquire) || stopped_by_signal(*j.child))) {
        // Never cached: refused for this run only, and its bundle left
        // unsettled, so the next start enumerates and probes it again.
        store(j.key, blocked(j.key, "its probe " + ended(*j.child) + " before it answered"), std::string());
        settling.erase(j.bundle);
        return;
    }
    if (!timed_out && !read) {
        // The engine's failure, not the plugin's: refused for this run
        // with the cause, never cached, so the next start probes it again.
        notice("the plug-in scan could not read " + j.key.first + "'s answer: " + unread);
        store(j.key, blocked(j.key, "its probe's answer could not be read (" + unread + ")"), std::string());
        settling.erase(j.bundle);
        return;
    }
    if (timed_out) {
        const uint64_t t = cfg.probe_timeout_ms;
        r = blocked(j.key, "its probe did not answer within " +
                               (t % 1000 == 0 ? std::to_string(t / 1000) + " s" : std::to_string(t) + " ms"));
    } else {
        const std::vector<std::string> l = lines_of(out);
        if (l.empty() || !pr::decode(l.front(), r, why)) {
            // A crash, or an answer that is not a record: §4's
            // "blocked", with the reason, and never run again at boot.
            r = blocked(j.key, "its probe " + ended(*j.child) + " without an answer" +
                                   (why.empty() || l.empty() ? std::string() : " (" + why + ")"));
        } else if (!same_key(r, j.key)) {
            r = blocked(j.key, "its probe answered for " + r.uri + " at " + std::to_string(r.channels) +
                                   " channels");
        }
    }
    store(j.key, std::move(r), j.bundle);
    settle_one(j.bundle);
}

void PluginScanner::Worker::finish_bundles(Job& j, bool failed) {
    std::string out, unread;
    const bool read = read_file_checked(j.out_path, out, unread);
    std::remove(j.out_path.c_str());
    if (!failed && !read) {
        // The engine's failure: no bundle is taken as gone for an empty
        // list nobody could read, and nothing is cached from it.
        notice("the plug-in scan could not read the list of installed bundles: " + unread);
        end_scan();
        return;
    }
    if (failed) {
        notice("the plug-in scan could not list the installed bundles: " + cfg.host_path + " --list " +
               (j.child->running() ? std::string("did not answer") : ended(*j.child)));
        end_scan();
        return;
    }
    listed.clear();
    bridged.clear();
    for (const std::string& line : lines_of(out)) {
        json::Value v;
        json::Error e;
        if (!json::parse(line, v, e) || !v.is_object()) continue;
        const json::Value* b = v.find("bundle");
        const json::Value* f = v.find("format");
        if (!b || !b->is_string() || !f || !f->is_string() || b->text().empty()) continue;
        listed[b->text()] = f->text();
        // ADR-0017 Y2: only on a bridged line, and only a VST3 is.
        const json::Value* br = v.find("bridge");
        if (br && br->is_string() && !br->text().empty() && f->text() == "vst3") bridged.insert(b->text());
    }
    changed_lv2.clear();
    changed_vst3.clear();
    for (const auto& [path, format] : listed) {
        // A quit mid-walk does not wait for the rest of it.
        if (s.stop_.load(std::memory_order_acquire)) return;
        service();
        const BundleFingerprint fp = fingerprint(path);
        auto it = cache.bundles.find(path);
        // A rescan retries a bundle whose enumeration failed.
        if (it != cache.bundles.end() && it->second.format == format && it->second.fingerprint.matches(fp) &&
            !settling.count(path) && !(rescan && !it->second.failed.empty())) {
            // Unchanged. A rescan runs what it blocked again.
            if (rescan) {
                for (const pr::Record& r : it->second.plugins)
                    if (r.outcome == pr::Outcome::Blocked) enqueue_catalog({r.uri, uint16_t(r.channels)}, path);
            }
            continue;
        }
        // New or changed: what it said before is gone; enumerated again.
        CachedBundle& cb = cache.bundles[path];
        // A chain-start probe that answered before the walk reached this
        // bundle is dropped with the rest; marked probed, its plugin would
        // never be queued again this scan and the bundle never settle.
        for (const pr::Record& r : cb.plugins) {
            const Key k{r.uri, uint16_t(r.channels)};
            if (!in_flight(k)) probed_this_scan.erase(k);
        }
        cb.format = format;
        cb.failed.clear();
        cb.plugins.clear();
        cb.fingerprint = BundleFingerprint{};
        cb.fingerprint.complete = false;
        settling[path] = {fp, 0};
        (format == "vst3" ? changed_vst3 : changed_lv2).insert(path);
        dirty = true;
        publish_wanted = true;
    }
    // Bundles gone from the paths leave the catalog.
    for (auto it = cache.bundles.begin(); it != cache.bundles.end();) {
        if (listed.count(it->first)) {
            ++it;
        } else {
            settling.erase(it->first);
            it = cache.bundles.erase(it);
            dirty = true;
            publish_wanted = true;
        }
    }
    phase = Phase::Enumerate;
}

void PluginScanner::Worker::finish_list(Job& j, bool failed) {
    std::string out, unread;
    const bool read = read_file_checked(j.out_path, out, unread);
    std::remove(j.out_path.c_str());
    const std::set<std::string>& changed = j.kind == Job::Kind::ListLv2 ? changed_lv2 : changed_vst3;
    if (!failed && !read) {
        // Left unsettled, like a listing that failed: the next scan
        // enumerates these bundles again, and nothing is cached.
        for (const std::string& bundle : changed) settling.erase(bundle);
        notice("the plug-in scan could not read the " + std::string(j.kind == Job::Kind::ListLv2 ? "LV2" : "VST3") +
               " bundles' list: " + unread);
        return;
    }
    std::map<std::string, uint32_t> found;
    for (const std::string& line : lines_of(out)) {
        json::Value v;
        json::Error e;
        if (!json::parse(line, v, e) || !v.is_object()) continue;
        const json::Value* b = v.find("bundle");
        if (!b || !b->is_string()) continue;
        const std::string bundle = b->text();
        if (!changed.count(bundle)) continue;
        const json::Value* uri = v.find("uri");
        if (!uri || !uri->is_string()) {
            // A VST3 bundle whose scan crashed or hung: no plugin of it
            // can be named, so the bundle carries the reason, said once.
            const json::Value* reason = v.find("reason");
            CachedBundle& cb = cache.bundles[bundle];
            cb.failed = reason && reason->is_string() ? reason->text() : "it could not be scanned";
            notice("the plug-in bundle " + bundle + " could not be scanned: " + cb.failed);
            continue;
        }
        int64_t in = 0, outs = 0;
        const json::Value* ai = v.find("audio_in");
        const json::Value* ao = v.find("audio_out");
        if (ai) ai->to_int64(in);
        if (ao) ao->to_int64(outs);
        enqueue_catalog({uri->text(), catalog_channels(uint32_t(std::max<int64_t>(0, in)),
                                                       uint32_t(std::max<int64_t>(0, outs)))},
                        bundle);
        ++found[bundle];
    }
    for (const std::string& bundle : changed) {
        if (failed && !found.count(bundle)) {
            // The listing itself failed: left unsettled, enumerated
            // again by the next scan.
            settling.erase(bundle);
            continue;
        }
        auto st = settling.find(bundle);
        if (st == settling.end()) continue;
        st->second.second += found.count(bundle) ? found[bundle] : 0;
        if (st->second.second == 0) settle_one(bundle);
    }
    if (failed)
        notice("the plug-in scan could not enumerate the " +
               std::string(j.kind == Job::Kind::ListLv2 ? "LV2" : "VST3") + " bundles: " + cfg.host_path +
               " --list " + (j.child->running() ? std::string("did not answer") : ended(*j.child)));
}

}  // namespace sonora
