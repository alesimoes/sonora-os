// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_mix_balance/mix_balance_targets.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>

#include "sonora/analyze/mix_balance_target.h"
#include "sonora/platform/process.h"

namespace sonora::ui_mix_balance {

TargetSource load_target_table() {
    namespace fs = std::filesystem;
    TargetSource out;
    std::string path;
    if (const char* env = std::getenv("SONORA_MIX_TARGETS"); env && *env) path = env;
    else if (const std::string dir = platform::executable_dir(); !dir.empty())
        path = (fs::path(dir) / "mix_targets.json").string();
    std::error_code ec;
    if (path.empty() || !fs::exists(path, ec)) return out;
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    json::Value root;
    std::string error;
    auto table = std::make_shared<analyze::MixTargetTable>();
    if (!analyze::tonematch_json::parse_root(ss.str(), root, "mix targets", error) ||
        !analyze::parse_mix_targets(root, *table, error))
        return out;
    out.loaded = true;
    out.provisional = table->provisional;
    out.lookup = [table](const std::string& target, analyze::MixBandArray& a) {
        analyze::MixGenre g;
        if (!analyze::parse_mix_genre(target, g) || g == analyze::MixGenre::Auto) return false;
        const analyze::MixTargetCurve* curve = table->find(g);
        if (!curve) return false;
        a = curve->spectrum_db;
        return true;
    };
    return out;
}

}  // namespace sonora::ui_mix_balance
