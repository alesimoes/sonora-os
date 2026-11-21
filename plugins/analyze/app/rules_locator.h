// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the mastering rule table (ADR-0172) is read from, for every command
// that needs it (mastering, master). Shared so both look in the same places.
#pragma once

#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include "sonora/analyze/mastering_rules.h"

namespace sonora::analyze::app {

// Where the rule table is read from (ADR-0172): SONORA_ANALYZE_RULES if set
// else next to the binary (the build tree: data/) or in the installed layout
// (../share/sonora/analyze/). No built-in copy: a file that is not found is an
// error naming every path tried.
inline bool load_rules(sonora::analyze::MasteringRules& rules, std::string& error) {
    namespace fs = std::filesystem;
    std::vector<fs::path> tried;
    if (const char* env = std::getenv("SONORA_ANALYZE_RULES"); env != nullptr && *env != '\0') {
        return sonora::analyze::load_mastering_rules(env, rules, error);  // an explicit path is not searched for
    } else {
        std::error_code ec;
        const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
        if (!ec) {
            tried.push_back(exe.parent_path() / "data" / "mastering_rules.json");
            tried.push_back(exe.parent_path().parent_path() / "share" / "sonora" / "analyze" / "mastering_rules.json");
        }
    }
    for (const fs::path& p : tried) {
        std::error_code ec;
        if (fs::exists(p, ec)) return sonora::analyze::load_mastering_rules(p.string(), rules, error);
    }
    error = "mastering rules: mastering_rules.json not found (looked in:";
    for (const fs::path& p : tried) error += " " + p.string();
    error += "); set SONORA_ANALYZE_RULES or reinstall";
    return false;
}


}  // namespace sonora::analyze::app
