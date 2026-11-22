// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_assets.h"

#include <filesystem>
#include <fstream>
#include <sstream>

#include "sonora/json/json.h"
#include "sonora/sha256.h"

namespace sonora::analyze::neural {
namespace {

namespace fs = std::filesystem;
namespace tm = sonora::tonematch;
using json::Value;

bool read_all(const fs::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

// Content-addressed write: skip when the same bytes are there, refuse when
// other bytes are, else write beside and rename.
bool write_once(const fs::path& target, const std::string& bytes, const std::string& expect_sha, std::string& error) {
    std::error_code ec;
    if (fs::exists(target, ec)) {
        std::string held;
        if (!expect_sha.empty() && (!read_all(target, held) || sha256_hex(held) != expect_sha)) {
            error = target.string() + ": a file of that name exists and does not hold its own bytes";
            return false;
        }
        return true;
    }
    const fs::path tmp = target.parent_path() / ("." + target.filename().string() + ".tmp");
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        f.flush();
        if (!f.good()) {
            error = tmp.string() + ": cannot write";
            fs::remove(tmp, ec);
            return false;
        }
    }
    fs::rename(tmp, target, ec);
    if (ec) {
        error = target.string() + ": cannot move into place: " + ec.message();
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

}  // namespace

tm::ToneModelAsset asset_for(const ModelFiles& files) {
    tm::ToneModelAsset a;
    a.sha256 = sha256_hex(files.model_bytes);
    a.relative_path = tm::model_relative_path(a.sha256);
    a.architecture = files.architecture;
    if (!files.eco_bytes.empty()) {
        a.eco_sha256 = sha256_hex(files.eco_bytes);
        a.eco_relative_path = tm::model_relative_path(a.eco_sha256);
    }
    return a;
}

std::string card_text(const tm::ToneModelAsset& asset, const Value& training,
                      const tm::TonematchBlock& block, std::string& error) {
    if (!training.is_object()) {
        error = "card: the trainer's training block is not a JSON object";
        return {};
    }
    Value root = Value::object();
    root.set("schema", Value::integer(1));
    root.set("id", Value::string(asset.sha256));
    root.set("name", Value::string("Tone Match model " + asset.sha256.substr(0, 8)));
    root.set("source", Value::string("trained_by_sonora"));
    Value file = Value::object();
    file.set("name", Value::string(asset.sha256 + ".nam"));
    file.set("sha256", Value::string(asset.sha256));
    file.set("architecture", Value::string(tm::architecture_name(asset.architecture)));
    root.set("file", std::move(file));
    root.set("training", training);
    root.set("tonematch", tm::tonematch_value(block));
    std::string out;
    if (!json::write(root, out, error)) return {};
    return out;
}

bool store_assets(const std::string& session_dir, const tm::ToneModelAsset& asset, const ModelFiles& files,
                  const std::string& card, std::string& error) {
    std::error_code ec;
    if (!fs::is_directory(session_dir, ec)) {
        error = session_dir + ": the session folder does not exist";
        return false;
    }
    const fs::path dir = fs::path(session_dir) / tm::kAssetDir;
    fs::create_directories(dir, ec);
    if (ec) {
        error = dir.string() + ": cannot create: " + ec.message();
        return false;
    }
    if (!write_once(fs::path(session_dir) / asset.relative_path, files.model_bytes, asset.sha256, error)) return false;
    if (!asset.eco_sha256.empty() &&
        !write_once(fs::path(session_dir) / asset.eco_relative_path, files.eco_bytes, asset.eco_sha256, error))
        return false;
    // A card of that name from an earlier fit of the same model stays.
    return write_once(fs::path(session_dir) / tm::card_relative_path(asset.sha256), card, "", error);
}

}  // namespace sonora::analyze::neural
