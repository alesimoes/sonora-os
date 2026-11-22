// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reading a Timbre session asset (asset_read.h).
#include "asset_read.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>

#include "sonora/json/json.h"
#include "sonora/sha256.h"

namespace sonora::native::tonematch_drum {

namespace {

namespace fs = std::filesystem;
namespace tmc = ::sonora::tonematch;

bool read_bytes(const fs::path& p, std::string& bytes, std::string& error) {
    std::error_code ec;
    const auto size = fs::file_size(p, ec);
    if (ec) {
        error = p.filename().string() + " is missing";
        return false;
    }
    if (size > kMaxTimbreBytes) {
        error = p.filename().string() + " is " + std::to_string(size) + " bytes, over the " +
                std::to_string(kMaxTimbreBytes) + " a Timbre model may be";
        return false;
    }
    std::ifstream f(p, std::ios::binary);
    if (!f) {
        error = p.filename().string() + " cannot be opened";
        return false;
    }
    bytes.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

// The bytes, checked against `sha`, parsed, and of `want_arch` ("WaveNet"
// or "LSTM"; empty = either).
bool read_model(const fs::path& p, const std::string& sha, const char* want_arch, ampcab::NamModel& out,
                std::string& error) {
    std::string bytes;
    if (!read_bytes(p, bytes, error)) return false;
    if (sha256_hex(bytes) != sha) {
        error = p.filename().string() + " does not match its sha256 (corrupt or replaced)";
        return false;
    }
    std::string why;
    if (!ampcab::parse_nam(bytes, &out, &why)) {
        error = p.filename().string() + ": " + why;
        return false;
    }
    if (want_arch != nullptr && *want_arch != '\0' && out.architecture != want_arch) {
        error = p.filename().string() + " is a " + out.architecture + ", the state says " + want_arch;
        return false;
    }
    return true;
}

const char* nam_architecture(tmc::Architecture a) noexcept {
    return a == tmc::Architecture::Lstm ? "LSTM" : "WaveNet";
}

// The eco variant beside a model, or null; never an error.
std::shared_ptr<const ampcab::NamModel> read_eco(const fs::path& dir, const std::string& eco_sha) {
    if (!tmc::is_sha256(eco_sha)) return nullptr;
    auto eco = std::make_shared<ampcab::NamModel>();
    std::string ignored;
    // The eco variant is always the LSTM (plan §3.1: "eco LSTM 1x16 always
    // produced"); a WaveNet there would not be cheaper.
    if (!read_model(dir / (eco_sha + ".nam"), eco_sha, "LSTM", *eco, ignored)) return nullptr;
    return eco;
}

std::string eco_from_card(const fs::path& card) {
    std::string bytes, ignored;
    if (!read_bytes(card, bytes, ignored)) return {};
    json::Value root;
    json::Error err;
    if (!json::parse(bytes, root, err) || !root.is_object()) return {};
    const json::Value* block = root.find("tonematch");
    const json::Value* eco = block != nullptr && block->is_object() ? block->find("eco_variant_sha256") : nullptr;
    return eco != nullptr && eco->is_string() ? eco->text() : std::string();
}

}  // namespace

bool read_timbre_asset(const tmc::ToneModelAsset& asset, const std::string& session_dir, TimbreFiles& out,
                       std::string& error) {
    const std::vector<std::string> refusals = tmc::validate_asset(asset);
    if (!refusals.empty()) {
        error = refusals.front();
        return false;
    }
    const fs::path path = fs::path(session_dir) / asset.relative_path;
    auto model = std::make_shared<ampcab::NamModel>();
    if (!read_model(path, asset.sha256, nam_architecture(asset.architecture), *model, error)) return false;
    out.feather = std::move(model);
    out.eco = asset.eco_sha256.empty() ? nullptr : read_eco(path.parent_path(), asset.eco_sha256);
    return true;
}

bool read_timbre_file(const std::string& nam_path, TimbreFiles& out, std::string& error) {
    const fs::path path(nam_path);
    const std::string sha = path.stem().string();
    if (path.extension() != ".nam" || !tmc::is_sha256(sha)) {
        error = path.filename().string() + " is not a session asset (<sha256>.nam)";
        return false;
    }
    auto model = std::make_shared<ampcab::NamModel>();
    if (!read_model(path, sha, nullptr, *model, error)) return false;
    out.feather = std::move(model);
    out.eco = read_eco(path.parent_path(), eco_from_card(path.parent_path() / (sha + ".card.json")));
    return true;
}

}  // namespace sonora::native::tonematch_drum
