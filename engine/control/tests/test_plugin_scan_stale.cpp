// SPDX-License-Identifier: GPL-3.0-or-later
//
// A child's answer the engine could not read is the engine's failure, never
// the plug-in's (owner, 2026-11-19; #1032 did it for a probe's answer), and
// a cache an older engine wrote with that failure as a refusal is mended.
// Against fake_plugin_host, in the style of test_plugin_scanner.
//
//   stale_cache        a plug-in cached as "exited with code 0 without an
//                      answer" is probed again at the next start and
//                      loads; one that was killed by a signal stays
//                      blocked and is not probed; a good entry is kept
//   bundles_unreadable the list of installed bundles could not be read: no
//                      bundle leaves the cache, the operator is told
//   list_unreadable    the list of a bundle's plug-ins could not be read:
//                      nothing is cached for it, the next start lists it
//   uncategorised      a cache whose LV2 records all lack categories (scanned
//                      without the LV2 spec) is probed again and gains
//                      them; one with a categorised LV2 record is kept
//   retry              the scan forgets a refused plug-in (not the
//                      operator's block) and probes it again
#include "plugin_scan_rig.h"

using namespace rig;

namespace {

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

void test_stale_cache() {
    std::printf("stale_cache\n");
    Fixture fx("stale");
    const std::string a = fx.bundle("a.lv2"), b = fx.bundle("b.lv2"), c = fx.bundle("c.lv2");
    const std::string pa = "plugin urn:a " + a + " lv2 1 1 ", pb = "plugin urn:b " + b + " lv2 1 1 ",
                      pc = "plugin urn:c " + c + " lv2 1 1 ";
    fx.set_world({pa + "crash", pb + "crash", pc + "ok"});
    {
        PluginScanner s(fx.config());
        check(scanned(s), "the first scan completes");
        const pr::Record* r = s.catalog()->find("urn:a", 2);
        check(r && r->outcome == pr::Outcome::Blocked, "the crashing plug-ins are cached blocked");
    }
    // What the engine before #1032 wrote for a.lv2: bundles are in path
    // order, so the first signal reason in the file is a.lv2's.
    std::string text = slurp(fx.cache);
    const std::string killed = "its probe was killed by signal 9 without an answer";
    const std::size_t at = text.find(killed);
    check(at != std::string::npos, "the cache holds the crash's reason");
    text.replace(at, killed.size(), "its probe exited with code 0 without an answer");
    std::ofstream(fx.cache, std::ios::trunc) << text;

    fx.set_world({pa + "ok", pb + "crash", pc + "ok"});
    fx.clear_log();
    PluginScanner s(fx.config());
    check(scanned(s), "the next start scans");
    check(!fx.log_lines("--probe urn:a").empty(), "the plug-in cached for an unreadable answer is probed again");
    const api::PluginInfo* ia = entry(s, "urn:a");
    check(ia && ia->usable, "and it loads");
    check(fx.log_lines("--probe urn:b").empty(), "a plug-in that really crashed is not probed");
    const pr::Record* rb = s.catalog()->find("urn:b", 2);
    check(rb && rb->outcome == pr::Outcome::Blocked, "it stays blocked");
    check(fx.log_lines("--probe urn:c").empty(), "a good entry is kept, not probed");
    check(any_says(notices(s), "could not read the probe's answer"), "the operator is told once");
}

void test_bundles_unreadable() {
    std::printf("bundles_unreadable\n");
    Fixture fx("bundles_unreadable");
    const std::string a = fx.bundle("a.lv2");
    const std::string line = "plugin urn:a " + a + " lv2 1 1 ok";
    fx.set_world({line});
    {
        PluginScanner s(fx.config());
        check(scanned(s) && entry(s, "urn:a"), "the first scan catalogs it");
    }
    fx.set_world({line, "listunreadable bundles"});
    PluginScanner s(fx.config());
    check(scanned(s), "the scan ends");
    check(entry(s, "urn:a") && entry(s, "urn:a")->usable, "no bundle left the catalog for a list nobody could read");
    check(any_says(notices(s), "could not read the list of installed bundles"), "the operator is told why");
    check(slurp(fx.cache).find("urn:a") != std::string::npos, "the cache still holds it");
}

void test_list_unreadable() {
    std::printf("list_unreadable\n");
    Fixture fx("list_unreadable");
    const std::string a = fx.bundle("a.lv2");
    const std::string line = "plugin urn:a " + a + " lv2 1 1 ok";
    fx.set_world({line, "listunreadable plugins"});
    {
        PluginScanner s(fx.config());
        check(scanned(s), "the scan ends");
        check(any_says(notices(s), "could not read the LV2 bundles' list"), "the operator is told why");
        check(!entry(s, "urn:a"), "nothing is catalogued from a list nobody could read");
    }
    fx.set_world({line});
    fx.clear_log();
    PluginScanner s(fx.config());
    check(scanned(s) && !fx.log_lines("--probe urn:a").empty(), "the next start lists and probes it");
    check(entry(s, "urn:a") && entry(s, "urn:a")->usable, "and it loads");
}

std::string strip_categories(std::string text) {
    const std::string cat = "\"categories\":[\"Utility\"]";
    std::size_t n = 0;
    for (std::size_t at; (at = text.find(cat)) != std::string::npos; ++n)
        text.replace(at, cat.size(), "\"categories\":[]");
    check(n > 0, "the cache holds the categories");
    return text;
}

void test_uncategorised() {
    std::printf("uncategorised\n");
    Fixture fx("uncategorised");
    const std::string a = fx.bundle("a.lv2"), b = fx.bundle("b.lv2");
    fx.set_world({"plugin urn:a " + a + " lv2 1 1 ok", "plugin urn:b " + b + " lv2 1 1 ok"});
    {
        PluginScanner s(fx.config());
        check(scanned(s), "the first scan completes");
    }
    const std::string good = slurp(fx.cache);
    std::ofstream(fx.cache, std::ios::trunc) << strip_categories(good);
    fx.clear_log();
    {
        PluginScanner s(fx.config());
        check(scanned(s), "the next start scans");
        check(!fx.log_lines("--probe urn:a").empty() && !fx.log_lines("--probe urn:b").empty(),
              "every uncategorised LV2 plug-in is probed again");
        const api::PluginInfo* ia = entry(s, "urn:a");
        check(ia && ia->categories.size() == 1 && ia->categories[0] == "Utility", "and the client gets its categories");
        check(any_says(notices(s), "without categories"), "the operator is told");
    }
    // A plug-in whose class is only lv2:Plugin, next to a categorised one:
    // the spec was seen, nothing is probed again.
    std::string one = good;
    const std::string cat = "\"categories\":[\"Utility\"]";
    one.replace(one.find(cat), cat.size(), "\"categories\":[]");
    std::ofstream(fx.cache, std::ios::trunc) << one;
    fx.clear_log();
    PluginScanner s(fx.config());
    check(scanned(s), "the third start scans");
    check(fx.log_lines("--probe urn:a").empty() && fx.log_lines("--probe urn:b").empty(),
          "a cache with a categorised LV2 record is kept");
    check(!any_says(notices(s), "without categories"), "and nothing is said");
}

void test_retry() {
    std::printf("retry\n");
    Fixture fx("retry");
    const std::string a = fx.bundle("a.lv2"), b = fx.bundle("b.lv2");
    fx.set_world({"plugin urn:a " + a + " lv2 1 1 crash", "plugin urn:b " + b + " lv2 1 1 ok"});
    PluginScanner s(fx.config());
    check(scanned(s), "the scan ends");
    const pr::Record* r = s.catalog()->find("urn:a", 2);
    check(r && r->outcome == pr::Outcome::Blocked, "the crashing plug-in is refused");
    s.set_blocked("urn:b", "B", true);
    check(until(s, [&] { return s.catalog()->blocked.count("urn:b") != 0; }, 20000), "urn:b is blocked by the operator");

    fx.set_world({"plugin urn:a " + a + " lv2 1 1 ok", "plugin urn:b " + b + " lv2 1 1 ok"});
    fx.clear_log();
    s.forget("urn:a", 2);
    s.forget("urn:b", 2);
    check(until(s, [&] { return !s.catalog()->find("urn:a", 2); }, 20000), "the record of the refused plug-in is forgotten");
    check(s.catalog()->find("urn:b", 2) != nullptr, "the operator's own block is kept");
    s.probe("urn:a", 2);
    check(until(s, [&] { const pr::Record* n = s.catalog()->find("urn:a", 2); return n && n->ok(); }, 20000),
          "the next probe runs and the plug-in loads");
    check(!fx.log_lines("--probe urn:a").empty() && fx.log_lines("--probe urn:b").empty(),
          "only the forgotten plug-in was probed");
}

}  // namespace

int main(int argc, char** argv) {
    for (int i = 1; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--host") g_host = argv[i + 1];
    if (g_host.empty()) {
        std::printf("usage: test_plugin_scan_stale --host FAKE_HOST\n");
        return 2;
    }
    g_host = fs::absolute(g_host).string();
    test_stale_cache();
    test_bundles_unreadable();
    test_list_unreadable();
    test_uncategorised();
    test_retry();
    if (failures) {
        std::printf("test_plugin_scan_stale: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("test_plugin_scan_stale: ok\n");
    return 0;
}
