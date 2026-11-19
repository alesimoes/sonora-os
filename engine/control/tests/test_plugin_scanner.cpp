// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plugin scan worker and its cache (ADR-0012, amendment of 2026-10-19,
// items 1 to 5 with changes A to E), against fake_plugin_host: every rule
// is checked here, where no plugin SDK is installed.
//
//   catalog_channels   2 when a plugin can run stereo, else its own count
//   cold_then_warm     a cold scan probes each plugin once, refused and
//                      crashed ones in the catalog unusable with the reason;
//                      a warm start probes nothing, a crashed one stays
//                      blocked, the catalog is the same generation
//   changed_ctime      a file rewritten with its mtime set back (cp -p,
//                      touch -d) is a changed bundle, through a symlink too;
//                      only that bundle is probed again
//   cache_presets      records keep their factory presets; a version-1 cache
//                      is discarded (ADR-0029 slice 3)
//   cache_header       another image build, another host line, an unreadable
//                      or an over-cap file: discarded whole, said once
//   bundle_gone        a bundle no longer installed leaves the catalog
//   rescan             blocked plugins are probed again, nothing else
//   block_list         the operator's blocked plugins (hang, crash) never
//                      run, stay listed and refused; unblocking probes
//                      after the take; kept across starts; an unreadable
//                      list kept aside (amendment of 2026-11-03)
//   recording          no catalog child starts during a take; chain-start
//                      probes do; the scan resumes when the take ends
//   reserved_slot      a chain-start probe starts while the catalog fills
//                      every other slot
//   dedup              one probe for one (id, channels), however often asked
//   shutdown           the destructor kills and reaps a hung probe, and it
//                      is never cached as blocked
//   timeout            a probe that does not answer is cached blocked
//   kept_on_busy_lock  a request made while the exchange lock is busy goes
//                      at the next turn
//   priority           every child at nice 10 and the idle I/O class
//   version            a host of another record version disables the scan
//   vst3_list_fail     a VST3 bundle whose scan crashed is said, and not
//                      enumerated again while it is unchanged
//   recording_lost_lock  a take delivered by an exchange that lost its
//                      try_lock stops the catalog (finding 2 on #95)
//   chain_during_walk  chain-start probes served between the bundles of
//                      the start-up check and of a scan's walk (finding 5)
//   chain_keeps_bundle_unwalked  a chain-start probe mid-walk never records
//                      a bundle fingerprint (code-reviewer A)
//   exchange_frees_nothing  the control thread hands old catalogs to the
//                      worker to free (rt-engineer 1): no destructor call
//                      on it, counted rather than timed
//   stop_signal        a probe a stop signal ended is never cached; a signal
//                      to the engine's group does not reach it (finding 1)
//   wine_prefix        a bridged bundle's Wine prefix is created before
//                      anything bridged runs, so a cold probe is not
//                      cached blocked; a failure is said, nothing bridged
//                      cached, and retried (ADR-0017 Y4)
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

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

std::string g_host;

