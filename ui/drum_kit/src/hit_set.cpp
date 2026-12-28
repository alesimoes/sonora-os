// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_drum_kit/hit_set.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <system_error>

namespace sonora::ui_drum_kit {
namespace fs = std::filesystem;

bool HitSet::add(drumkit::Drum drum, const std::string& path, std::string& why) {
    std::vector<std::string>& list = drum == drumkit::Drum::Kick ? kick_ : snare_;
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) {
        why = "the file is not there";
        return false;
    }
    if (std::find(list.begin(), list.end(), path) != list.end()) {
        why = "that file is already in the list";
        return false;
    }
    if (list.size() >= drumkit::kMaxRoundRobins) {
        why = "a drum takes at most " + std::to_string(drumkit::kMaxRoundRobins) + " hits";
        return false;
    }
    list.push_back(path);
    return true;
}

void HitSet::remove(drumkit::Drum drum, std::size_t index) {
    std::vector<std::string>& list = drum == drumkit::Drum::Kick ? kick_ : snare_;
    if (index < list.size()) list.erase(list.begin() + static_cast<std::ptrdiff_t>(index));
}

bool HitSet::build(const std::string& name, drumkit::DrumKit& kit, std::string& changes, std::string& error) const {
    std::vector<drumkit::HitFile> files;
    for (const std::string& p : kick_) files.push_back({p, drumkit::Drum::Kick});
    for (const std::string& p : snare_) files.push_back({p, drumkit::Drum::Snare});
    std::vector<drumkit::HitImportReport> reports;
    if (!drumkit::import_hits(name, "Imported hits", files, kit, reports, error)) return false;
    changes.clear();
    for (const drumkit::HitImportReport& r : reports) {
        std::string what;
        if (r.resampled) what += " resampled";
        if (r.lead_cut_ms > 0.0) what += " start cut " + std::to_string(std::lround(r.lead_cut_ms)) + " ms";
        if (r.tail_cut_ms > 0.0) what += " end cut " + std::to_string(std::lround(r.tail_cut_ms)) + " ms";
        if (what.empty()) continue;
        if (!changes.empty()) changes += "; ";
        changes += fs::path(r.path).filename().string() + ":" + what;
    }
    return true;
}

}  // namespace sonora::ui_drum_kit
