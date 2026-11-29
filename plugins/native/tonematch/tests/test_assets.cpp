// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match asset in a session folder (asset_store.h): import writes
// the content address once, the card and its eco variant; a corrupt or
// replaced file is refused on read; the NC label of a card reaches the
// session; the plugin's file slot loads an asset by path with its eco
// variant, and a missing one leaves the input passing with a held notice.
//
//   test_native_tonematch_assets
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "sonora/json/json.h"
#include "sonora/native/tonematch.h"
#include "sonora/sha256.h"
#include "sonora/tonematch/asset_store.h"
#include "sonora/tonematch/fakes.h"
#include "test_data.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

namespace fs = std::filesystem;
using namespace sonora;
using namespace sonora::tonematch;
namespace td = tonematch_test;

struct TempSession {
    fs::path dir;
    explicit TempSession(const char* tag) {
        const auto t = std::chrono::steady_clock::now().time_since_epoch().count();
        dir = fs::temp_directory_path() / ("sonora-tonematch-" + std::string(tag) + "-" + std::to_string(t));
        fs::create_directories(dir);
    }
    ~TempSession() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
    std::string str() const { return dir.string(); }
};

std::string card_for(const std::string& eco_bytes, LicenceLabel label) {
    TonematchBlock b = fakes::fake_block(Mode::Isolated);
    b.eco_variant_sha256 = eco_bytes.empty() ? std::string() : sha256_hex(eco_bytes);
    b.licence_label = label;
    json::Value card = json::Value::object();
    card.set("tonematch", tonematch_value(b));
    std::string text, err;
    json::write(card, text, err);
    return text;
}

int test_import_and_read() {
    TempSession s("import");
    const std::string nam = td::read_text(td::data("feather.nam"));
    const std::string eco = td::read_text(td::data("lstm_1x16.nam"));
    const std::string card = card_for(eco, LicenceLabel::Distributable);
    ToneModelAsset a;
    std::string err;
    CHECK(import_asset(s.str(), {nam, card, eco}, a, &err));
    CHECK(a.sha256 == sha256_hex(nam) && a.relative_path == model_relative_path(a.sha256));
    CHECK(a.eco_sha256 == sha256_hex(eco) && a.architecture == Architecture::WaveNetFeather);
    CHECK(validate_asset(a).empty());
    CHECK(fs::exists(resolve(s.str(), a.relative_path)));
    CHECK(fs::exists(resolve(s.str(), a.eco_relative_path)));
    CHECK(fs::exists(resolve(s.str(), card_relative_path(a.sha256))));
    // Content-addressed: a second import of the same model is a no-op.
    const auto t0 = fs::last_write_time(resolve(s.str(), a.relative_path));
    ToneModelAsset again;
    CHECK(import_asset(s.str(), {nam, card, eco}, again, &err) && again == a);
    CHECK(fs::last_write_time(resolve(s.str(), a.relative_path)) == t0);

    ampcab::NamModel m, e;
    bool has_eco = false;
    CHECK(read_asset(s.str(), a, m, e, has_eco, &err) && has_eco);
    CHECK(m.architecture == "WaveNet" && e.architecture == "LSTM");

    // A replaced file is caught by its sha, never played.
    {
        std::ofstream f(resolve(s.str(), a.relative_path), std::ios::binary | std::ios::app);
        f << " ";
    }
    CHECK(!read_asset(s.str(), a, m, e, has_eco, &err));
    CHECK(err.find("sha256") != std::string::npos);
    return 0;
}

int test_import_refusals() {
    TempSession s("refuse");
    const std::string nam = td::read_text(td::data("feather.nam"));
    const std::string eco = td::read_text(td::data("lstm_1x16.nam"));
    ToneModelAsset a;
    std::string err;
    // Not a model the reader runs.
    CHECK(!import_asset(s.str(), {"{\"version\":\"0.5.4\"}", card_for("", LicenceLabel::Distributable), {}}, a, &err));
    // The card names an eco file other than the one given.
    CHECK(!import_asset(s.str(), {nam, card_for(nam, LicenceLabel::Distributable), eco}, a, &err));
    // The card names an eco file and none is given.
    CHECK(!import_asset(s.str(), {nam, card_for(eco, LicenceLabel::Distributable), {}}, a, &err));
    // No card block.
    CHECK(!import_asset(s.str(), {nam, "{}", {}}, a, &err));
    // Nothing was written for any of them.
    CHECK(!fs::exists(s.dir / kAssetDir) || fs::is_empty(s.dir / kAssetDir));
    return 0;
}

