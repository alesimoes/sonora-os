// SPDX-License-Identifier: GPL-3.0-or-later
// The scan worker: Windows plug-ins through yabridge (ADR-0017 Y4).
#include "plugin_scanner_worker.h"

namespace sonora {

// ---- Windows plug-ins (ADR-0017 Y4)

bool PluginScanner::Worker::is_bridged(const std::string& bundle) const {
    if (bundle.empty()) return false;
    if (bridged.count(bundle)) return true;
    const auto it = cache.bundles.find(bundle);
    return it != cache.bundles.end() && std::any_of(it->second.plugins.begin(), it->second.plugins.end(),
                                                    [](const pr::Record& r) { return !r.bridge.empty(); });
}

bool PluginScanner::Worker::wine_preparing() const {
    return std::any_of(jobs.begin(), jobs.end(), [](const auto& j) { return j->kind == Job::Kind::WinePrefix; });
}

// Nothing bridged runs this scan. A changed bridged bundle is left
// unsettled, so the next scan enumerates it again; what an unchanged one
// had cached stays as it was.
void PluginScanner::Worker::wine_unavailable(const std::string& why) {
    wine_failed = "its Wine prefix " + cfg.wine_prefix + " " + why;
    notice("Windows plug-ins (Wine) are not scanned: " + wine_failed);
    for (const std::string& b : bridged) {
        changed_vst3.erase(b);
        settling.erase(b);
    }
}

// Before the enumeration, once per scan: true when the prefix is being
// created, which the enumeration then waits on.
bool PluginScanner::Worker::prepare_wine() {
    if (cfg.wine_prefix.empty() || bridged.empty() || wine_prefix_exists()) return false;
    if (cfg.wine_prefix_command.empty()) {
        wine_unavailable("does not exist, and Wine is not installed (no wineboot)");
        return false;
    }
    auto j = std::make_unique<Job>();
    j->kind = Job::Kind::WinePrefix;
    j->out_path = scratch("wine");
    j->timeout_ms = cfg.wine_prefix_timeout_ms;
    j->wine_began_ms = steady_ms();
    if (!spawn(*j, cfg.wine_prefix_command)) {
        wine_unavailable("does not exist, and " + cfg.wine_prefix_command.front() + " could not start");
        return false;
    }
    jobs.push_back(std::move(j));
    return true;
}

void PluginScanner::Worker::finish_wine(Job& j, bool timed_out) {
    std::remove(j.out_path.c_str());
    const std::string& cmd = cfg.wine_prefix_command.front();
    const bool exited_ok = !timed_out && j.child->exited_normally() && j.child->exit_code() == 0;
    if (exited_ok && wine_prefix_exists()) {
        notice("the Wine prefix for Windows plug-ins was created: " + cfg.wine_prefix);
        return;
    }
    // wineboot ends before wineserver has saved the registry: system.reg
    // is written when wineserver shuts down. Wait for it, in the same
    // job style and inside the same deadline, never blocking the loop.
    if (exited_ok && !j.wine_waiting && !cfg.wine_server_wait_command.empty()) {
        const uint64_t spent = steady_ms() - j.wine_began_ms;
        if (spent < cfg.wine_prefix_timeout_ms) {
            auto w = std::make_unique<Job>();
            w->kind = Job::Kind::WinePrefix;
            w->wine_waiting = true;
            w->wine_began_ms = j.wine_began_ms;
            w->out_path = scratch("wine");
            w->timeout_ms = cfg.wine_prefix_timeout_ms - spent;
            if (spawn(*w, cfg.wine_server_wait_command)) {
                jobs.push_back(std::move(w));
                return;
            }
        }
    }
    const uint64_t t = cfg.wine_prefix_timeout_ms;
    if (timed_out)
        wine_unavailable("was not created within " +
                         (t % 1000 == 0 ? std::to_string(t / 1000) + " s" : std::to_string(t) + " ms"));
    else if (exited_ok)
        wine_unavailable("is still missing after " + cmd + (j.wine_waiting ? " and wineserver ended" : " ended"));
    else
        wine_unavailable("could not be created: " + cmd + " " + ended(*j.child));
}

}  // namespace sonora
