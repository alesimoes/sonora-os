// SPDX-License-Identifier: GPL-3.0-or-later
// The scan worker's own state and helpers, shared by the plugin_scanner*.cpp
// files (one domain each). Internal: nothing outside the scanner includes it.
#pragma once

#include "sonora/plugin_scanner.h"

#include <algorithm>
#include <chrono>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <tuple>

#include "sonora/api/plugin_refusal.h"
#include "sonora/api/wire.h"
#include "sonora/json/json.h"
#include "sonora/platform/process.h"
#include "sonora/plugin/protocol.h"
#include "sonora/plugin_block_list.h"
#include "sonora/plugin_catalog_cache.h"
#include "sonora/plugin_scan_files.h"

namespace sonora {

namespace pr = plugin::probe;
using Key = PluginScanner::Key;

namespace scan_detail {

inline uint64_t steady_ms() {
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count());
}

constexpr uint64_t kVersionTimeoutMs = 5000;
constexpr uint64_t kSaveEveryMs = 30000;
constexpr auto kTurn = std::chrono::milliseconds(20);
// A catalog is a copy of every record: during a cold scan it is published
// at most this often, unless a chain start waits on it.
constexpr uint64_t kPublishEveryMs = 250;

inline std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

inline std::vector<std::string> lines_of(const std::string& text) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        if (end > start) out.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return out;
}

inline std::string format_of(const std::string& host_id) { return host_id.rfind("vst3:", 0) == 0 ? "vst3" : "lv2"; }

inline bool same_key(const pr::Record& r, const Key& k) { return r.uri == k.first && r.channels == k.second; }

// What the scan caches in place of a probe for a plug-in the operator has
// blocked: nothing of it ran, so it says nothing about the plug-in.
inline bool stand_in(const pr::Record& r) {
    return r.outcome == pr::Outcome::Blocked &&
           (r.reason == kBlockedByOperator || r.reason == kBlockedByOperatorLegacy);
}

inline std::string ended(platform::ChildProcess& c) {
    return c.exited_normally() ? "exited with code " + std::to_string(c.exit_code())
                               : "was killed by signal " + std::to_string(c.signal_number());
}

}  // namespace scan_detail
using namespace scan_detail;

// ---- the worker's own state

struct PluginScanner::Job {
    enum class Kind { Bundles, ListLv2, ListVst3, Probe, WinePrefix };
    Kind kind = Kind::Probe;
    Key key;
    bool chain = false;      // a chain-start probe, or joined by one
    std::string bundle;      // where the enumeration found it
    std::vector<std::string> given;  // ListVst3: the bundles asked about
    std::unique_ptr<platform::ChildProcess> child;
    std::string out_path;
    uint64_t started_ms = 0;
    uint64_t timeout_ms = 0;
    bool wine_waiting = false;   // WinePrefix: the wineserver -w step, after wineboot
    uint64_t wine_began_ms = 0;  // WinePrefix: when wineboot started, for the one deadline
    bool catalog() const { return !(kind == Kind::Probe && chain); }
};

struct PluginScanner::Worker {
    PluginScanner& s;
    const PluginScannerConfig& cfg;

    std::string host_line;
    std::string disabled;
    PluginCatalogCache cache;
    std::map<Key, pr::Record> run_only;  // not installed; blocked with no bundle known
    PluginBlockList block_list;
    // False when an unreadable list could not be moved aside: changes are
    // then kept for this run only, never written over the operator's file.
    bool block_list_writable = true;
    bool said_no_block_path = false;
    bool dirty = false;
    uint64_t saved_ms = 0;

    std::deque<Key> chain_queue;
    struct Pending {
        Key key;
        std::string bundle;
    };
    std::deque<Pending> catalog_queue;
    std::vector<std::unique_ptr<Job>> jobs;

