// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/tone_library.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "sonora/json/json.h"
#include "sonora/sha256.h"
#include "sonora/tonematch/card_tonematch.h"
#include "sonora/tonematch/model_asset.h"
#include "sonora/ui_tone_match/neural_features.h"

namespace sonora::ui_tone_match {

namespace fs = std::filesystem;
namespace tmc = sonora::tonematch;

namespace {

// The reader's own cap (a model is a few MB).
constexpr std::uintmax_t kMaxBytes = 64ull << 20;

bool read_bytes(const fs::path& p, std::string& out) {
    std::error_code ec;
    const std::uintmax_t size = fs::file_size(p, ec);
    if (ec || size > kMaxBytes) return false;
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return !f.bad();
}

// Temporary name, then rename: a reader never sees half a file.
bool write_atomic(const fs::path& p, const std::string& bytes) {
    fs::path tmp = p;
    tmp += ".partial";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        f.flush();
        if (!f) return false;
    }
    std::error_code ec;
    fs::rename(tmp, p, ec);
    if (ec) {
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

std::string str_of(const json::Value& obj, const char* key) {
    const json::Value* v = obj.is_object() ? obj.find(key) : nullptr;
    return v != nullptr && v->is_string() ? v->text() : std::string();
}

struct Card {
    json::Value root;
    tmc::TonematchBlock block;
    bool ok = false;
};

Card read_card(const fs::path& p) {
    Card c;
    std::string text;
    json::Error je;
    if (!read_bytes(p, text) || !json::parse(text, c.root, je) || !c.root.is_object()) return c;
    const json::Value* b = c.root.find("tonematch");
    if (b == nullptr) return c;
    std::vector<std::string> r = tmc::read_tonematch(*b, c.block);
    if (r.empty()) r = tmc::validate_tonematch(c.block);
    c.ok = r.empty();
    return c;
}

std::string short_name(const std::string& sha) { return "Tone " + sha.substr(0, 8); }

const char* mode_text(tmc::Mode m) {
    switch (m) {
    case tmc::Mode::Capture: return "Capture";
    case tmc::Mode::Isolated: return "Isolated";
    case tmc::Mode::Mix: break;
    }
    return "Mix";
}

fs::path assets_dir(const std::string& session) { return fs::path(session) / tmc::kAssetDir; }

bool is_card_file(const fs::path& p, std::string& sha) {
    const std::string name = p.filename().string();
    const std::string suffix = ".card.json";
    if (name.size() != 64 + suffix.size() || name.compare(64, suffix.size(), suffix) != 0) return false;
    sha = name.substr(0, 64);
    return tmc::is_sha256(sha);
}

std::vector<ToneRow> scan_tones(const fs::path& dir) {
    std::vector<ToneRow> rows;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::string sha;
        if (!it->is_regular_file(ec) || !is_card_file(it->path(), sha)) continue;
        ToneRow row;
        row.sha256 = sha;
        const Card c = read_card(it->path());
        row.name = c.ok && !str_of(c.root, "name").empty() ? str_of(c.root, "name") : short_name(sha);
        const bool model_there = fs::is_regular_file(dir / (sha + ".nam"), ec);
        // A card that does not read, or a model that is not there, is damaged:
        // listed so it can be deleted, never used.
        row.damaged = !c.ok || !model_there;
        if (c.ok) {
            row.mode_text = mode_text(c.block.mode);
            row.mode = mode_of(c.block.mode);
            row.badge = make_badge(tier_of(c.block.tier));
            row.nc = c.block.licence_label == tmc::LicenceLabel::PersonalNonCommercial;
            row.date = str_of(c.root, "date");
        } else {
            row.nc = true;  // unclear licence counts as NC (ADR-0011 section 4.6)
        }
        rows.push_back(std::move(row));
    }
    std::sort(rows.begin(), rows.end(), [](const ToneRow& a, const ToneRow& b) {
        return a.date != b.date ? a.date > b.date : a.sha256 < b.sha256;
    });
    return rows;
}

std::string trained_on(const json::Value& card, bool nc) {
    if (nc) return "Personal use only";
    const json::Value* tr = card.find("training");
    const json::Value* ds = tr != nullptr ? tr->find("datasets") : nullptr;
    if (ds != nullptr && ds->is_array())
        for (const json::Value& d : ds->items())
            if (str_of(d, "licence").find("CC BY") != std::string::npos) return "Our renders, CC BY 4.0 inputs";
    return "Our renders";
}

// The trainer's own library (training/base_library): a manifest.json pinning
// each .nam by sha256. The trainer refuses a member whose file is missing or
// whose hash differs, so the window must too, or Match would start a fit that
// ends in a message about a folder the operator never saw.
bool scan_base_manifest(const fs::path& dir, std::vector<BaseModelRow>& rows) {
    std::string text;
    json::Value m;
    json::Error je;
    if (!read_bytes(dir / "manifest.json", text)) return false;
    if (!json::parse(text, m, je) || !m.is_object()) {
        BaseModelRow bad;
        bad.id = bad.name = "manifest.json";
        bad.architecture = "Full";
        bad.damaged = true;
        rows.push_back(std::move(bad));
        return true;
    }
    const json::Value* models = m.find("models");
    if (models == nullptr || !models->is_array()) return true;
    for (const json::Value& e : models->items()) {
        BaseModelRow row;
        row.id = str_of(e, "id");
        row.name = row.id;
        row.architecture = "Full";
        std::string bytes;
        const std::string file = str_of(e, "file");
        // A file name that leaves the folder is damaged, never read.
        const bool plain = !file.empty() && file.find('/') == std::string::npos && file.find("..") == std::string::npos;
        row.damaged = !plain || !read_bytes(dir / file, bytes) || sha256_hex(bytes) != str_of(e, "sha256");
        row.nc = str_of(e, "use") != "distributable";
        row.trained_on = row.nc ? "Personal use only" : "Our renders";
        rows.push_back(std::move(row));
    }
    return true;
}

std::vector<BaseModelRow> scan_base(const fs::path& dir) {
    std::vector<BaseModelRow> rows;
    std::error_code ec;
    if (scan_base_manifest(dir, rows)) {
        std::sort(rows.begin(), rows.end(), [](const BaseModelRow& a, const BaseModelRow& b) { return a.name < b.name; });
        return rows;
    }
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path& p = it->path();
        if (!it->is_regular_file(ec) || p.extension() != ".nam") continue;
        BaseModelRow row;
        row.id = p.stem().string();
        row.name = row.id;
        row.architecture = "Full";
        std::string text, bytes;
        json::Value card;
        json::Error je;
        const fs::path card_path = p.parent_path() / (row.id + ".card.json");
        row.damaged = !read_bytes(card_path, text) || !json::parse(text, card, je) || !card.is_object() ||
                      !read_bytes(p, bytes);
        if (!row.damaged) {
            if (!str_of(card, "name").empty()) row.name = str_of(card, "name");
            const json::Value* cap = card.find("capture");
            if (cap != nullptr && str_of(*cap, "architecture").rfind("lstm", 0) == 0) row.architecture = "Eco";
            const json::Value* file = card.find("file");
            const std::string want = file != nullptr ? str_of(*file, "sha256") : std::string();
            // A model that does not match its card is replaced or corrupt.
            if (!want.empty() && want != sha256_hex(bytes)) row.damaged = true;
            const json::Value* tr = card.find("training");
            const std::string use = tr != nullptr ? str_of(*tr, "use") : std::string();
            // Unclear counts as non-commercial (ADR-0011 section 4.6).
            row.nc = use != tmc::licence_label_name(tmc::LicenceLabel::Distributable);
            row.trained_on = trained_on(card, row.nc);
        }
        rows.push_back(std::move(row));
    }
    std::sort(rows.begin(), rows.end(), [](const BaseModelRow& a, const BaseModelRow& b) { return a.name < b.name; });
    return rows;
}

bool copy_verified(const fs::path& from, const fs::path& to, bool is_model, std::string& why) {
    std::error_code ec;
    if (fs::exists(to, ec)) return true;  // content-addressed: never rewritten
    std::string bytes;
    if (!read_bytes(from, bytes)) {
        why = from.filename().string() + " cannot be read.";
        return false;
    }
    if (is_model && sha256_hex(bytes) != from.stem().string()) {
        why = from.filename().string() + " does not match its checksum: it was not copied.";
        return false;
    }
    if (!write_atomic(to, bytes)) {
        why = "Cannot write " + to.filename().string() + ".";
        return false;
    }
    return true;
}

// The model, its eco variant (when the card names one) and the card.
bool copy_tone(const fs::path& from_dir, const fs::path& to_dir, const std::string& sha, std::string& why) {
    std::error_code ec;
    fs::create_directories(to_dir, ec);
    if (ec) {
        why = "Cannot create " + to_dir.string() + ".";
        return false;
    }
    const Card card = read_card(from_dir / (sha + ".card.json"));
    if (!card.ok) {
        why = "This tone's card is damaged: it was not copied.";
        return false;
    }
    if (!copy_verified(from_dir / (sha + ".nam"), to_dir / (sha + ".nam"), true, why)) return false;
    const std::string& eco = card.block.eco_variant_sha256;
    if (tmc::is_sha256(eco) && fs::exists(from_dir / (eco + ".nam"), ec) &&
        !copy_verified(from_dir / (eco + ".nam"), to_dir / (eco + ".nam"), true, why))
        return false;
    return copy_verified(from_dir / (sha + ".card.json"), to_dir / (sha + ".card.json"), false, why);
}

bool rename_in(const fs::path& dir, const std::string& sha, const std::string& name, std::string& why) {
    if (!valid_tone_name(name, why)) return false;
    if (!tmc::is_sha256(sha)) {
        why = "Not a tone.";
        return false;
    }
    const fs::path p = dir / (sha + ".card.json");
    std::string text;
    json::Value root;
    json::Error je;
    if (!read_bytes(p, text) || !json::parse(text, root, je) || !root.is_object()) {
        why = "This tone's card cannot be read: not renamed.";
        return false;
    }
    if (json::Value* n = root.find("name")) *n = json::Value::string(name);
    else root.set("name", json::Value::string(name));
    std::string out, error;
    if (!json::write(root, out, error) || !write_atomic(p, out)) {
        why = "The card cannot be written: not renamed.";
        return false;
    }
    return true;
}

bool delete_in(const fs::path& dir, const std::string& sha, std::string& why) {
    if (!tmc::is_sha256(sha)) {
        why = "Not a tone.";
        return false;
    }
    std::error_code ec;
    const Card card = read_card(dir / (sha + ".card.json"));
    // Card first: a model without a card counts as NC, a card without a model
    // is only damaged, so a kill between the two never lowers a label.
    fs::remove(dir / (sha + ".card.json"), ec);
    fs::remove(dir / (sha + ".nam"), ec);
    if (card.ok && tmc::is_sha256(card.block.eco_variant_sha256)) {
        // The eco file belongs to this tone alone unless another card names it.
        bool shared = false;
        for (const ToneRow& r : scan_tones(dir)) {
            const Card other = read_card(dir / (r.sha256 + ".card.json"));
            shared = shared || (other.ok && other.block.eco_variant_sha256 == card.block.eco_variant_sha256);
        }
        if (!shared) fs::remove(dir / (card.block.eco_variant_sha256 + ".nam"), ec);
    }
    return true;
}

}  // namespace