int test_nc_propagation() {
    TempSession s("nc");
    const std::string nam = td::read_text(td::data("feather.nam"));
    const std::string other = td::read_text(td::data("tiny.nam"));
    ToneModelAsset a, b;
    std::string err;
    CHECK(import_asset(s.str(), {nam, card_for("", LicenceLabel::Distributable), {}}, a, &err));
    CHECK(asset_licence(s.str(), a.sha256) == LicenceLabel::Distributable);
    CHECK(!session_has_nc_asset(s.str()));
    CHECK(import_asset(s.str(), {other, card_for("", LicenceLabel::PersonalNonCommercial), {}}, b, &err));
    CHECK(asset_licence(s.str(), b.sha256) == LicenceLabel::PersonalNonCommercial);
    CHECK(session_has_nc_asset(s.str()));
    // Unclear means excluded: a lost card reads as NC.
    fs::remove(resolve(s.str(), card_relative_path(a.sha256)));
    CHECK(asset_licence(s.str(), a.sha256) == LicenceLabel::PersonalNonCommercial);
    return 0;
}

int test_file_slot() {
    TempSession s("slot");
    const std::string nam = td::read_text(td::data("feather.nam"));
    const std::string eco = td::read_text(td::data("lstm_1x16.nam"));
    ToneModelAsset a;
    std::string err;
    CHECK(import_asset(s.str(), {nam, card_for(eco, LicenceLabel::Distributable), eco}, a, &err));
    auto p = native::make_tonematch();
    p->set_budget(native::tonematch::Budget{1e12, 1e12});
    const std::string path = resolve(s.str(), a.relative_path);
    CHECK(p->files()->load(0, path, err));
    CHECK(p->files()->path(0) == path);
    native::tonematch::Status st = p->status();
    CHECK(st.playing == native::tonematch::Variant::Model && st.has_eco);

    // A missing asset: refused with a held notice, the slot keeps the path,
    // and the input passes (never silence).
    auto q = native::make_tonematch();
    const std::string gone = resolve(s.str(), model_relative_path(fakes::fake_sha('d')));
    CHECK(!q->files()->load(0, gone, err));
    CHECK(q->files()->path(0) == gone && !q->notice().empty());
    CHECK(q->status().playing == native::tonematch::Variant::None);
    CHECK(q->prepare(48000.0, 64, 1));
    float x[64], y[64];
    for (int i = 0; i < 64; ++i) x[i] = 0.01f * static_cast<float>(i);
    const float* in[1] = {x};
    float* out[1] = {y};
    q->process(native::AudioBuffers{in, out, nullptr, 1, 0, 64}, nullptr, 0, native::Transport{});
    for (int i = 0; i < 64; ++i) CHECK(y[i] == x[i]);
    return 0;
}

// A host that saves the plugin's state keeps one file per folder ("Plugin
// Files/<sha256>/<name>"), so the card and the eco variant are not beside the
// model when the session is reopened. Before the "eco" and "card" slots the
// state named the model alone: the reopened plugin had no eco variant, and a
// machine too slow for the model passed the input instead of falling back.
struct Saved {
    std::string model, eco, card;
};

// What the plugin's state names after a load from the session asset, copied
// the way the host's save copies it.
bool save_like_host(native::Processor& p, const fs::path& into, Saved& out) {
    std::string* const dst[3] = {&out.model, &out.eco, &out.card};
    for (std::uint32_t i = 0; i < 3; ++i) {
        const fs::path from = p.files()->path(i);
        if (from.empty()) return false;
        const fs::path dir = into / "Plugin Files" / ("slot" + std::to_string(i));
        fs::create_directories(dir);
        fs::copy_file(from, dir / from.filename());
        *dst[i] = (dir / from.filename()).string();
    }
    return true;
}