    enum class Phase { Idle, Bundles, Enumerate, Probing };
    Phase phase = Phase::Idle;
    bool scan_wanted = false;
    bool rescan = false;           // this scan probes blocked plugins again
    bool scanned_once = false;
    std::map<std::string, std::string> listed;           // bundle -> format, this scan
    std::set<std::string> bridged;                       // the last listing's, run under Wine
    std::set<std::string> changed_lv2, changed_vst3;
    // ADR-0017 Y4, per scan: the prefix looked at, and why it could not be
    // made (empty: it exists, or nothing bridged is installed).
    bool wine_checked = false;
    std::string wine_failed;
    // Bundles enumerated whose probes are not all in: the new fingerprint
    // is cached only once they are, so a scan cut short re-enumerates them.
    std::map<std::string, std::pair<BundleFingerprint, uint32_t>> settling;
    std::set<Key> probed_this_scan;

    bool stopping = false;
    bool publish_wanted = false;
    bool urgent = false;  // a chain start or a scan's end waits on the publish
    uint64_t published_ms = 0;
    std::set<Key> chain_asked;
    api::PluginCatalog api;
    std::string api_bytes;
    std::shared_ptr<const Catalog::Frames> api_frames;
    std::map<std::pair<uint32_t, std::string>, std::size_t> api_index;
    std::map<std::pair<uint32_t, std::string>, std::vector<api::PluginFileSlotInfo>> file_slots;
    uint64_t generation = 0;
    uint64_t serial = 0;
    bool ready = false;

    explicit Worker(PluginScanner& scanner) : s(scanner), cfg(scanner.config_) {}
    void notice(const std::string& text);

    std::string scratch(const char* what);

    void add_bundles(std::vector<std::string>& argv, bool skip_vst3 = false) const;

    bool spawn(Job& j, std::vector<std::string> argv);

    uint32_t catalog_jobs() const;

    void check_version();

    void load_block_list();

    void save_block_list();

    pr::Record shown(const pr::Record& r) const;

    void release_unblocked();

    void apply_blocks(const std::vector<BlockChange>& changes);

    void load();

    // Cached bundles not yet fingerprinted again since start-up.
    std::map<std::string, CachedBundle> unvalidated;
    void validate(const std::string& path);

    BundleFingerprint fingerprint(const std::string& path) const;

    void service();

    const pr::Record* known(const Key& k) const;

    void rebuild_api();

    void publish();

    void store(const Key& k, pr::Record r, const std::string& bundle_hint);

    bool is_bridged(const std::string& bundle) const;

    bool wine_prefix_exists() const { return std::ifstream(cfg.wine_prefix + "/system.reg").good(); }
    bool wine_preparing() const;

    void wine_unavailable(const std::string& why);

    bool prepare_wine();

    void finish_wine(Job& j, bool timed_out);

    pr::Record blocked(const Key& k, const std::string& why) const;

    void settle_one(const std::string& bundle);

    bool stopped_by_signal(platform::ChildProcess& c) const;

    void finish_probe(Job& j, bool timed_out);

    void finish_bundles(Job& j, bool failed);

    void finish_list(Job& j, bool failed);

    bool in_flight(const Key& k) const;

    void enqueue_catalog(const Key& k, const std::string& bundle);

    void enqueue_chain(const Key& k);

    std::map<Key, std::string> chain_bundles;
    void refuse(const Key& k, const std::string& why, const std::string& bundle);

    void start_probe(const Key& k, bool chain, const std::string& bundle);

    // Change E: a catalog child never takes the last free slot, which is
    // kept for a chain-start probe.
    bool catalog_slot() const { return catalog_jobs() + 1 < s.slots_ && jobs.size() < s.slots_; }

    // Change D, read now: a walk just before may have taken seconds.
    bool recording_now() const { return s.recording_.load(std::memory_order_acquire); }
    bool start_list(Job::Kind kind);

    void reap(bool chain_only = false);

    void end_scan();

    void advance();

    bool listed_lv2 = false, listed_vst3 = false;
    void start_chain_probes();

    void save(bool now);

    void take_inbox();

    void forget(const Key& k);

    void shutdown();

    void run();
};

}  // namespace sonora
