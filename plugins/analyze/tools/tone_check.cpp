// SPDX-License-Identifier: GPL-3.0-or-later
#include "tone_check.h"

#include <filesystem>
#include <fstream>
#include <sstream>

#include "sonora/ampcab/capture_card.h"
#include "sonora/analyze/tone_profile.h"
#include "sonora/sha256.h"

namespace sonora::analyze {
namespace {

namespace fs = std::filesystem;

bool read_file(const fs::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

// 0 fresh, 1 failed, 2 not installed (same rule as the generator).
int check_one(const ToneCheckPaths& paths, const std::string& id, std::string& error) {
    std::string md;
    if (!tone_detail::is_card_id(id) || !read_file(fs::path(paths.cards) / (id + ".md"), md)) {
        error = "capture " + id + ": its card is missing";
        return 1;
    }
    sonora::ampcab::CaptureCard card;
    const auto refusals = sonora::ampcab::parse_card(md, card);
    if (!refusals.empty()) {
        error = "capture " + id + ": " + refusals.front();
        return 1;
    }
    if (card.kind != sonora::ampcab::CardKind::capture) return 2;
    std::error_code ec;
    if (!fs::exists(fs::path(paths.captures) / card.file.name, ec)) return 2;

    std::string text;
    if (!read_file(fs::path(paths.profiles) / (id + ".json"), text)) {
        error = "capture " + id + ": its profile is missing (run ampcab-tone-profile)";
        return 1;
    }
    CaptureProfile p;
    if (!parse_profile(text, p, error)) {
        error = "capture " + id + ": " + error;
        return 1;
    }
    std::string ir_md;
    if (!p.ir_id.empty() &&
        (!tone_detail::is_card_id(p.ir_id) || !read_file(fs::path(paths.cards) / (p.ir_id + ".md"), ir_md))) {
        error = "capture " + id + ": the card of IR '" + p.ir_id + "' is missing";
        return 1;
    }
    const std::string ir_sha = p.ir_id.empty() ? std::string() : sonora::sha256_hex(ir_md);
    if (!check_fresh(p, sonora::sha256_hex(md), ir_sha, error)) {
        error = "capture " + id + ": " + error;
        return 1;
    }
    return 0;
}

}  // namespace

int check_tone_profiles(const ToneCheckPaths& paths, const std::vector<std::string>& ids, std::string& error) {
    for (const std::string& id : ids)
        if (check_one(paths, id, error) == 1) return 1;
    return 0;
}

}  // namespace sonora::analyze
