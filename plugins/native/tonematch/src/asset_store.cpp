// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match asset in the session folder (asset_store.h). Standard
// C++17 only (std::filesystem, fstream): a neutral module (ADR-0008 §1).
#include "sonora/tonematch/asset_store.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <vector>

#include "sonora/ampcab/nam_file.h"
#include "sonora/json/json.h"
#include "sonora/sha256.h"

namespace sonora::tonematch {
namespace fs = std::filesystem;
namespace {

// The `.nam` reader's own cap (nam_file.h): nothing larger is read.
constexpr std::uintmax_t kMaxFileBytes = 64ull << 20;

bool fail(std::string* error, std::string text) {
    if (error != nullptr) *error = std::move(text);
    return false;
}

bool read_bytes(const fs::path& p, std::string& out, std::string* error) {
    std::error_code ec;
    const std::uintmax_t size = fs::file_size(p, ec);
    if (ec) return fail(error, "cannot read " + p.filename().string() + ": " + ec.message());
    if (size > kMaxFileBytes) return fail(error, p.filename().string() + " is over 64 MiB");
    std::ifstream f(p, std::ios::binary);
    if (!f) return fail(error, "cannot open " + p.filename().string());
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    if (f.bad()) return fail(error, "cannot read " + p.filename().string());
    return true;
}

// Temporary name, then rename: a reader never sees half a file. An
// existing file of that content address is left alone.
bool write_once(const fs::path& p, std::string_view bytes, std::string* error) {
    std::error_code ec;
    if (fs::exists(p, ec)) return true;
    fs::path tmp = p;
    tmp += ".partial";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return fail(error, "cannot write " + tmp.filename().string());
        f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        f.flush();
        if (!f) {
            f.close();
            fs::remove(tmp, ec);
            return fail(error, "cannot write " + tmp.filename().string());
        }
    }
    fs::rename(tmp, p, ec);
    if (ec) {
        fs::remove(tmp, ec);
        return fail(error, "cannot rename into " + p.filename().string());
    }
    return true;
}

Architecture architecture_of(const ampcab::NamModel& m) {
    return m.architecture == "LSTM" ? Architecture::Lstm : Architecture::WaveNetFeather;
}

bool parse_card(std::string_view text, TonematchBlock& block, std::string* error) {
    json::Value v;
    json::Error je;
    if (!json::parse(text, v, je)) return fail(error, "card: " + je.message);
    const json::Value* b = v.is_object() ? v.find("tonematch") : nullptr;
    if (b == nullptr) return fail(error, "card: no tonematch block");
    std::vector<std::string> r = read_tonematch(*b, block);
    if (r.empty()) r = validate_tonematch(block);
    if (!r.empty()) return fail(error, "card: " + r.front());
    return true;
}

}  // namespace

std::string resolve(const std::string& session_dir, const std::string& relative_path) {
    return (fs::path(session_dir) / fs::path(relative_path)).lexically_normal().string();
}

bool import_asset(const std::string& session_dir, const ImportRequest& req, ToneModelAsset& out,
                  std::string* error) {
    ampcab::NamModel model, eco;
    std::string err;
    if (!ampcab::parse_nam(req.nam, &model, &err)) return fail(error, "model refused: " + err);
    TonematchBlock block;
    if (!parse_card(req.card, block, error)) return false;
    ToneModelAsset a;
    a.sha256 = sha256_hex(req.nam);
    a.relative_path = model_relative_path(a.sha256);
    a.architecture = architecture_of(model);
    if (!req.eco_nam.empty()) {
        if (!ampcab::parse_nam(req.eco_nam, &eco, &err)) return fail(error, "eco variant refused: " + err);
        a.eco_sha256 = sha256_hex(req.eco_nam);
        a.eco_relative_path = model_relative_path(a.eco_sha256);
        if (block.eco_variant_sha256 != a.eco_sha256)
            return fail(error, "card: eco_variant_sha256 does not name the eco file given");
    } else if (!block.eco_variant_sha256.empty()) {
        return fail(error, "card names an eco variant that was not given");
    }
    const std::vector<std::string> r = validate_asset(a);
    if (!r.empty()) return fail(error, r.front());

    std::error_code ec;
    const fs::path dir = fs::path(session_dir) / kAssetDir;
    fs::create_directories(dir, ec);
    if (ec) return fail(error, "cannot create " + std::string(kAssetDir) + ": " + ec.message());
    if (!write_once(dir / (a.sha256 + ".nam"), req.nam, error)) return false;
    if (!a.eco_sha256.empty() && !write_once(dir / (a.eco_sha256 + ".nam"), req.eco_nam, error)) return false;
    if (!write_once(dir / (a.sha256 + ".card.json"), req.card, error)) return false;
    out = a;
    return true;
}