LibraryPaths default_library_paths(const std::string& session_dir) {
    LibraryPaths p;
    p.session_dir = session_dir;
    std::string root;
    if (const char* x = std::getenv("XDG_DATA_HOME"); x && x[0] == '/') root = std::string(x) + "/sonora/tonematch";
    else if (const char* h = std::getenv("HOME"); h && h[0] == '/') root = std::string(h) + "/.local/share/sonora/tonematch";
    const char* base = std::getenv("SONORA_TONEMATCH_BASE_DIR");
    const char* pre = std::getenv("SONORA_TONEMATCH_PRESET_DIR");
    p.base_dir = base && *base ? base : (root.empty() ? std::string() : root + "/base");
    // The trainer reads training/base_library next to its own script; the
    // window looks where the trainer will, or it would gate Match on a folder
    // the fit never uses.
    const char* train = std::getenv("SONORA_TRAIN_SH");
    if (!(base && *base) && train && train[0] == '/') {
        const fs::path lib = fs::path(train).parent_path().parent_path() / "training" / "base_library";
        std::error_code ec;
        if (fs::is_regular_file(lib / "manifest.json", ec)) p.base_dir = lib.string();
    }
    p.preset_dir = pre && *pre ? pre : (root.empty() ? std::string() : root + "/presets");
    return p;
}

