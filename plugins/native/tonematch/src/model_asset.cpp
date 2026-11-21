// SPDX-License-Identifier: GPL-3.0-or-later
//
// The model asset's naming and checks (model_asset.h, ADR-0323 §2).
#include "sonora/tonematch/model_asset.h"

namespace sonora::tonematch {

const char* architecture_name(Architecture a) noexcept {
    switch (a) {
    case Architecture::WaveNetFeather: return "wavenet_feather";
    case Architecture::Lstm: return "lstm";
    }
    return "wavenet_feather";
}

bool parse_architecture(std::string_view s, Architecture& out) noexcept {
    for (Architecture a : {Architecture::WaveNetFeather, Architecture::Lstm})
        if (s == architecture_name(a)) {
            out = a;
            return true;
        }
    return false;
}

bool is_sha256(std::string_view s) noexcept {
    if (s.size() != 64) return false;
    for (const char c : s)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}

namespace {

std::string asset_path(std::string_view sha, const char* ext) {
    if (!is_sha256(sha)) return {};
    std::string p = kAssetDir;
    p += '/';
    p.append(sha.data(), sha.size());
    p += ext;
    return p;
}

}  // namespace

std::string model_relative_path(std::string_view sha) { return asset_path(sha, ".nam"); }
std::string card_relative_path(std::string_view sha) { return asset_path(sha, ".card.json"); }

std::vector<std::string> validate_asset(const ToneModelAsset& a) {
    std::vector<std::string> r;
    if (!is_sha256(a.sha256))
        r.push_back("model sha256 is not 64 lower-case hex");
    else if (a.relative_path != model_relative_path(a.sha256))
        r.push_back("model path is not assets/tonematch/<sha256>.nam");
    if (!a.eco_sha256.empty() || !a.eco_relative_path.empty()) {
        if (!is_sha256(a.eco_sha256))
            r.push_back("eco sha256 is not 64 lower-case hex");
        else if (a.eco_relative_path != model_relative_path(a.eco_sha256))
            r.push_back("eco path is not assets/tonematch/<sha256>.nam");
        else if (a.eco_sha256 == a.sha256)
            r.push_back("eco variant is the model itself");
    }
    return r;
}

bool operator==(const ToneModelAsset& a, const ToneModelAsset& b) {
    return a.sha256 == b.sha256 && a.relative_path == b.relative_path &&
           a.architecture == b.architecture && a.eco_sha256 == b.eco_sha256 &&
           a.eco_relative_path == b.eco_relative_path;
}

}  // namespace sonora::tonematch
