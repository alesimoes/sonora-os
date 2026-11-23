// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/plugin_scan_files.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>

#include "sonora/plugin_block_list.h"

namespace sonora {

namespace pr = plugin::probe;

bool read_file_checked(const std::string& path, std::string& out, std::string& error) {
    errno = 0;
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        error = std::strerror(errno ? errno : EIO);
        return false;
    }
    char buf[4096];
    for (std::size_t n; (n = std::fread(buf, 1, sizeof(buf), f)) > 0;) out.append(buf, n);
    const bool failed = std::ferror(f) != 0;
    std::fclose(f);
    if (failed) error = "a read error";
    return !failed;
}

bool is_unreadable_answer_record(const pr::Record& r) {
    return r.outcome == pr::Outcome::Blocked && r.reason == "its probe exited with code 0 without an answer";
}

std::size_t drop_unreadable_answers(PluginCatalogCache& cache) {
    std::size_t found = 0;
    for (auto it = cache.bundles.begin(); it != cache.bundles.end();) {
        const std::size_t n = static_cast<std::size_t>(
            std::count_if(it->second.plugins.begin(), it->second.plugins.end(), is_unreadable_answer_record));
        found += n;
        it = n ? cache.bundles.erase(it) : std::next(it);
    }
    return found;
}

namespace {

bool usable_lv2(const pr::Record& r) { return r.outcome == pr::Outcome::Ok && r.format == "lv2"; }

bool uncategorised_lv2(const pr::Record& r) { return usable_lv2(r) && r.categories.empty(); }

}  // namespace

std::size_t drop_uncategorised_lv2(PluginCatalogCache& cache) {
    for (const auto& [path, b] : cache.bundles)
        for (const pr::Record& r : b.plugins)
            if (usable_lv2(r) && !r.categories.empty()) return 0;
    std::size_t found = 0;
    for (auto it = cache.bundles.begin(); it != cache.bundles.end();) {
        const std::size_t n = static_cast<std::size_t>(
            std::count_if(it->second.plugins.begin(), it->second.plugins.end(), uncategorised_lv2));
        found += n;
        it = n ? cache.bundles.erase(it) : std::next(it);
    }
    return found;
}

bool forget_probe_record(PluginCatalogCache& cache, std::map<std::pair<std::string, uint16_t>, pr::Record>& run_only,
                         const std::string& uri, uint16_t channels, std::string& bundle) {
    const auto mine = [&](const pr::Record& r) {
        const bool theirs = r.outcome == pr::Outcome::Blocked &&
                            (r.reason == kBlockedByOperator || r.reason == kBlockedByOperatorLegacy);
        return r.uri == uri && r.channels == channels && !theirs;
    };
    bool forgot = run_only.count({uri, channels}) && mine(run_only[{uri, channels}]);
    if (forgot) run_only.erase({uri, channels});
    for (auto& [path, b] : cache.bundles) {
        const auto end = std::remove_if(b.plugins.begin(), b.plugins.end(), mine);
        if (end != b.plugins.end()) {
            forgot = true;
            bundle = path;
        }
        b.plugins.erase(end, b.plugins.end());
    }
    return forgot;
}

}  // namespace sonora