bool read_model(const std::string& path, std::string_view sha, ampcab::NamModel& out, std::string* error) {
    std::string bytes;
    if (!read_bytes(path, bytes, error)) return false;
    if (sha256_hex(bytes) != sha)
        return fail(error, "model file " + fs::path(path).filename().string() +
                               " does not match its sha256: corrupt or replaced");
    std::string err;
    if (!ampcab::parse_nam(bytes, &out, &err)) return fail(error, "model refused: " + err);
    return true;
}

bool read_asset(const std::string& session_dir, const ToneModelAsset& asset, ampcab::NamModel& model,
                ampcab::NamModel& eco, bool& has_eco, std::string* error) {
    has_eco = false;
    const std::vector<std::string> r = validate_asset(asset);
    if (!r.empty()) return fail(error, r.front());
    if (!read_model(resolve(session_dir, asset.relative_path), asset.sha256, model, error)) return false;
    if (asset.eco_sha256.empty()) return true;
    // A missing or broken eco file leaves the model playable; only the
    // fallback is lost, and status() says the asset has none.
    std::string ignored;
    has_eco = read_model(resolve(session_dir, asset.eco_relative_path), asset.eco_sha256, eco, &ignored);
    return true;
}

AssetFiles asset_files(const std::string& nam_path, const std::string& card_hint, const std::string& eco_hint) {
    AssetFiles out;
    const fs::path p(nam_path);
    const std::string sha = p.stem().string();
    if (p.extension() != ".nam" || !is_sha256(sha)) return out;
    const std::string card_name = sha + ".card.json";
    TonematchBlock block;
    for (const fs::path& c : {p.parent_path() / card_name, fs::path(card_hint)}) {
        std::string card, ignored;
        if (c.filename().string() != card_name || !read_bytes(c, card, &ignored) ||
            !parse_card(card, block, &ignored))
            continue;
        out.card_path = c.string();
        break;
    }
    if (out.card_path.empty() || !is_sha256(block.eco_variant_sha256) || block.eco_variant_sha256 == sha)
        return out;
    out.eco_sha256 = block.eco_variant_sha256;
    const std::string eco_name = out.eco_sha256 + ".nam";
    for (const fs::path& e : {p.parent_path() / eco_name, fs::path(eco_hint)}) {
        std::error_code ec;
        if (e.filename().string() != eco_name || !fs::is_regular_file(e, ec)) continue;
        out.eco_path = e.string();
        break;
    }
    return out;
}

bool asset_from_path(const std::string& nam_path, ToneModelAsset& out, std::string* error) {
    const fs::path p(nam_path);
    if (p.extension() != ".nam") return fail(error, "not a .nam file");
    const std::string sha = p.stem().string();
    if (!is_sha256(sha)) return fail(error, "not a Tone Match asset: the file name is not its sha256");
    ToneModelAsset a;
    a.sha256 = sha;
    a.relative_path = model_relative_path(sha);
    const AssetFiles files = asset_files(nam_path, {}, {});
    if (!files.eco_sha256.empty()) {
        a.eco_sha256 = files.eco_sha256;
        a.eco_relative_path = model_relative_path(a.eco_sha256);
    }
    out = a;
    return true;
}

LicenceLabel asset_licence(const std::string& session_dir, std::string_view sha) {
    std::string card;
    TonematchBlock block;
    std::string ignored;
    const std::string rel = card_relative_path(sha);
    if (rel.empty() || !read_bytes(resolve(session_dir, rel), card, &ignored) || !parse_card(card, block, &ignored))
        return LicenceLabel::PersonalNonCommercial;
    return block.licence_label;
}

bool session_has_nc_asset(const std::string& session_dir) {
    std::error_code ec;
    const fs::path dir = fs::path(session_dir) / kAssetDir;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path& p = it->path();
        if (p.extension() != ".nam") continue;
        const std::string sha = p.stem().string();
        if (!is_sha256(sha)) continue;
        // An eco variant has no card of its own; its model's card speaks.
        if (!fs::exists(dir / (sha + ".card.json"), ec)) continue;
        if (asset_licence(session_dir, sha) == LicenceLabel::PersonalNonCommercial) return true;
    }
    return false;
}

}  // namespace sonora::tonematch
