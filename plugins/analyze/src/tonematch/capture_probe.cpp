// SPDX-License-Identifier: GPL-3.0-or-later
#include "capture_probe.h"

#include <filesystem>
#include <fstream>
#include <sstream>

#include "sonora/ampcab/capture_card.h"
#include "sonora/json/json.h"

namespace sonora::analyze::tonematch {
namespace {

bool read_text(const std::filesystem::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

}  // namespace

bool amp_captures_installed(const std::string& captures_dir, const std::string& cards_dir) {
    namespace fs = std::filesystem;
    std::string text;
    if (!read_text(fs::path(captures_dir) / "manifest.json", text)) return false;
    json::Value root;
    json::Error err;
    if (!json::parse(text, root, err) || !root.is_object()) return false;
    const json::Value* entries = root.find("entries");
    if (!entries || !entries->is_array()) return false;
    for (const json::Value& e : entries->items()) {
        const json::Value* id = e.is_object() ? e.find("id") : nullptr;
        std::string md;
        // The id names a file: nothing that could leave the cards directory.
        if (!id || !id->is_string() || id->text().find_first_of("/\\.") != std::string::npos) continue;
        if (!read_text(fs::path(cards_dir) / (id->text() + ".md"), md)) continue;
        ampcab::CaptureCard card;
        if (ampcab::parse_card(md, card).empty() && card.kind == ampcab::CardKind::capture) return true;
    }
    return false;
}

}  // namespace sonora::analyze::tonematch
