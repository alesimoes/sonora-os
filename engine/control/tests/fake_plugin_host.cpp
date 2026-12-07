// SPDX-License-Identifier: GPL-3.0-or-later
//
// A stand-in for sonora-plugin-host's scan modes, for the scan worker's
// tests (test_plugin_scanner): --version, --list --json (--bundles-only,
// --format, --only-given) and --probe, answering from a world file instead
// of lilv, so every rule is testable where no plugin SDK is installed.
//
// SONORA_FAKE_HOST_WORLD names the world, one line each:
//   version <the whole --version line>
//   plugin <uri> <bundle> <lv2|vst3> <in> <out> <behaviour> [ms]
//   listfail <bundle> <reason...>          (a VST3 bundle whose scan crashed)
//   bridged <bundle>                       (a VST3 bundle yabridgectl made)
//   wineboot <ms> <ok|fail> [late <ms> [nocreate]]  (what --fake-wineboot does; with
//                                           `late`, system.reg appears only
//                                           when --fake-wineserver-wait ends;
//                                           `nocreate`: it never appears)
//   preset <plugin> <preset id> <behaviour> [ms]   (what --read-preset answers;
//                                           behaviours ok, refuse, crash,
//                                           hang, sleep, garbage, liar (a
//                                           state of another plugin), term
//                                           (ends by SIGTERM), blocked)
//   listunreadable bundles|plugins          (that --list answers, then removes its output file)
//   listgate <path>                         (--list --bundles-only answers only once <path>
//                                           exists: a test orders the walk after a probe)
// behaviours: ok, refuse, crash, hang, sleep (then ok after `ms`), unreadable
// (answers, exits 0, and removes the file its answer went to, so the engine
// cannot read it back, as when the engine has no descriptor left), wine (a
// plugin under Wine: hangs, as the first Wine start does while it creates
// its prefix, unless $WINEPREFIX/system.reg exists; then ok).
// --fake-wineboot stands in for `wineboot --init` (ADR-0017 Y4): after
// `ms` it creates $WINEPREFIX/system.reg and exits 0, or exits 1.
// --fake-wineserver-wait stands in for `wineserver -w`: with `late`, it
// creates system.reg after that many ms, as wineserver's shutdown does.
// SONORA_FAKE_HOST_LOG, if set, gets one line per run, appended:
//   <mode> <args...> pid=<pid> nice=<n> io=<class>
// which is how the tests count probes and check their priority.
#include <unistd.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif
#include <sys/resource.h>
#include <sys/stat.h>

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "sonora/plugin/host_control.h"
#include "sonora/plugin/probe_record.h"

namespace pr = sonora::plugin::probe;

