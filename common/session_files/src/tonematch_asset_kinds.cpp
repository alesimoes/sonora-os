// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match asset names, references and card licences
// (tonematch_asset_kinds.h).
#include "sonora/session_files/tonematch_asset_kinds.h"

#include <cstddef>

namespace sonora::session_files {

namespace {

constexpr std::size_t kShaLength = 64;
constexpr std::string_view kPathPrefix = "assets/tonematch/";
constexpr ToneMatchAssetKind kKinds[] = {ToneMatchAssetKind::Model, ToneMatchAssetKind::Card,
                                         ToneMatchAssetKind::Voice, ToneMatchAssetKind::VoiceRender};

bool is_hex64(std::string_view s) {
    if (s.size() != kShaLength) return false;
    for (const char c : s) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

void skip_space(const std::string& s, std::size_t& i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
}

// The string value after the quoted key that ends at `i`. The card is the
// plugin's canonical JSON (sonora::json::write): no escape can appear in
// the keys or the licence values it may hold.
bool value_after(const std::string& text, std::size_t i, std::string& out) {
    skip_space(text, i);
    if (i >= text.size() || text[i] != ':') return false;
    ++i;
    skip_space(text, i);
    if (i >= text.size() || text[i] != '"') return false;
    const std::size_t end = text.find('"', i + 1);
    if (end == std::string::npos) return false;
    out = text.substr(i + 1, end - i - 1);
    return true;
}

// Calls `f(parsed, value)` for every `"<key>":` in the text. The closing
// quote keeps "licence" from matching "licence_label".
template <typename F>
bool each_value(const std::string& text, const std::string& key, F&& f) {
    const std::string quoted = "\"" + key + "\"";
    bool any = false;
    for (std::size_t at = text.find(quoted); at != std::string::npos; at = text.find(quoted, at + 1)) {
        any = true;
        std::string v;
        const bool ok = value_after(text, at + quoted.size(), v);
        f(ok, v);
    }
    return any;
}

// The separator licences ADR-0325 treats as NC (ampcab's list, plus
// "unclear", which ADR-0011 §4.6 excludes too).
bool licence_non_commercial(const std::string& licence) {
    return licence.empty() || licence.find("-NC") != std::string::npos || licence == "research-only" ||
           licence == "unclear" || licence == "personal_non_commercial";
}

}  // namespace

std::string_view tonematch_asset_suffix(ToneMatchAssetKind kind) {
    switch (kind) {
        case ToneMatchAssetKind::Model: return ".nam";
        case ToneMatchAssetKind::Card: return ".card.json";
        case ToneMatchAssetKind::Voice: return ".voice.json";
        case ToneMatchAssetKind::VoiceRender: return ".wav";
    }
    return ".nam";
}

bool tonematch_asset_kind(std::string_view name, ToneMatchAssetKind* kind, std::string* sha) {
    if (name.size() <= kShaLength || !is_hex64(name.substr(0, kShaLength))) return false;
    const std::string_view tail = name.substr(kShaLength);
    for (const ToneMatchAssetKind k : kKinds) {
        if (tail != tonematch_asset_suffix(k)) continue;
        if (kind != nullptr) *kind = k;
        if (sha != nullptr) sha->assign(name.substr(0, kShaLength));
        return true;
    }
    return false;
}

std::set<std::string> tonematch_referenced_files(std::string_view state) {
    std::set<std::string> out;
    for (std::size_t at = state.find(kPathPrefix); at != std::string_view::npos;
         at = state.find(kPathPrefix, at + 1)) {
        const std::size_t start = at + kPathPrefix.size();
        if (start + kShaLength > state.size()) break;
        const std::string_view hex = state.substr(start, kShaLength);
        if (!is_hex64(hex)) continue;
        const std::string_view rest = state.substr(start + kShaLength);
        // No hashed suffix is a prefix of another, so at most one matches.
        for (const ToneMatchAssetKind k : kKinds) {
            const std::string_view suffix = tonematch_asset_suffix(k);
            if (tonematch_asset_hashed(k) && rest.substr(0, suffix.size()) == suffix) {
                out.emplace(std::string(hex) + std::string(suffix));
            }
        }
    }
    return out;
}

bool tonematch_card_non_commercial(const std::string& card) {
    bool nc = false;
    const bool labelled = each_value(card, "licence_label", [&](bool ok, const std::string& v) {
        if (!ok || v != "distributable") nc = true;
    });
    each_value(card, "licence", [&](bool ok, const std::string& v) {
        if (!ok || licence_non_commercial(v)) nc = true;
    });
    return nc || !labelled;
}

}  // namespace sonora::session_files
