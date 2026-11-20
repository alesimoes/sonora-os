// SPDX-License-Identifier: GPL-3.0-or-later
//
// The scanner tests' shared rig: a fixture with a world file for
// fake_plugin_host, and the waits that follow the scan's progress, not the
// clock. Used by test_plugin_scanner and test_plugin_scan_stale.
#pragma once

#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <csignal>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/wire.h"
#include "sonora/plugin_block_list.h"
#include "sonora/plugin_catalog_cache.h"
#include "sonora/api/plugin_refusal.h"
#include "sonora/plugin_scanner.h"

using namespace sonora;
namespace fs = std::filesystem;
namespace pr = sonora::plugin::probe;

namespace rig {

inline int failures = 0;
inline void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

inline std::string g_host;

inline uint64_t now_ms() {
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count());
}

struct Fixture {
    std::string root, world, log, cache;
    explicit Fixture(const std::string& name) {
        root = fs::absolute("test_plugin_scanner_" + name).string();
        fs::remove_all(root);
        fs::create_directories(root);
        world = root + "/world";
        log = root + "/log";
        cache = root + "/cache/plugin-catalog.json";
        ::setenv("SONORA_FAKE_HOST_WORLD", world.c_str(), 1);
        ::setenv("SONORA_FAKE_HOST_LOG", log.c_str(), 1);
        set_world({});
    }
    ~Fixture() { fs::remove_all(root); }

    // A bundle directory with one binary in it, as a VST3's Contents/.
    std::string bundle(const std::string& name, const std::string& bytes = "binary") {
        const std::string b = root + "/" + name;
        fs::create_directories(b + "/Contents");
        std::ofstream(b + "/Contents/plugin.so") << bytes;
        return b;
    }
    void set_world(const std::vector<std::string>& lines) {
        std::ofstream f(world);
        for (const std::string& l : lines) f << l << "\n";
    }
    std::vector<std::string> log_lines(const std::string& has = "") const {
        std::vector<std::string> out;
        std::ifstream f(log);
        for (std::string l; std::getline(f, l);)
            if (has.empty() || l.find(has) != std::string::npos) out.push_back(l);
        return out;
    }
    void clear_log() const { std::ofstream(log, std::ios::trunc); }

    PluginScannerConfig config(bool with_cache = true) const {
        PluginScannerConfig c;
        c.host_path = g_host;
        c.cache_path = with_cache ? cache : std::string();
        c.build_id = "build-1";
        c.scratch_dir = root;
        c.max_probes = 2;
        c.probe_timeout_ms = 20000;
        // At normal priority here: the scanner's nice 10 and idle I/O class
        // put it behind every other test of a loaded `ctest -j`, and the
        // waits below are timed for a scanner that gets the CPU (under TSan
        // the worker freed nothing for 5 s). test_priority keeps both.
        c.nice = 0;
        c.idle_io = false;
        return c;
    }
};

// The control thread's loop, in miniature: one exchange per 5 ms turn.
inline bool until(PluginScanner& s, const std::function<bool()>& pred, uint64_t ms, bool recording = false) {
    const uint64_t end = now_ms() + ms;
    while (now_ms() < end) {
        s.exchange(recording);
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    s.exchange(recording);
    return pred();
}

// Waits for a scan to end. Each child is a process of its own, slow to
// start under a sanitizer on a loaded machine: under ThreadSanitizer and
// ctest -j a cold scan of three probes outlasted a fixed 10 s, every probe
// started and none answered yet. So the wait is bounded by the scan's progress, not by
// the clock: it gives up once nothing has moved (no child started, no bundle
// walked, no catalog published) for `idle_ms`. The default outlasts the
// fixture's probe timeout, past which the scanner kills a child itself: a
// scan still idle then is stuck, not slow. The cap only stops a scan that
// moves for ever.
inline bool scanned(PluginScanner& s, uint64_t idle_ms = 25000) {
    const auto done = [&] { return s.catalog()->scanned && s.idle(); };
    const auto mark = [&] {
        return std::array<uint64_t, 4>{s.catalog()->serial, s.probes_started(), s.lists_started(),
                                       s.fingerprints()};
    };
    const uint64_t cap = now_ms() + 300000;
    s.exchange(false);
    std::array<uint64_t, 4> seen = mark();
    uint64_t moved = now_ms();
    while (!done()) {
        const uint64_t now = now_ms();
        if (now - moved > idle_ms || now > cap) {
            std::printf("  (scan stalled: serial %llu, probes %llu, lists %llu, fingerprints %llu, idle %d)\n",
                        static_cast<unsigned long long>(seen[0]), static_cast<unsigned long long>(seen[1]),
                        static_cast<unsigned long long>(seen[2]), static_cast<unsigned long long>(seen[3]),
                        s.idle() ? 1 : 0);
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        s.exchange(false);
        const std::array<uint64_t, 4> m = mark();
        if (m != seen) {
            seen = m;
            moved = now_ms();
        }
    }
    return true;
}

inline const api::PluginInfo* entry(PluginScanner& s, const std::string& id) {
    for (const api::PluginInfo& p : s.catalog()->api.plugins)
        if (p.id == id) return &p;
    return nullptr;
}

inline std::string api_bytes(PluginScanner& s) {
    api::PluginCatalog c = s.catalog()->api;
    c.generation = 0;
    std::string out, e;
    api::wire::encode(c, out, e);
    return out;
}

inline std::vector<std::string> notices(PluginScanner& s) {
    s.exchange(false);
    return s.take_notices();
}

inline bool any_says(const std::vector<std::string>& v, const std::string& what) {
    for (const std::string& n : v)
        if (n.find(what) != std::string::npos) return true;
    return false;
}

}  // namespace rig