namespace {

struct Plugin {
    std::string uri, bundle, format, behaviour;
    uint32_t in = 1, out = 1, ms = 0;
};

struct World {
    std::string version =
        "sonora-plugin-host layout 1 clock 1 wire 7 probe " + std::to_string(pr::kProbeRecordVersion);
    std::vector<Plugin> plugins;
    struct Preset {
        std::string plugin, id, behaviour;
        uint32_t ms = 0;
    };
    std::vector<Preset> presets;
    std::vector<std::pair<std::string, std::string>> listfail;
    std::set<std::string> bridged;
    uint32_t wineboot_ms = 0;
    bool wineboot_ok = true;
    bool wineboot_late = false;
    uint32_t wineserver_ms = 0;
    bool wineserver_creates = true;
    // "bundles" or "plugins": that --list answers, exits 0 and removes the
    // file the answer went to.
    std::string list_unreadable;
    std::string list_gate;
};

std::string prefix_marker() {
    const char* p = std::getenv("WINEPREFIX");
    return p && *p ? std::string(p) + "/system.reg" : std::string();
}

bool prefix_exists() {
    const std::string m = prefix_marker();
    return !m.empty() && std::ifstream(m).good();
}

World read_world() {
    World w;
    const char* path = std::getenv("SONORA_FAKE_HOST_WORLD");
    if (!path) return w;
    std::ifstream f(path);
    for (std::string line; std::getline(f, line);) {
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        if (kind == "version") {
            std::getline(in, w.version);
            while (!w.version.empty() && w.version.front() == ' ') w.version.erase(0, 1);
        } else if (kind == "plugin") {
            Plugin p;
            in >> p.uri >> p.bundle >> p.format >> p.in >> p.out >> p.behaviour >> p.ms;
            w.plugins.push_back(p);
        } else if (kind == "preset") {
            World::Preset p;
            in >> p.plugin >> p.id >> p.behaviour >> p.ms;
            w.presets.push_back(p);
        } else if (kind == "listfail") {
            std::string b, reason;
            in >> b;
            std::getline(in, reason);
            while (!reason.empty() && reason.front() == ' ') reason.erase(0, 1);
            w.listfail.emplace_back(b, reason);
        } else if (kind == "listunreadable") {
            in >> w.list_unreadable;
        } else if (kind == "listgate") {
            in >> w.list_gate;
        } else if (kind == "bridged") {
            std::string b;
            in >> b;
            w.bridged.insert(b);
        } else if (kind == "wineboot") {
            std::string how;
            in >> w.wineboot_ms >> how;
            w.wineboot_ok = how != "fail";
            std::string late;
            if (in >> late && late == "late") {
                w.wineboot_late = true;
                in >> w.wineserver_ms;
                std::string never;
                if (in >> never && never == "nocreate") w.wineserver_creates = false;
            }
        }
    }
    return w;
}

void log_run(int argc, char** argv) {
    const char* path = std::getenv("SONORA_FAKE_HOST_LOG");
    if (!path) return;
    std::string line;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--engine-pid") {
            ++i;
            continue;
        }
        line += (line.empty() ? "" : " ") + a;
    }
    int io = -1;
#ifdef __linux__
    io = int(::syscall(SYS_ioprio_get, 1, 0) >> 13);
#endif
    line += " pid=" + std::to_string(::getpid()) + " nice=" + std::to_string(::getpriority(PRIO_PROCESS, 0)) +
            " io=" + std::to_string(io) + "\n";
    // One write, O_APPEND: lines from concurrent probes do not interleave.
    if (std::FILE* f = std::fopen(path, "a")) {
        std::fputs(line.c_str(), f);
        std::fclose(f);
    }
}

// What an engine with no descriptor left sees: the answer was written, and
// the file it went to cannot be opened.
void unlink_stdout() {
    std::fflush(stdout);
    char path[4096] = {};
    const ssize_t n = ::readlink("/proc/self/fd/1", path, sizeof(path) - 1);
    if (n > 0) ::unlink(path);
}

std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) o += (c == '"' || c == '\\') ? std::string("\\") + c : std::string(1, c);
    return o;
}

// --read-preset BUNDLE PRESET --plugin ID (ADR-0029 §5), as the world says.
int answer_preset(const World& w, const std::string& bundle, const std::string& plugin, const std::string& id) {
    pr::PresetRead r;
    r.plugin = plugin;
    r.preset = id;
    const World::Preset* found = nullptr;
    for (const World::Preset& p : w.presets)
        if (p.plugin == plugin && p.id == id) found = &p;
    const auto say = [&](pr::Outcome o, const std::string& why) {
        r.outcome = o;
        r.reason = o == pr::Outcome::Ok ? std::string() : why;
        const std::string out = pr::encode_preset_read(r);
        std::fwrite(out.data(), 1, out.size(), stdout);
        return o == pr::Outcome::Ok ? 0 : 5;
    };
    if (!found) return say(pr::Outcome::NotInstalled, "no such preset in " + bundle);
    const std::string& b = found->behaviour;
    if (b == "crash") ::kill(::getpid(), SIGKILL);
    if (b == "term") ::kill(::getpid(), SIGTERM);
    if (b == "hang")
        for (;;) std::this_thread::sleep_for(std::chrono::seconds(1));
    if (b == "sleep") std::this_thread::sleep_for(std::chrono::milliseconds(found->ms));
    if (b == "garbage") {
        std::printf("not a preset\n");
        return 0;
    }
    if (b == "refuse") return say(pr::Outcome::Refused, "the plugin refused it");
    if (b == "blocked") return say(pr::Outcome::Blocked, "a host may not say this");
    namespace pc = sonora::plugin::control;
    pc::StateBlob blob;
    const bool vst3 = plugin.rfind("vst3:", 0) == 0;
    blob.format = vst3 ? pc::Format::Vst3 : pc::Format::Lv2;
    blob.id = b == "liar" ? std::string("urn:someone:else") : vst3 ? plugin.substr(5) : plugin;
    blob.sections = {"state of " + id};
    std::string e;
    pc::encode_state_blob(blob, r.state, e);
    r.name = "Fake " + id;
    r.params = {{"gain", -6.f}};
    return say(pr::Outcome::Ok, "");
}

}  // namespace