uint64_t now_ms() {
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
bool until(PluginScanner& s, const std::function<bool()>& pred, uint64_t ms, bool recording = false) {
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
bool scanned(PluginScanner& s, uint64_t idle_ms = 25000) {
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

const api::PluginInfo* entry(PluginScanner& s, const std::string& id) {
    for (const api::PluginInfo& p : s.catalog()->api.plugins)
        if (p.id == id) return &p;
    return nullptr;
}

std::string api_bytes(PluginScanner& s) {
    api::PluginCatalog c = s.catalog()->api;
    c.generation = 0;
    std::string out, e;
    api::wire::encode(c, out, e);
    return out;
}

std::vector<std::string> notices(PluginScanner& s) {
    s.exchange(false);
    return s.take_notices();
}

bool any_says(const std::vector<std::string>& v, const std::string& what) {
    for (const std::string& n : v)
        if (n.find(what) != std::string::npos) return true;
    return false;
}

// ---- the tests

void test_catalog_channels() {
    std::printf("catalog_channels\n");
    check(catalog_channels(1, 1) == 2, "mono in and out: 2, replicated");
    check(catalog_channels(2, 2) == 2, "stereo: 2");
    check(catalog_channels(6, 6) == 6, "six in, six out: its own");
    check(catalog_channels(1, 2) == 2, "1 in 2 out: probed at 2 and refused there");
    check(catalog_channels(0, 0) == 1, "no audio: 1");
}

struct World3 {
    std::string a, b, c, v;  // bundles
};

World3 three(Fixture& fx) {
    World3 w{fx.bundle("a.lv2"), fx.bundle("b.lv2"), fx.bundle("c.vst3"), ""};
    fx.set_world({"plugin urn:a " + w.a + " lv2 1 1 ok", "plugin urn:b " + w.b + " lv2 2 2 refuse",
                  "plugin vst3:C0000000000000000000000000000000 " + w.c + " vst3 2 2 crash"});
    return w;
}

void test_cold_then_warm() {
    std::printf("cold_then_warm\n");
    Fixture fx("cold");
    const World3 w = three(fx);
    std::string first;
    uint64_t first_gen = 0;
    {
        PluginScanner s(fx.config());
        check(scanned(s), "the first scan completes");
        check(s.probes_started() == 3, "three plugins, three probes (" + std::to_string(s.probes_started()) + ")");
        check(fx.log_lines("--probe urn:a --channels 2").size() == 1, "a mono plugin is probed at 2 (item 1)");
        const api::PluginInfo* a = entry(s, "urn:a");
        const api::PluginInfo* b = entry(s, "urn:b");
        const api::PluginInfo* c = entry(s, "C0000000000000000000000000000000");
        check(a && a->usable && a->name == "Fake urn:a" && a->vendor == "Sonora tests" && a->params.size() == 1 &&
                  a->params[0].unit == "dB",
              "usable, with the record's words and parameters");
        check(b && !b->usable && b->refusal.find("wrote outside") != std::string::npos,
              "a refused plugin is in the catalog, unusable, with the reason");
        check(c && !c->usable && c->refusal.find("killed by signal 9") != std::string::npos && c->format == api::PluginFormat::Vst3,
              "a crashed probe is in the catalog, blocked, with the reason, its id without vst3:");
        const auto vst3_lists = fx.log_lines("--format vst3");
        check(vst3_lists.size() == 1 && vst3_lists[0].find("--only-given --bundle " + w.c) != std::string::npos,
              "VST3 enumerated for its changed bundle only");
        first = api_bytes(s);
        first_gen = s.catalog()->generation;
    }
    check(fs::exists(fx.cache), "the cache is written");
    bool tmp_left = false;
    for (const auto& e : fs::directory_iterator(fs::path(fx.cache).parent_path()))
        tmp_left = tmp_left || e.path().filename().string().find(".tmp-") != std::string::npos;
    check(!tmp_left, "no temporary file is left beside it");
    fx.clear_log();
    {
        PluginScanner s(fx.config());
        check(until(s, [&] { return s.catalog()->ready; }, 5000) && s.catalog()->generation == 1 && api_bytes(s) == first,
              "a warm start publishes the cached catalog at once (generation 1)");
        check(scanned(s), "the warm scan completes");
        check(s.probes_started() == 0, "a warm start probes nothing (" + std::to_string(s.probes_started()) + ")");
        check(fx.log_lines("--list").size() == 1 && fx.log_lines("--bundles-only").size() == 1,
              "only the bundle listing runs, which runs no plugin code");
        check(s.catalog()->generation == 1 && api_bytes(s) == first,
              "the same result keeps the generation (no new catalog sent)");
        (void)first_gen;
    }
}

void test_changed_ctime() {
    std::printf("changed_ctime\n");
    Fixture fx("ctime");
    const World3 w = three(fx);
    // A bundle whose binary is a symlink to outside it (yabridge).
    const std::string outside = fx.root + "/wine-prefix-plugin.so";
    std::ofstream(outside) << "wine";
    const std::string y = fx.root + "/y.vst3";
    fs::create_directories(y + "/Contents");
    fs::create_symlink(outside, y + "/Contents/y.so");
    fx.set_world({"plugin urn:a " + w.a + " lv2 1 1 ok", "plugin urn:b " + w.b + " lv2 2 2 ok",
                  "plugin vst3:Y0000000000000000000000000000000 " + y + " vst3 2 2 ok"});
    {
        PluginScanner s(fx.config());
        check(scanned(s) && s.probes_started() == 3, "cold scan");
    }
    // Rewritten in place, same size, mtime put back (cp -p, rsync -t):
    // only the ctime says so.
    const auto rewrite = [](const std::string& path, const std::string& bytes) {
        struct stat st {};
        ::stat(path.c_str(), &st);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        std::ofstream(path, std::ios::trunc) << bytes;
        std::system(("touch -m -d @" + std::to_string(st.st_mtim.tv_sec) + "." +
                     std::to_string(st.st_mtim.tv_nsec) + " '" + path + "'")
                        .c_str());
    };
    rewrite(w.a + "/Contents/plugin.so", "BINARY");
    rewrite(outside, "WINE");
    fx.clear_log();
    {
        PluginScanner s(fx.config());
        check(scanned(s), "the scan completes");
        check(s.probes_started() == 2, "two probes (" + std::to_string(s.probes_started()) + ")");
        check(fx.log_lines("--probe urn:a").size() == 1, "the bundle rewritten with its mtime set back is probed again");
        check(fx.log_lines("--probe vst3:Y").size() == 1, "so is the one whose symlink target changed (change B)");
        check(fx.log_lines("--probe urn:b").empty(), "the unchanged bundle is not");
    }
}

void test_cache_header() {
    std::printf("cache_header\n");
    Fixture fx("header");
    three(fx);
    {
        PluginScanner s(fx.config());
        check(scanned(s), "cold scan");
    }
    const auto discarded = [&](const PluginScannerConfig& c, const std::string& says) {
        fx.clear_log();
        PluginScanner s(c);
        const bool done = scanned(s);
        const auto n = notices(s);
        const bool full = s.probes_started() == 3;
        const bool said = any_says(n, says) && any_says(n, "every plug-in is scanned again");
        if (!said)
            for (const std::string& t : n) std::printf("    notice: %s\n", t.c_str());
        return done && full && said;
    };
    PluginScannerConfig c = fx.config();
    c.build_id = "build-2";
    check(discarded(c, "another image build"), "another image build: discarded, a full scan, said (change B)");
    // Another host line: the world's version changes.
    std::string world;
    {
        std::ifstream f(fx.world);
        std::ostringstream ss;
        ss << f.rdbuf();
        world = ss.str();
    }
    std::ofstream(fx.world, std::ios::trunc) << "version sonora-plugin-host layout 1 clock 1 wire 5 probe " +
                                                    std::to_string(pr::kProbeRecordVersion) + " build 2\n"
                                             << world;
    check(discarded(fx.config(), "another plug-in host"), "another host line: discarded, a full scan");
    std::ofstream(fx.cache, std::ios::trunc) << "{not json";
    check(discarded(fx.config(), "not readable JSON"), "an unreadable file: discarded");
    {
        std::ofstream f(fx.cache, std::ios::trunc);
        f << std::string(kMaxPluginCacheBytes + 1, ' ');
    }
    check(discarded(fx.config(), "MiB cap"), "a file over 32 MiB: discarded");
}

// Cache version 2 (ADR-0029 slice 3): records keep the factory presets
// their probe listed, and a version-1 cache (no presets) is discarded, so
// every plugin is probed again and lists its presets.
void test_cache_presets() {
    std::printf("cache_presets\n");
    Fixture fx("presets");
    PluginCatalogCache c;
    c.host = "sonora-plugin-host layout 1 clock 1 wire 3 probe " + std::to_string(pr::kProbeRecordVersion);
    c.build = "b";
    pr::Record r;
    r.host = c.host;
    r.uri = "vst3:534F4E4F524156535433544553540009";
    r.format = "vst3";
    r.bundle = "/x.vst3";
    r.outcome = pr::Outcome::Ok;
    r.channels = 1;
    r.replicas = 1;
    r.sample_rate = 48000;
    r.presets = {{"vst3-program:0/2", "Count 2000"}, {"vst3-file:V/P/Warm.vstpreset", "Warm"}};
    c.bundles["/x.vst3"].format = "vst3";
    c.bundles["/x.vst3"].plugins = {r};
    std::string why;
    check(save_plugin_cache(fx.cache, c, why), "a cache with presets is written");
    PluginCatalogCache back;
    const bool loaded = load_plugin_cache(fx.cache, c.host, c.build, back, why) == CacheLoad::Loaded;
    const auto& plugins = back.bundles["/x.vst3"].plugins;
    check(loaded && plugins.size() == 1 && plugins[0].presets.size() == 2 &&
              plugins[0].presets[1].id == "vst3-file:V/P/Warm.vstpreset" && plugins[0].presets[1].name == "Warm",
          "its records come back with their presets");
    std::string text = encode_plugin_cache(c);
    const std::string v2 = "\"version\": " + std::to_string(kPluginCacheVersion);
    check(kPluginCacheVersion == 2 && text.find(v2) != std::string::npos, "the cache is version 2");
    text.replace(text.find(v2), v2.size(), "\"version\": 1");
    std::ofstream(fx.cache, std::ios::trunc) << text;
    check(load_plugin_cache(fx.cache, c.host, c.build, back, why) == CacheLoad::Discarded &&
              why.find("another version") != std::string::npos,
          "a version-1 cache is discarded");
}

void test_bundle_gone() {
    std::printf("bundle_gone\n");
    Fixture fx("gone");
    const World3 w = three(fx);
    uint64_t gen = 0;
    {
        PluginScanner s(fx.config());
        check(scanned(s) && entry(s, "urn:b"), "cold scan has b");
        gen = s.catalog()->generation;
    }
    fs::remove_all(w.b);
    fx.set_world({"plugin urn:a " + w.a + " lv2 1 1 ok",
                  "plugin vst3:C0000000000000000000000000000000 " + w.c + " vst3 2 2 crash"});
    PluginScanner s(fx.config());
    check(until(s, [&] { return s.catalog()->ready; }, 5000) && !entry(s, "urn:b"),
          "a cached bundle that is gone is not published at start");
    check(scanned(s) && !entry(s, "urn:b") && entry(s, "urn:a"), "nor after the scan; the others stay");
    check(s.catalog()->generation >= 1 && s.probes_started() == 0, "and nothing is probed for it");
    (void)gen;
}

void test_rescan() {
    std::printf("rescan\n");
    Fixture fx("rescan");
    three(fx);
    PluginScanner s(fx.config());
    check(scanned(s) && s.probes_started() == 3, "cold scan");
    fx.clear_log();
    s.rescan();
    check(until(s, [&] { return s.probes_started() == 4 && s.idle(); }, 10000), "a rescan runs one probe");
    check(fx.log_lines("--probe vst3:C").size() == 1 && fx.log_lines("--probe urn:").empty(),
          "the blocked plugin, and only it, is probed again");
}

// The operator's block list (ADR-0012, amendment of 2026-11-03), against the
// crash and hang plugins: what is blocked is never run, by the scan, a
// rescan or a chain start; it stays listed, refused in the operator's
// words; unblocking keeps a probe already made and probes one never made,
// and only once the take is over; the list survives a restart; an
// unreadable list is kept aside and said, never written over.
void test_block_list() {
    std::printf("block_list\n");
    Fixture fx("block");
    const std::string a = fx.bundle("a.lv2"), h = fx.bundle("h.lv2"), c = fx.bundle("c.vst3");
    const std::string hang = "plugin urn:h " + h + " lv2 1 1 hang";
    const std::string crash = "plugin vst3:C0000000000000000000000000000000 " + c + " vst3 2 2 crash";
    fx.set_world({"plugin urn:a " + a + " lv2 1 1 ok", hang, crash});
    const std::string list = fx.root + "/config/plugin-blocklist.json";
    {
        PluginBlockList l;
        l.plugins["urn:h"] = "Hanger";
        l.plugins["vst3:C0000000000000000000000000000000"] = "Crasher";
        std::string why;
        check(save_plugin_block_list(list, l, why), "a block list written (" + why + ")");
    }
    PluginScannerConfig cfg = fx.config();
    cfg.block_list_path = list;
    const auto refused_as_blocked = [](const api::PluginInfo* p) {
        return p && !p->usable && p->refusal == kBlockedByOperator;
    };
    {
        PluginScanner s(cfg);
        // A hung probe would hold the scan for its 20 s timeout.
        check(scanned(s, 5000), "the scan completes without waiting on the hung plugin");
        check(s.probes_started() == 1 && fx.log_lines("--probe urn:h").empty() &&
                  fx.log_lines("--probe vst3:C").empty(),
              "the blocked hang and crash plugins are never probed (" + std::to_string(s.probes_started()) +
                  " probes)");
        const api::PluginInfo* ph = entry(s, "urn:h");
        const api::PluginInfo* pc = entry(s, "C0000000000000000000000000000000");
        check(refused_as_blocked(ph) && ph->name == "Hanger" && refused_as_blocked(pc) && pc->name == "Crasher",
              "both stay in the catalog, refused in the operator's words, with the names the list keeps");
        check(s.catalog()->blocked.size() == 2, "the catalog carries the list");
        const pr::Record* r = s.catalog()->find("urn:h", 2);
        check(r && r->outcome == pr::Outcome::Blocked && r->reason == kBlockedByOperator,
              "a chain start finds it refused, and starts no probe");

        // Blocking a plugin already probed keeps its record for later.
        s.set_blocked("urn:a", "Fake urn:a", true);
        check(until(s, [&] { return refused_as_blocked(entry(s, "urn:a")); }, 5000), "urn:a blocked");
        check(entry(s, "urn:a")->params.size() == 1, "its probe's parameters kept");
        const pr::Record* ra = s.catalog()->find("urn:a", 2);
        check(ra && ra->outcome == pr::Outcome::Blocked, "a chain start finds the blocked record, not the probe's");
        PluginBlockList on_disk;
        std::string why;
        check(load_plugin_block_list(list, on_disk, why) == BlockListLoad::Loaded && on_disk.plugins.size() == 3 &&
                  on_disk.has("urn:a"),
              "the list is written at once");
        s.set_blocked("urn:a", "Fake urn:a", false);
        check(until(s, [&] {
            const api::PluginInfo* p = entry(s, "urn:a");
            return p && p->usable && s.idle();
        }, 5000),
              "unblocked: usable again");
        check(s.probes_started() == 1, "from the probe it had, none run again");

        // A rescan runs what a probe blocked, never what the operator did.
        fx.clear_log();
        s.rescan();
        check(until(s, [&] { return s.catalog()->scanned && s.idle(); }, 5000) &&
                  fx.log_lines("--probe").empty(),
              "a rescan probes neither blocked plugin");
    }
    {
        // The plugin is mended; the operator unblocks it during a take.
        fx.set_world({"plugin urn:a " + a + " lv2 1 1 ok", "plugin urn:h " + h + " lv2 1 1 ok", crash});
        fx.clear_log();
        PluginScanner s(cfg);
        check(scanned(s) && s.probes_started() == 0 && refused_as_blocked(entry(s, "urn:h")),
              "after a restart: still blocked, nothing probed");
        s.set_blocked("urn:h", "Hanger", false);
        until(s, [] { return false; }, 600, true);
        check(s.probes_started() == 0, "unblocked during a take: not probed yet");
        check(until(s, [&] {
            const api::PluginInfo* p = entry(s, "urn:h");
            return p && p->usable && s.idle();
        }, 5000),
              "the take over: probed, and usable");
        check(s.probes_started() == 1 && fx.log_lines("--probe urn:h").size() == 1, "one probe, of it alone");
    }
    {
        std::ofstream(list, std::ios::trunc) << "{not json";
        PluginScanner s(cfg);
        check(scanned(s), "a scan with an unreadable list");
        const auto n = notices(s);
        check(any_says(n, "not readable JSON") && any_says(n, ".unreadable"), "said, and where it was kept");
        check(fs::exists(list + ".unreadable") && !fs::exists(list), "kept aside, not written over");
        check(s.catalog()->blocked.empty(), "nothing blocked");
    }
}

// A cache written before ADR-0065 holds the stand-in in the old words; it is
// still a stand-in, so unblocking probes the plug-in instead of leaving it
// refused from the stale record.
void test_legacy_stand_in() {
    std::printf("legacy_stand_in\n");
    Fixture fx("legacy");
    const std::string h = fx.bundle("h.lv2");
    fx.set_world({"plugin urn:h " + h + " lv2 1 1 ok"});
    const std::string list = fx.root + "/config/plugin-blocklist.json";
    {
        PluginBlockList l;
        l.plugins["urn:h"] = "Hanger";
        std::string why;
        check(save_plugin_block_list(list, l, why), "a block list written (" + why + ")");
    }
    PluginScannerConfig cfg = fx.config();
    cfg.block_list_path = list;
    {
        PluginScanner s(cfg);
        check(scanned(s) && s.probes_started() == 0, "blocked: cached as a stand-in, not probed");
    }
    std::string text;
    {
        std::ifstream f(fx.cache);
        std::stringstream ss;
        ss << f.rdbuf();
        text = ss.str();
    }
    const std::string now = kBlockedByOperator;
    const auto at = text.find(now);
    check(at != std::string::npos, "the cache holds the stand-in's words");
    if (at == std::string::npos) return;
    text.replace(at, now.size(), kBlockedByOperatorLegacy);
    std::ofstream(fx.cache, std::ios::trunc) << text;
    PluginScanner s(cfg);
    check(scanned(s) && s.probes_started() == 0 && entry(s, "urn:h") &&
              api::is_blocked_refusal(entry(s, "urn:h")->refusal),
          "after the upgrade: still blocked, in the new words, nothing probed");
    s.set_blocked("urn:h", "Hanger", false);
    check(until(s, [&] {
        const api::PluginInfo* p = entry(s, "urn:h");
        return p && p->usable && s.idle();
    }, 5000),
          "unblocked: the old stand-in is released and the plug-in probed");
    check(s.probes_started() == 1, "one probe");
}

// A blocked plug-in no bundle names is still in the catalog, worded with the
// contract's marker so plugin.unblock can reach it; a name past 256 bytes is
// cut on read; with no config folder the list cannot persist, said once.
void test_blocked_without_bundle() {
    std::printf("blocked_without_bundle\n");
    Fixture fx("orphan");
    fx.set_world({});
    const std::string list = fx.root + "/config/plugin-blocklist.json";
    {
        PluginBlockList l;
        l.plugins["urn:gone"] = std::string(1000, 'n');
        l.plugins["vst3:D0000000000000000000000000000000"] = "Missing";
        std::string why;
        check(save_plugin_block_list(list, l, why), "a block list written (" + why + ")");
    }
    PluginScannerConfig cfg = fx.config();
    cfg.block_list_path = list;
    {
        PluginScanner s(cfg);
        check(scanned(s), "scan completes");
        const api::PluginInfo* g = entry(s, "urn:gone");
        const api::PluginInfo* m = entry(s, "D0000000000000000000000000000000");
        check(g && !g->usable && api::is_blocked_refusal(g->refusal), "a blocked plug-in with no bundle carries the marker");
        check(m && !m->usable && api::is_blocked_refusal(m->refusal) && m->name == "Missing" &&
                  m->format == api::PluginFormat::Vst3,
              "so does a VST3 one, with its name");
        check(g && g->name.size() == kMaxBlockedNameBytes, "a name is capped at 256 bytes on read");
        s.set_blocked("urn:gone", "", false);
        check(until(s, [&] { return !entry(s, "urn:gone"); }, 5000), "unblocking removes the entry");
    }
}

void test_block_without_config_folder() {
    std::printf("block_without_config_folder\n");
    Fixture fx("nocfg");
    three(fx);
    PluginScanner s(fx.config());  // no block_list_path: no HOME, no XDG_CONFIG_HOME
    check(scanned(s), "scan completes");
    s.set_blocked("urn:a", "A", true);
    s.set_blocked("urn:a", "A", false);
    s.set_blocked("urn:a", "A", true);
    check(until(s, [&] { return s.catalog()->blocked.count("urn:a") != 0; }, 5000), "blocked for this run");
    int said = 0;
    for (const std::string& n : notices(s))
        if (n.find("XDG_CONFIG_HOME") != std::string::npos) ++said;
    check(said == 1, "said once that it cannot persist (" + std::to_string(said) + ")");
}

void test_recording() {
    std::printf("recording\n");
    Fixture fx("recording");
    const std::string a = fx.bundle("a.lv2"), b = fx.bundle("b.lv2");
    fx.set_world({"plugin urn:a " + a + " lv2 1 1 sleep 300", "plugin urn:b " + b + " lv2 1 1 sleep 300",
                  "plugin urn:c " + b + " lv2 1 1 sleep 300", "plugin urn:x " + b + " lv2 1 1 ok"});
    PluginScanner s(fx.config(false));
    // The take is on before the worker's first turn: the start-up scan
    // waits (change D, Q3).
    s.exchange(true);
    until(s, [] { return false; }, 600, true);
    check(s.lists_started() == 0 && s.catalog_probes_started() == 0, "no catalog child starts during a take");
    s.probe("urn:x", 1);
    check(until(s, [&] { return s.catalog()->find("urn:x", 1) != nullptr; }, 5000, true),
          "a chain-start probe runs during a take");
    check(until(s, [&] { return s.catalog_probes_started() >= 1; }, 5000, false), "the take ends: the scan starts");
    // A take again, mid-scan: the probe in flight finishes, no new one. The
    // count is read once the worker has had a turn to see the take.
    // Finding 6 on #95: the take is delivered before the count is read.
    while (!s.exchange(true)) std::this_thread::yield();
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    const uint64_t started = s.catalog_probes_started();
    until(s, [] { return false; }, 900, true);
    check(s.catalog_probes_started() == started, "paused mid-scan while recording (" +
                                                     std::to_string(s.catalog_probes_started()) + " started)");
    check(until(s, [&] { return s.catalog()->scanned && s.idle(); }, 10000, false), "and resumes after the take");
}

void test_reserved_slot() {
    std::printf("reserved_slot\n");
    Fixture fx("slot");
    const std::string a = fx.bundle("a.lv2");
    fx.set_world({"plugin urn:s1 " + a + " lv2 1 1 sleep 1500", "plugin urn:s2 " + a + " lv2 1 1 sleep 1500",
                  "plugin urn:s3 " + a + " lv2 1 1 sleep 1500", "plugin urn:x " + a + " lv2 1 1 ok"});
    PluginScanner s(fx.config(false));
    check(s.slots() == 2, "two slots");
    check(until(s, [&] { return s.catalog_probes_started() >= 1; }, 5000), "the catalog scan is probing");
    const uint64_t t0 = now_ms();
    s.probe("urn:x", 1);
    check(until(s, [&] { return s.catalog()->find("urn:x", 1) != nullptr; }, 5000), "the chain-start probe answers");
    check(now_ms() - t0 < 1200, "before the catalog's probe frees its slot (" + std::to_string(now_ms() - t0) + " ms)");
    check(s.peak_children() <= 2, "never more children than slots");
}

void test_dedup() {
    std::printf("dedup\n");
    Fixture fx("dedup");
    const std::string a = fx.bundle("a.lv2");
    fx.set_world({"plugin urn:s " + a + " lv2 1 1 sleep 600"});
    PluginScanner s(fx.config(false));
    check(until(s, [&] { return s.catalog_probes_started() >= 1; }, 5000), "the catalog probe of urn:s runs");
    for (int i = 0; i < 5; ++i) s.probe("urn:s", 2);
    check(until(s, [&] { return s.catalog()->find("urn:s", 2) != nullptr && s.idle(); }, 5000), "answered");
    check(fx.log_lines("--probe urn:s --channels 2").size() == 1, "one probe for one (id, channels)");
}

void test_shutdown() {
    std::printf("shutdown\n");
    Fixture fx("shutdown");
    const std::string a = fx.bundle("a.lv2");
    fx.set_world({"plugin urn:h " + a + " lv2 1 1 hang"});
    long pid = 0;
    uint64_t took = 0;
    {
        auto s = std::make_unique<PluginScanner>(fx.config());
        check(until(*s, [&] { return !fx.log_lines("--probe urn:h").empty(); }, 5000), "the probe hangs");
        const std::string line = fx.log_lines("--probe urn:h").front();
        pid = std::atol(line.c_str() + line.find("pid=") + 4);
        const uint64_t t0 = now_ms();
        s.reset();
        took = now_ms() - t0;
    }
    check(took < 3000, "the destructor returns at once (" + std::to_string(took) + " ms)");
    check(pid > 0 && ::kill(pid_t(pid), 0) != 0, "the probe was killed and reaped (change C)");
    fx.clear_log();
    PluginScanner s(fx.config());
    check(until(s, [&] { return !fx.log_lines("--probe urn:h").empty(); }, 5000),
          "the next start probes it again: our own shutdown is never cached as blocked");
}

void test_timeout() {
    std::printf("timeout\n");
    Fixture fx("timeout");
    const std::string a = fx.bundle("a.lv2");
    fx.set_world({"plugin urn:h " + a + " lv2 1 1 hang"});
    PluginScannerConfig c = fx.config();
    c.probe_timeout_ms = 500;
    {
        PluginScanner s(c);
        check(scanned(s), "the scan completes past the hung probe");
        const api::PluginInfo* h = entry(s, "urn:h");
        check(h && !h->usable && h->refusal.find("did not answer within 500 ms") != std::string::npos,
              "cached blocked, with the reason");
    }
    fx.clear_log();
    PluginScanner s(c);
    check(scanned(s) && s.probes_started() == 0, "and not run again at the next boot (item 4)");
}

// The owner's mono bass (2026-11-19): a probe that answered, whose answer
// the engine could not read back (no descriptor left: EMFILE), was blocked
// as "exited with code 0 without an answer" and cached so for good. The
// refusal names the read's failure, and stands for this run only.
void test_unreadable_answer() {
    std::printf("unreadable_answer\n");
    Fixture fx("unreadable");
    const std::string a = fx.bundle("a.lv2");
    fx.set_world({"plugin urn:u " + a + " lv2 1 1 unreadable"});
    {
        PluginScanner s(fx.config());
        check(scanned(s), "the scan completes");
        // What an insert's chain start reads (the refusal the owner saw).
        const pr::Record* u = s.catalog()->find("urn:u", 2);
        check(u && u->outcome == pr::Outcome::Blocked && u->reason.find("without an answer") == std::string::npos,
              "not called a probe that gave no answer: " + (u ? u->reason : std::string("(none)")));
        check(u && u->reason.find("could not be read") != std::string::npos &&
                  u->reason.find("No such file") != std::string::npos,
              "the refusal names the read's failure and its cause");
    }
    fx.set_world({"plugin urn:u " + a + " lv2 1 1 ok"});
    fx.clear_log();
    PluginScanner s(fx.config());
    check(scanned(s) && !fx.log_lines("--probe urn:u").empty(), "not cached: the next start probes it again");
    const api::PluginInfo* u = entry(s, "urn:u");
    check(u && u->usable, "and it loads");
}

void test_kept_on_busy_lock() {
    std::printf("kept_on_busy_lock\n");
    Fixture fx("lock");
    const std::string a = fx.bundle("a.lv2");
    fx.set_world({"plugin urn:x " + a + " lv2 1 1 ok"});
    PluginScannerConfig c = fx.config(false);
    c.scan_at_start = false;
    PluginScanner s(c);
    check(until(s, [&] { return s.catalog()->ready; }, 5000), "ready");
    std::mutex m;
    std::condition_variable cv;
    bool held = false, release = false;
    std::thread holder([&] {
        std::lock_guard<std::mutex> l(s.exchange_mutex_for_test());
        std::unique_lock<std::mutex> g(m);
        held = true;
        cv.notify_all();
        cv.wait(g, [&] { return release; });
    });
    {
        std::unique_lock<std::mutex> g(m);
        cv.wait(g, [&] { return held; });
    }
    s.probe("urn:x", 1);
    check(!s.exchange(false), "the exchange does not wait for a busy lock");
    {
        std::lock_guard<std::mutex> g(m);
        release = true;
    }
    cv.notify_all();
    holder.join();
    check(until(s, [&] { return s.catalog()->find("urn:x", 1) != nullptr; }, 5000),
          "the request made then goes at the next turn (change C)");
}

void test_priority() {
    std::printf("priority\n");
    Fixture fx("priority");
    three(fx);
    PluginScannerConfig c = fx.config(false);
    c.nice = PluginScannerConfig{}.nice;
    c.idle_io = PluginScannerConfig{}.idle_io;
    PluginScanner s(c);
    check(scanned(s), "scanned");
    bool all = true;
    std::size_t n = 0;
    for (const std::string& l : fx.log_lines()) {
        if (l.rfind("--version", 0) == 0) continue;
        ++n;
        all = all && l.find(" nice=10 ") != std::string::npos;
#ifdef __linux__
        all = all && l.find(" io=3") != std::string::npos;
#endif
    }
    check(n >= 5 && all, "every list and probe child runs at nice 10 and the idle I/O class (" + std::to_string(n) + ")");
}

void test_version() {
    std::printf("version\n");
    Fixture fx("version");
    const std::string a = fx.bundle("a.lv2");
    const std::string other = std::to_string(pr::kProbeRecordVersion + 1);
    fx.set_world({"version sonora-plugin-host layout 1 clock 1 wire 5 probe " + other, "plugin urn:x " + a + " lv2 1 1 ok"});
    PluginScanner s(fx.config(false));
    check(scanned(s), "the scan ends at once");
    check(s.catalog()->disabled.find("probe record " + other) != std::string::npos, "disabled, saying why");
    check(any_says(notices(s), "probe record " + other), "and said");
    s.probe("urn:x", 1);
    check(until(s, [&] { return s.catalog()->find("urn:x", 1) != nullptr; }, 5000) &&
              !s.catalog()->find("urn:x", 1)->ok(),
          "a chain-start probe is refused, never guessed at");
    check(s.probes_started() == 0 && s.lists_started() == 0, "nothing ran");
}

// Finding 1 on #95: a probe that a stop signal ended (systemd's stop of
// the whole cgroup, a Ctrl+C) is never cached as blocked, and a signal to
// the engine's process group does not reach the probes at all.
void test_stop_signal() {
    std::printf("stop_signal\n");
    Fixture fx("stopsignal");
    const std::string a = fx.bundle("a.lv2");
    fx.set_world({"plugin urn:h " + a + " lv2 1 1 hang"});
    {
        PluginScanner s(fx.config());
        check(until(s, [&] { return !fx.log_lines("--probe urn:h").empty(); }, 5000), "the probe hangs");
        const std::string line = fx.log_lines("--probe urn:h").front();
        const pid_t pid = pid_t(std::atol(line.c_str() + line.find("pid=") + 4));
        // The engine's group gets SIGTERM (this test leads its own group
        // and ignores it, as the engine would handle it).
        ::setpgid(0, 0);
        const auto old = std::signal(SIGTERM, SIG_IGN);
        ::kill(0, SIGTERM);
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        std::signal(SIGTERM, old);
        check(::kill(pid, 0) == 0, "a signal to the engine's process group does not reach the probe");
        // The cgroup's stop: the probe itself gets SIGTERM.
        ::kill(pid, SIGTERM);
        check(until(s, [&] { return s.catalog()->find("urn:h", 2) != nullptr; }, 5000),
              "the probe's end is answered for this run");
    }
    fx.clear_log();
    PluginScanner s(fx.config());
    check(until(s, [&] { return !fx.log_lines("--probe urn:h").empty(); }, 5000),
          "and not cached: the next start probes it again");
}

// Finding 2 on #95: a take reaches the worker even when the exchange loses
// its try_lock, and nothing of the catalog starts after it.
void test_recording_lost_lock() {
    std::printf("recording_lost_lock\n");
    Fixture fx("recordlock");
    const std::string a = fx.bundle("a.lv2");
    std::vector<std::string> w;
    for (int i = 0; i < 6; ++i) w.push_back("plugin urn:s" + std::to_string(i) + " " + a + " lv2 1 1 sleep 200");
    fx.set_world(w);
    PluginScanner s(fx.config(false));
    check(until(s, [&] { return s.catalog_probes_started() >= 1; }, 5000), "the scan is probing");
    {
        // Held by another thread: a try_lock on a mutex the caller holds
        // would be undefined.
        std::mutex m;
        std::condition_variable cv;
        bool held = false, release = false;
        std::thread holder([&] {
            std::lock_guard<std::mutex> l(s.exchange_mutex_for_test());
            std::unique_lock<std::mutex> g(m);
            held = true;
            cv.notify_all();
            cv.wait(g, [&] { return release; });
        });
        {
            std::unique_lock<std::mutex> g(m);
            cv.wait(g, [&] { return held; });
        }
        check(!s.exchange(true), "the exchange loses its try_lock");
        {
            std::lock_guard<std::mutex> g(m);
            release = true;
        }
        cv.notify_all();
        holder.join();
    }
    // No exchange from here on: only the atomic can say a take is on.
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    const uint64_t started = s.catalog_probes_started();
    std::this_thread::sleep_for(std::chrono::milliseconds(900));
    check(s.catalog_probes_started() == started,
          "no catalog probe starts during the take (" + std::to_string(s.catalog_probes_started()) + " vs " +
              std::to_string(started) + ")");
    check(until(s, [&] { return s.catalog()->scanned && s.idle(); }, 10000, false), "and the scan ends after it");
}

// Finding 5 on #95 (change E): a chain-start probe is served between the
// bundles of the worker's walks, at start-up (the cache's bundles checked
// again) and in a scan (the listed ones fingerprinted), not after them.
void test_chain_during_walk() {
    std::printf("chain_during_walk\n");
    Fixture fx("walk");
    std::vector<std::string> w;
    for (int i = 0; i < 12; ++i)
        w.push_back("plugin urn:p" + std::to_string(i) + " " + fx.bundle("p" + std::to_string(i) + ".lv2") +
                    " lv2 1 1 ok");
    w.push_back("plugin urn:x " + fx.bundle("x.lv2") + " lv2 1 1 ok");
    fx.set_world(w);
    PluginScannerConfig c = fx.config();
    c.fingerprint_delay_ms_for_test = 150;  // 13 bundles: about 2 s a walk
    {
        PluginScanner s(c);
        // In the walk itself, however long the listing took (a TSan run).
        check(until(s, [&] { return s.fingerprints() >= 1; }, 10000), "the scan walks the listed bundles");
        const uint64_t t0 = now_ms();
        s.probe("urn:x", 1);
        check(until(s, [&] { return s.catalog()->find("urn:x", 1) != nullptr; }, 5000), "answered");
        check(now_ms() - t0 < 1000, "in the middle of the scan's walk (" + std::to_string(now_ms() - t0) + " ms)");
        check(scanned(s, 20000), "the scan completes");
    }
    PluginScanner s(c);
    const uint64_t t0 = now_ms();
    s.probe("urn:p11", 2);
    check(until(s, [&] { return s.catalog()->find("urn:p11", 2) != nullptr; }, 5000), "answered from the cache");
    check(now_ms() - t0 < 1000, "before the start-up check of every cached bundle is done (" +
                                    std::to_string(now_ms() - t0) + " ms)");
    check(s.probes_started() == 0, "with no probe: its bundle was checked first");
}

// Code-reviewer A on #95: a chain-start probe served mid-walk, for a
// bundle the walk has not reached and no cache knew, must not record its
// fingerprint: the walk would then skip the bundle and its other plugins
// would stay out of the catalog for good.
void test_chain_keeps_bundle_unwalked() {
    std::printf("chain_keeps_bundle_unwalked\n");
    Fixture fx("unwalked");
    std::vector<std::string> w;
    for (int i = 0; i < 8; ++i)
        w.push_back("plugin urn:a" + std::to_string(i) + " " + fx.bundle("a" + std::to_string(i) + ".lv2") +
                    " lv2 1 1 ok");
    const std::string z = fx.bundle("z.lv2");  // walked last
    w.push_back("plugin urn:p1 " + z + " lv2 1 1 ok");
    w.push_back("plugin urn:p2 " + z + " lv2 1 1 ok");
    fx.set_world(w);
    PluginScannerConfig c = fx.config();
    c.fingerprint_delay_ms_for_test = 150;
    {
        PluginScanner s(c);
        check(until(s, [&] { return s.fingerprints() >= 1; }, 10000), "the scan walks the listed bundles");
        s.probe("urn:p1", 1);
        check(until(s, [&] { return s.catalog()->find("urn:p1", 1) != nullptr; }, 5000),
              "the chain-start probe answers mid-walk");
        check(scanned(s, 20000), "the scan completes");
        check(entry(s, "urn:p2") != nullptr, "the bundle's other plugin is in the catalog");
    }
    fx.clear_log();
    PluginScanner s(fx.config());
    check(scanned(s) && entry(s, "urn:p2") != nullptr && s.probes_started() == 0,
          "and in the cache, the bundle settled by its walk");
}

// rt-engineer 1 on #95: the control thread never frees a catalog. The one
// exchange() replaces goes back to the worker, so a large one costs the
// control thread a pointer swap. Counted, not timed: each injected catalog
// says which thread destroyed it, so a slow machine cannot pass a free on
// the control thread nor fail a swap that was only descheduled.
void test_exchange_frees_nothing() {
    std::printf("exchange_frees_nothing\n");
    Fixture fx("retire");
    PluginScannerConfig c = fx.config(false);
    c.scan_at_start = false;
    // Before the scanner: the catalog it holds last is freed by its
    // destructor, which counts here.
    const std::thread::id control = std::this_thread::get_id();
    std::atomic<int> freed_here{0}, freed_elsewhere{0};
    PluginScanner s(c);
    check(until(s, [&] { return s.catalog()->ready && s.idle(); }, 5000), "ready");
    const auto big = [&](int tag) {
        auto* cat = new PluginScanner::Catalog;
        cat->generation = uint64_t(tag);
        for (int i = 0; i < 1000; ++i) {
            pr::Record r;
            r.uri = "urn:big" + std::to_string(i);
            r.format = "lv2";
            r.name = "A plug-in with a name of some length " + std::to_string(i);
            r.outcome = pr::Outcome::Ok;
            r.channels = 2;
            for (int k = 0; k < 150; ++k) {
                pr::Param p;
                p.key = "parameter_key_" + std::to_string(k);
                p.symbol = p.key;
                p.name = "Parameter number " + std::to_string(k);
                p.unit = "dB";
                if (k % 10 == 0) {
                    p.labels = {"Off", "Low", "Mid", "High"};
                    p.steps = 4;
                }
                r.params.push_back(std::move(p));
            }
            cat->api.plugins.push_back(catalog_entry(r));
            cat->probes[{r.uri, 2}] = std::move(r);
        }
        return std::shared_ptr<const PluginScanner::Catalog>(cat, [&, control](const PluginScanner::Catalog* p) {
            (std::this_thread::get_id() == control ? freed_here : freed_elsewhere).fetch_add(1);
            delete p;
        });
    };
    s.inject_catalog_for_test(big(100));
    s.exchange(false);
    check(s.catalog()->generation == 100, "the first large catalog taken");
    for (int tag = 101; tag < 105; ++tag) {
        s.inject_catalog_for_test(big(tag));
        check(s.exchange(false) && s.catalog()->generation == uint64_t(tag),
              "catalog " + std::to_string(tag) + " taken");
    }
    // The four replaced ones are the worker's to free.
    check(until(s, [&] { return freed_elsewhere.load() == 4; }, 5000),
          "the worker freed the four replaced (" + std::to_string(freed_elsewhere.load()) + ")");
    check(freed_here.load() == 0,
          "the control thread freed none (" + std::to_string(freed_here.load()) + " destructor calls on it)");
}

void test_vst3_list_fail() {
    std::printf("vst3_list_fail\n");
    Fixture fx("listfail");
    const std::string a = fx.bundle("a.lv2"), v = fx.bundle("v.vst3");
    fx.set_world({"plugin urn:a " + a + " lv2 1 1 ok", "plugin vst3:V0000000000000000000000000000000 " + v + " vst3 2 2 ok",
                  "listfail " + v + " the scan crashed (signal 11, Segmentation fault)"});
    {
        PluginScanner s(fx.config());
        check(scanned(s), "scanned");
        check(any_says(notices(s), "could not be scanned: the scan crashed"), "the bundle is said");
        check(entry(s, "urn:a") && !entry(s, "V0000000000000000000000000000000"), "the rest is in the catalog");
    }
    fx.clear_log();
    PluginScanner s(fx.config());
    check(scanned(s) && fx.log_lines("--format vst3").empty(), "not enumerated again while unchanged");
}

// ADR-0017 Y4: the first Wine start creates its prefix, which takes longer
// than a probe's timeout. A bridged plugin probed then would be cached
// Blocked for good, so the prefix is created first, alone, and nothing
// bridged is enumerated or probed until it exists. The fake's "wine"
// plugin hangs while there is no prefix, as the first start does.
std::size_t first_line(const std::vector<std::string>& log, const std::string& has) {
    for (std::size_t i = 0; i < log.size(); ++i)
        if (log[i].find(has) != std::string::npos) return i;
    return log.size();
}

void test_wine_prefix() {
    std::printf("wine_prefix\n");
    const char* const kWin = "W0000000000000000000000000000000";
    {
        Fixture fx("wine");
        const std::string prefix = fx.root + "/home/.wine";
        ::setenv("WINEPREFIX", prefix.c_str(), 1);
        fs::create_directories(fx.root + "/home");
        const std::string w = fx.bundle("win.vst3"), n = fx.bundle("native.lv2");
        fx.set_world({"plugin vst3:" + std::string(kWin) + " " + w + " vst3 2 2 wine", "plugin urn:n " + n + " lv2 1 1 ok",
                      "bridged " + w, "wineboot 1500 ok"});
        PluginScannerConfig c = fx.config();
        c.probe_timeout_ms = 1000;  // shorter than the prefix takes to create
        c.wine_prefix = prefix;
        c.wine_prefix_command = {g_host, "--fake-wineboot"};
        {
            PluginScanner s(c);
            check(scanned(s), "the cold scan completes");
            const api::PluginInfo* p = entry(s, kWin);
            check(p && p->usable, "the bridged plugin is usable, not cached blocked: probed once its prefix existed (" +
                                      (p ? p->refusal : std::string("absent")) + ")");
            check(p && p->bridge == api::PluginBridge::Yabridge, "and marked as running under Wine");
            const api::PluginInfo* q = entry(s, "urn:n");
            check(q && q->usable && q->bridge == api::PluginBridge::None, "a native plugin is not marked");
            const auto log = fx.log_lines();
            const std::size_t boot = first_line(log, "--fake-wineboot");
            check(fx.log_lines("--fake-wineboot").size() == 1, "the prefix is created once");
            check(boot < first_line(log, "--format vst3") && boot < first_line(log, std::string("--probe vst3:") + kWin),
                  "before anything bridged is enumerated or probed");
            check(fs::exists(prefix + "/system.reg"), "the prefix exists after the scan");
        }
        fx.clear_log();
        {
            PluginScanner s(c);
            check(scanned(s) && fx.log_lines("--fake-wineboot").empty(), "a prefix that exists is not created again");
        }
    }
    {
        // wineboot exits before system.reg exists (wineserver saves it on
        // shutdown): the scan waits for wineserver, inside the deadline,
        // rather than skipping the bridged plugin.
        Fixture fx("wine_late");
        const std::string prefix = fx.root + "/home/.wine";
        ::setenv("WINEPREFIX", prefix.c_str(), 1);
        fs::create_directories(fx.root + "/home");
        const std::string w = fx.bundle("win.vst3");
        fx.set_world({"plugin vst3:" + std::string(kWin) + " " + w + " vst3 2 2 wine", "bridged " + w,
                      "wineboot 100 ok late 800"});
        PluginScannerConfig c = fx.config();
        c.probe_timeout_ms = 1000;
        c.wine_prefix = prefix;
        c.wine_prefix_command = {g_host, "--fake-wineboot"};
        c.wine_server_wait_command = {g_host, "--fake-wineserver-wait"};
        PluginScanner s(c);
        check(scanned(s), "the scan completes");
        const api::PluginInfo* p = entry(s, kWin);
        check(p && p->usable && p->bridge == api::PluginBridge::Yabridge,
              "the bridged plugin is probed once the registry was saved (" + (p ? p->refusal : std::string("absent")) + ")");
        check(fx.log_lines("--fake-wineserver-wait").size() == 1, "wineserver was waited for once");
        check(!any_says(notices(s), "Windows plug-ins (Wine) are not scanned"), "nothing was skipped");
    }
    {
        // wineserver outlasts the prefix deadline: said as a timeout, the
        // bridged plugin neither probed nor cached.
        Fixture fx("wine_late_timeout");
        const std::string prefix = fx.root + "/home/.wine";
        ::setenv("WINEPREFIX", prefix.c_str(), 1);
        fs::create_directories(fx.root + "/home");
        const std::string w = fx.bundle("win.vst3");
        fx.set_world({"plugin vst3:" + std::string(kWin) + " " + w + " vst3 2 2 wine", "bridged " + w,
                      "wineboot 50 ok late 5000"});
        PluginScannerConfig c = fx.config();
        c.probe_timeout_ms = 1000;
        c.wine_prefix_timeout_ms = 600;
        c.wine_prefix = prefix;
        c.wine_prefix_command = {g_host, "--fake-wineboot"};
        c.wine_server_wait_command = {g_host, "--fake-wineserver-wait"};
        PluginScanner s(c);
        check(scanned(s), "the scan completes");
        const auto told = notices(s);
        check(any_says(told, "Windows plug-ins (Wine) are not scanned") && any_says(told, "was not created within 600 ms"),
              "the operator is told the wait timed out");
        check(!entry(s, kWin) && fx.log_lines(std::string("--probe vst3:") + kWin).empty(),
              "the bridged plugin is neither probed nor cached blocked");
    }
    {
        // wineserver ends 0 but system.reg is still missing: said, naming
        // wineserver, and not retried within the scan.
        Fixture fx("wine_late_missing");
        const std::string prefix = fx.root + "/home/.wine";
        ::setenv("WINEPREFIX", prefix.c_str(), 1);
        fs::create_directories(fx.root + "/home");
        const std::string w = fx.bundle("win.vst3");
        fx.set_world({"plugin vst3:" + std::string(kWin) + " " + w + " vst3 2 2 wine", "bridged " + w,
                      "wineboot 50 ok late 50 nocreate"});
        PluginScannerConfig c = fx.config();
        c.probe_timeout_ms = 1000;
        c.wine_prefix = prefix;
        c.wine_prefix_command = {g_host, "--fake-wineboot"};
        c.wine_server_wait_command = {g_host, "--fake-wineserver-wait"};
        PluginScanner s(c);
        check(scanned(s), "the scan completes");
        const auto told = notices(s);
        check(any_says(told, "is still missing after") && any_says(told, "and wineserver ended"),
              "the operator is told the registry is still missing after wineserver ended");
        check(fx.log_lines("--fake-wineserver-wait").size() == 1, "wineserver was waited for once");
        check(!entry(s, kWin) && fx.log_lines(std::string("--probe vst3:") + kWin).empty(),
              "the bridged plugin is neither probed nor cached blocked");
    }
    {
        // A bridged plugin the host refuses is still marked as bridged.
        Fixture fx("wine_refused");
        const std::string prefix = fx.root + "/home/.wine";
        ::setenv("WINEPREFIX", prefix.c_str(), 1);
        fs::create_directories(prefix);
        std::ofstream(prefix + "/system.reg") << "WINE REGISTRY Version 2\n";
        const std::string w = fx.bundle("win.vst3");
        fx.set_world({"plugin vst3:" + std::string(kWin) + " " + w + " vst3 2 2 refuse", "bridged " + w});
        PluginScannerConfig c = fx.config();
        c.probe_timeout_ms = 1000;
        c.wine_prefix = prefix;
        c.wine_prefix_command = {g_host, "--fake-wineboot"};
        PluginScanner s(c);
        check(scanned(s), "the scan completes");
        const api::PluginInfo* p = entry(s, kWin);
        check(p && !p->usable && p->bridge == api::PluginBridge::Yabridge, "a refused bridged record carries bridge == Yabridge");
    }
    {
        // Prefix creation fails: said, nothing bridged probed or cached, the
        // rest of the scan unaffected, and tried again at the next scan.
        Fixture fx("wine_fail");
        const std::string prefix = fx.root + "/home/.wine";
        ::setenv("WINEPREFIX", prefix.c_str(), 1);
        const std::string w = fx.bundle("win.vst3"), n = fx.bundle("native.lv2");
        fx.set_world({"plugin vst3:" + std::string(kWin) + " " + w + " vst3 2 2 wine", "plugin urn:n " + n + " lv2 1 1 ok",
                      "bridged " + w, "wineboot 0 fail"});
        PluginScannerConfig c = fx.config();
        c.probe_timeout_ms = 1000;
        c.wine_prefix = prefix;
        c.wine_prefix_command = {g_host, "--fake-wineboot"};
        {
            PluginScanner s(c);
            check(scanned(s), "the scan completes");
            check(any_says(notices(s), "Windows plug-ins (Wine) are not scanned"), "the operator is told");
            check(!entry(s, kWin) && fx.log_lines(std::string("--probe vst3:") + kWin).empty(),
                  "the bridged plugin is neither probed nor cached blocked");
            check(entry(s, "urn:n") && entry(s, "urn:n")->usable, "the native plugin is scanned as ever");
        }
        fx.clear_log();
        PluginScanner s(c);
        check(scanned(s) && fx.log_lines("--fake-wineboot").size() == 1, "tried again at the next scan");
    }
    {
        // No bridged bundle: Wine is never started, prefix or not.
        Fixture fx("wine_none");
        const std::string prefix = fx.root + "/home/.wine";
        ::setenv("WINEPREFIX", prefix.c_str(), 1);
        const std::string n = fx.bundle("native.lv2");
        fx.set_world({"plugin urn:n " + n + " lv2 1 1 ok", "wineboot 0 ok"});
        PluginScannerConfig c = fx.config();
        c.wine_prefix = prefix;
        c.wine_prefix_command = {g_host, "--fake-wineboot"};
        PluginScanner s(c);
        check(scanned(s) && fx.log_lines("--fake-wineboot").empty() && !fs::exists(prefix),
              "no bridged bundle, no prefix made");
    }
    ::unsetenv("WINEPREFIX");
}

}  // namespace

int main(int argc, char** argv) {
    for (int i = 1; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--host") g_host = argv[i + 1];
    if (g_host.empty()) {
        std::printf("usage: test_plugin_scanner --host FAKE_HOST\n");
        return 2;
    }
    g_host = fs::absolute(g_host).string();
    test_catalog_channels();
    test_cold_then_warm();
    test_changed_ctime();
    test_cache_header();
    test_cache_presets();
    test_bundle_gone();
    test_rescan();
    test_block_list();
    test_legacy_stand_in();
    test_blocked_without_bundle();
    test_block_without_config_folder();
    test_recording();
    test_reserved_slot();
    test_dedup();
    test_shutdown();
    test_timeout();
    test_unreadable_answer();
    test_kept_on_busy_lock();
    test_priority();
    test_version();
    test_vst3_list_fail();
    test_recording_lost_lock();
    test_chain_keeps_bundle_unwalked();
    test_exchange_frees_nothing();
    test_chain_during_walk();
    test_stop_signal();
    test_wine_prefix();
    if (failures) {
        std::printf("test_plugin_scanner: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("test_plugin_scanner: ok\n");
    return 0;
}