bool valid_tone_name(const std::string& name, std::string& why) {
    if (!json::valid_utf8(name)) {
        why = "The name is not valid text.";
        return false;
    }
    std::size_t chars = 0;
    bool visible = false;
    for (unsigned char c : name) {
        if (c < 0x20 || c == 0x7f) {
            why = "The name cannot hold control characters.";
            return false;
        }
        if ((c & 0xC0) != 0x80) ++chars;  // count code points
        if (c != ' ') visible = true;
    }
    if (!visible) {
        why = "Give the tone a name.";
        return false;
    }
    if (chars > kToneNameMax) {
        why = "A name is at most 48 characters.";
        return false;
    }
    return true;
}

LibraryView ToneLibrary::scan() const {
    LibraryView v;
    if (!paths_.base_dir.empty()) v.base_models = scan_base(paths_.base_dir);
    if (!paths_.session_dir.empty()) v.tones = scan_tones(assets_dir(paths_.session_dir));
    if (!paths_.preset_dir.empty()) v.presets = scan_tones(paths_.preset_dir);
    return v;
}

int ToneLibrary::usable_base_models() const {
    int n = 0;
    if (!paths_.base_dir.empty())
        for (const BaseModelRow& r : scan_base(paths_.base_dir)) n += r.damaged ? 0 : 1;
    return n;
}