int main(int argc, char** argv) {
    // A "crash" below must not leave a core file in the build tree.
    struct rlimit no_core {};
    ::setrlimit(RLIMIT_CORE, &no_core);
    log_run(argc, argv);
    const World w = read_world();
    bool list = false, bundles_only = false, only_given = false, version = false, wineboot = false, wineserver_wait = false;
    std::string format, probe, read_bundle, read_preset, read_plugin;
    uint32_t channels = 0;
    std::set<std::string> given;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--version") version = true;
        else if (a == "--fake-wineboot") wineboot = true;
        else if (a == "--fake-wineserver-wait") wineserver_wait = true;
        else if (a == "--list") list = true;
        else if (a == "--bundles-only") bundles_only = true;
        else if (a == "--only-given") only_given = true;
        else if (a == "--format" && i + 1 < argc) format = argv[++i];
        else if (a == "--probe" && i + 1 < argc) probe = argv[++i];
        else if (a == "--channels" && i + 1 < argc) channels = uint32_t(std::atoi(argv[++i]));
        else if (a == "--bundle" && i + 1 < argc) given.insert(argv[++i]);
        else if (a == "--engine-pid" && i + 1 < argc) ++i;
        else if (a == "--read-preset" && i + 2 < argc) {
            read_bundle = argv[++i];
            read_preset = argv[++i];
        } else if (a == "--plugin" && i + 1 < argc) read_plugin = argv[++i];
    }
    if (!read_preset.empty()) return answer_preset(w, read_bundle, read_plugin, read_preset);
    if (version) {
        std::printf("%s\n", w.version.c_str());
        return 0;
    }
    if (wineboot) {
        std::this_thread::sleep_for(std::chrono::milliseconds(w.wineboot_ms));
        const std::string m = prefix_marker();
        if (!w.wineboot_ok || m.empty()) return 1;
        const std::string dir = m.substr(0, m.rfind('/'));
        ::mkdir(dir.c_str(), 0755);
        if (!w.wineboot_late) std::ofstream(m) << "WINE REGISTRY Version 2\n";
        return 0;
    }
    if (wineserver_wait) {
        std::this_thread::sleep_for(std::chrono::milliseconds(w.wineserver_ms));
        const std::string m = prefix_marker();
        if (m.empty()) return 1;
        if (w.wineboot_late && w.wineserver_creates) std::ofstream(m) << "WINE REGISTRY Version 2\n";
        return 0;
    }
    if (list) {
        // An event the test makes, not a delay: the scanner's own list
        // timeout ends a gate that never opens.
        if (bundles_only && !w.list_gate.empty())
            while (!std::ifstream(w.list_gate).good()) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        std::set<std::string> seen;
        for (const Plugin& p : w.plugins) {
            if (!format.empty() && p.format != format) continue;
            if (only_given && p.format == "vst3" && !given.count(p.bundle)) continue;
            if (bundles_only) {
                if (!seen.insert(p.bundle).second) continue;
                // As the host writes it: "bridge" only on a bridged line.
                if (w.bridged.count(p.bundle))
                    std::printf("{\"bundle\":\"%s\",\"format\":\"%s\",\"bridge\":\"yabridge\"}\n",
                                esc(p.bundle).c_str(), p.format.c_str());
                else
                    std::printf("{\"bundle\":\"%s\",\"format\":\"%s\"}\n", esc(p.bundle).c_str(), p.format.c_str());
                continue;
            }
            bool failed = false;
            for (const auto& [b, why] : w.listfail) failed = failed || b == p.bundle;
            if (failed) continue;
            std::printf("{\"uri\":\"%s\",\"format\":\"%s\",\"name\":\"%s\",\"audio_in\":%u,\"audio_out\":%u,"
                        "\"usable\":true,\"bundle\":\"%s\",\"ports\":[]}\n",
                        esc(p.uri).c_str(), p.format.c_str(), esc(p.uri).c_str(), p.in, p.out, esc(p.bundle).c_str());
        }
        if (!bundles_only && (format.empty() || format == "vst3"))
            for (const auto& [b, why] : w.listfail)
                if (!only_given || given.count(b))
                    std::printf("{\"bundle\":\"%s\",\"format\":\"vst3\",\"usable\":false,\"reason\":\"%s\"}\n",
                                esc(b).c_str(), esc(why).c_str());
        if (w.list_unreadable == (bundles_only ? "bundles" : "plugins")) unlink_stdout();
        return 0;
    }
    if (probe.empty()) return 2;
    pr::Record r;
    r.host = w.version;
    r.uri = probe;
    r.format = probe.rfind("vst3:", 0) == 0 ? "vst3" : "lv2";
    r.channels = channels;
    r.sample_rate = 48000;
    const Plugin* found = nullptr;
    for (const Plugin& p : w.plugins)
        if (p.uri == probe) found = &p;
    if (!found) {
        r.outcome = pr::Outcome::NotInstalled;
        r.reason = "not installed";
        std::printf("%s\n", pr::encode(r).c_str());
        return 5;
    }
    r.bundle = found->bundle;
    if (w.bridged.count(found->bundle) && r.format == "vst3") r.bridge = "yabridge";
    r.name = "Fake " + found->uri;
    r.vendor = "Sonora tests";
    r.version = "1.0";
    r.categories = {"Utility"};
    r.audio_in = found->in;
    r.audio_out = found->out;
    pr::Param g;
    g.key = "gain";
    g.symbol = "gain";
    g.name = "Gain";
    g.min = -90.f;
    g.max = 24.f;
    g.default_value = 0.f;
    g.flags = pr::kParamAutomatable;
    g.unit = "dB";
    r.params = {g};
    // SIGKILL, not SIGSEGV: a sanitizer build catches SIGSEGV and exits
    // with a code instead, which is not what a crashing plugin looks like.
    if (found->behaviour == "crash") ::kill(::getpid(), SIGKILL);
    if (found->behaviour == "hang" || (found->behaviour == "wine" && !prefix_exists()))
        for (;;) std::this_thread::sleep_for(std::chrono::seconds(1));
    if (found->behaviour == "sleep") std::this_thread::sleep_for(std::chrono::milliseconds(found->ms));
    if (found->behaviour == "refuse") {
        r.outcome = pr::Outcome::Refused;
        r.reason = "it wrote outside its buffers";
        std::printf("%s\n", pr::encode(r).c_str());
        return 5;
    }
    const bool fits = (r.audio_in == channels && r.audio_out == channels) || (r.audio_in == 1 && r.audio_out == 1);
    if (!fits) {
        r.outcome = pr::Outcome::Refused;
        r.reason = "it declares " + std::to_string(r.audio_in) + " in / " + std::to_string(r.audio_out) +
                   " out; the chain carries " + std::to_string(channels) + " channels";
        std::printf("%s\n", pr::encode(r).c_str());
        return 5;
    }
    r.outcome = pr::Outcome::Ok;
    r.replicas = r.audio_in == channels ? 1 : channels;
    std::printf("%s\n", pr::encode(r).c_str());
    if (found->behaviour == "unreadable") {
        unlink_stdout();
    }
    return 0;
}
