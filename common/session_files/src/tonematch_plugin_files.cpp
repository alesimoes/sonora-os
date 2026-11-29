// SPDX-License-Identifier: GPL-3.0-or-later
// Tone Match models held as plugin files (tonematch_plugin_files.h).
#include "sonora/session_files/tonematch_plugin_files.h"

#include <filesystem>
#include <fstream>
#include <iterator>

#include "sonora/session_files/session_plugin_verify.h"
#include "sonora/session_files/tonematch_asset_kinds.h"

namespace sonora::session_files {

namespace {

namespace fs = std::filesystem;

// A card is a few kB; a larger file under its name is not read.
constexpr std::uintmax_t kMaxCardBytes = std::uintmax_t{1} << 20;

std::string base_name(const std::string& path) {
    const std::size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

bool is_kind(const model::PluginFileRef& f, ToneMatchAssetKind want, std::string& sha) {
    ToneMatchAssetKind kind = ToneMatchAssetKind::Model;
    return tonematch_asset_kind(base_name(f.path), &kind, &sha) && kind == want;
}

bool read_card(const std::string& folder, const model::PluginFileRef& card, std::string& out) {
    // The same checks as any plugin file: inside the folder, no link, the
    // size and digest the session named.
    if (card.bytes > kMaxCardBytes || !plugin_file_on_disk_problem(folder, card).empty()) return false;
    std::ifstream in(fs::path(folder) / card.path, std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

}  // namespace

std::vector<ToneMatchPluginModel> tonematch_plugin_models(const model::Snapshot& document) {
    std::vector<ToneMatchPluginModel> out;
    for (const model::InsertMix& m : document.mix.inserts) {
        if (!m.state) continue;
        for (const model::PluginFileRef& card : m.state->files) {
            ToneMatchPluginModel found;
            if (!is_kind(card, ToneMatchAssetKind::Card, found.sha256)) continue;
            found.card = card;
            for (const model::PluginFileRef& nam : m.state->files) {
                std::string sha;
                if (is_kind(nam, ToneMatchAssetKind::Model, sha) && sha == found.sha256) found.nam = nam;
            }
            out.push_back(std::move(found));
        }
    }
    return out;
}

std::vector<std::string> tonematch_plugin_file_notices(const std::string& folder,
                                                       const model::Snapshot& document) {
    std::vector<std::string> out;
    for (const ToneMatchPluginModel& m : tonematch_plugin_models(document)) {
        const std::string why = m.nam.path.empty() ? "the state names its card and no model file"
                                                   : plugin_file_on_disk_problem(folder, m.nam);
        if (why.empty()) continue;
        out.push_back("Tone Match: the model " + m.sha256.substr(0, 12) + " cannot be used (" + why +
                      "); the plugin passes audio through without it. Open Tone Match, Library tab, and "
                      "apply the tone again, or fit it again");
    }
    return out;
}

bool session_has_nc_plugin_model(const std::string& folder, const model::Snapshot& document) {
    for (const ToneMatchPluginModel& m : tonematch_plugin_models(document)) {
        std::string card;
        if (!read_card(folder, m.card, card) || tonematch_card_non_commercial(card)) return true;
    }
    return false;
}

}  // namespace sonora::session_files