AssetHealth ToneLibrary::session_asset_health(const std::string& sha) const {
    if (paths_.session_dir.empty() || !tmc::is_sha256(sha)) return AssetHealth::Missing;
    const fs::path p = assets_dir(paths_.session_dir) / (sha + ".nam");
    std::error_code ec;
    if (!fs::is_regular_file(p, ec)) return AssetHealth::Missing;
    std::string bytes;
    if (!read_bytes(p, bytes)) return AssetHealth::Damaged;
    return sha256_hex(bytes) == sha ? AssetHealth::Ok : AssetHealth::Damaged;
}

bool ToneLibrary::session_asset(const std::string& sha, tmc::ToneModelAsset& out) const {
    if (paths_.session_dir.empty() || !tmc::is_sha256(sha)) return false;
    const Card c = read_card(assets_dir(paths_.session_dir) / (sha + ".card.json"));
    tmc::ToneModelAsset a;
    a.sha256 = sha;
    a.relative_path = tmc::model_relative_path(sha);
    if (c.ok && tmc::is_sha256(c.block.eco_variant_sha256) && c.block.eco_variant_sha256 != sha) {
        a.eco_sha256 = c.block.eco_variant_sha256;
        a.eco_relative_path = tmc::model_relative_path(a.eco_sha256);
    }
    out = a;
    return true;
}

std::string ToneLibrary::session_tone_name(const std::string& sha) const {
    if (paths_.session_dir.empty() || !tmc::is_sha256(sha)) return short_name(sha);
    const Card c = read_card(assets_dir(paths_.session_dir) / (sha + ".card.json"));
    const std::string n = c.ok ? str_of(c.root, "name") : std::string();
    return n.empty() ? short_name(sha) : n;
}

bool ToneLibrary::rename_session_tone(const std::string& sha, const std::string& name, std::string& why) const {
    if (paths_.session_dir.empty()) {
        why = "There is no session folder to rename in.";
        return false;
    }
    return rename_in(assets_dir(paths_.session_dir), sha, name, why);
}

bool ToneLibrary::rename_preset(const std::string& sha, const std::string& name, std::string& why) const {
    if (paths_.preset_dir.empty()) {
        why = "There is no preset folder.";
        return false;
    }
    return rename_in(paths_.preset_dir, sha, name, why);
}

bool ToneLibrary::delete_session_tone(const std::string& sha, const std::set<std::string>& in_use,
                                      std::string& why) const {
    if (paths_.session_dir.empty()) {
        why = "There is no session folder to delete from.";
        return false;
    }
    if (in_use.count(sha) != 0) {
        why = "A plugin in this session uses this tone: it was not deleted. Remove or change the plugin first.";
        return false;
    }
    return delete_in(assets_dir(paths_.session_dir), sha, why);
}

bool ToneLibrary::delete_preset(const std::string& sha, std::string& why) const {
    if (paths_.preset_dir.empty()) {
        why = "There is no preset folder.";
        return false;
    }
    return delete_in(paths_.preset_dir, sha, why);
}

bool ToneLibrary::save_as_preset(const std::string& sha, const std::string& name, std::string& why) const {
    if (paths_.session_dir.empty() || paths_.preset_dir.empty()) {
        why = "There is no preset folder to save into.";
        return false;
    }
    if (!name.empty() && !valid_tone_name(name, why)) return false;
    if (!tmc::is_sha256(sha)) {
        why = "Not a tone.";
        return false;
    }
    if (!copy_tone(assets_dir(paths_.session_dir), paths_.preset_dir, sha, why)) return false;
    return name.empty() || rename_in(paths_.preset_dir, sha, name, why);
}

bool ToneLibrary::load_preset(const std::string& sha, std::string& why) const {
    if (paths_.session_dir.empty()) {
        why = "There is no session folder to load into.";
        return false;
    }
    if (paths_.preset_dir.empty() || !tmc::is_sha256(sha)) {
        why = "Not a preset.";
        return false;
    }
    return copy_tone(paths_.preset_dir, assets_dir(paths_.session_dir), sha, why);
}

}  // namespace sonora::ui_tone_match