int test_state_carries_card_and_eco() {
    TempSession s("companions");
    const std::string nam = td::read_text(td::data("feather.nam"));
    const std::string eco = td::read_text(td::data("lstm_1x16.nam"));
    ToneModelAsset a;
    std::string err;
    CHECK(import_asset(s.str(), {nam, card_for(eco, LicenceLabel::Distributable), eco}, a, &err));
    auto first = native::make_tonematch();
    first->set_budget(native::tonematch::Budget{1e12, 1e12});
    CHECK(first->files()->slot_count() == 3);
    CHECK(first->files()->load(0, resolve(s.str(), a.relative_path), err));
    CHECK(first->files()->path(1) == resolve(s.str(), a.eco_relative_path));
    CHECK(first->files()->path(2) == resolve(s.str(), card_relative_path(a.sha256)));
    Saved saved;
    CHECK(save_like_host(*first, s.dir, saved));

    // Reopened, in every order a host may restore the three slots, with the
    // control on eco: only the eco variant can play, so it must be found.
    const std::string* const by_slot[3] = {&saved.model, &saved.eco, &saved.card};
    const int orders[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
    for (const auto& order : orders) {
        auto p = native::make_tonematch();
        p->set_budget(native::tonematch::Budget{1e12, 1e12});
        p->set_param(native::tonematch::kVariant, 2.0f);
        for (const int slot : order) p->files()->load(static_cast<std::uint32_t>(slot), *by_slot[slot], err);
        const native::tonematch::Status st = p->status();
        if (st.playing != native::tonematch::Variant::Eco || !st.has_eco)
            std::fprintf(stderr, "  order %d%d%d: %s\n", order[0], order[1], order[2], st.text.c_str());
        CHECK(st.has_eco);
        CHECK(st.playing == native::tonematch::Variant::Eco);
        CHECK(p->notice().empty());
        for (std::uint32_t i = 0; i < 3; ++i) CHECK(p->files()->path(i) == *by_slot[i]);
    }

    // With the control on auto the model plays and its eco variant is kept
    // for the fallback, prepared or not when the slots arrive.
    for (const bool prepared : {false, true}) {
        auto p = native::make_tonematch();
        p->set_budget(native::tonematch::Budget{1e12, 1e12});
        if (prepared) CHECK(p->prepare(48000.0, 64, 1));
        for (std::uint32_t i = 0; i < 3; ++i) CHECK(p->files()->load(i, *by_slot[i], err));
        CHECK(p->status().playing == native::tonematch::Variant::Model && p->status().has_eco);
    }

    // A companion left over from another model is not this model's.
    const std::string other = td::read_text(td::data("tiny.nam"));
    ToneModelAsset b;
    CHECK(import_asset(s.str(), {other, card_for("", LicenceLabel::Distributable), {}}, b, &err));
    auto q = native::make_tonematch();
    q->set_budget(native::tonematch::Budget{1e12, 1e12});
    for (std::uint32_t i = 0; i < 3; ++i) CHECK(q->files()->load(i, *by_slot[i], err));
    const fs::path alone = s.dir / "Plugin Files" / "other" / (b.sha256 + ".nam");
    fs::create_directories(alone.parent_path());
    fs::copy_file(resolve(s.str(), b.relative_path), alone);
    CHECK(q->files()->load(0, alone.string(), err));
    CHECK(!q->status().has_eco && q->files()->path(1).empty() && q->files()->path(2).empty());
    // Clearing the model clears its companions.
    CHECK(q->files()->load(0, "", err));
    for (std::uint32_t i = 0; i < 3; ++i) CHECK(q->files()->path(i).empty());
    return 0;
}

}  // namespace

int main() {
    int fails = 0;
    fails += test_import_and_read();
    fails += test_import_refusals();
    fails += test_nc_propagation();
    fails += test_file_slot();
    fails += test_state_carries_card_and_eco();
    if (fails == 0) std::printf("native_tonematch_assets: ok\n");
    return fails == 0 ? 0 : 1;
}
