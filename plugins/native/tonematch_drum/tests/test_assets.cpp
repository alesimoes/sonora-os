// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match Drum's Timbre session asset (ADR-0323 §2, ADR-0325 §3): a
// saved state loads its model from `<session>/assets/tonematch/<sha>.nam`
// with the bytes checked; missing, corrupt, oversize and wrong-architecture
// files are refused with a held notice and the input passes cleanly; the
// eco variant comes from the state or, for the file slot, the card; the
// state round-trips through the contract's JSON; the stage strip says
// why Timbre is not heard. Sessions are built in a fresh temp directory.
//
//   test_native_tonematch_drum_assets
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include "sonora/native/tonematch_drum.h"
#include "sonora/sha256.h"
#include "test_data.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

using namespace sonora;
namespace fs = std::filesystem;
namespace td = tmd_test;
namespace tmd = native::tonematch_drum;
namespace tc = sonora::tonematch_drum;
using native::TonematchDrum;
using R = TonematchDrum::LoadResult;

// A session folder of its own per run; removed at the end.
struct Session {
    fs::path dir;
    Session() {
        dir = fs::temp_directory_path() /
              ("sonora-tmd-assets-" + std::to_string(static_cast<unsigned long long>(
                                          std::hash<std::string>{}(fs::current_path().string() + __TIME__))));
        fs::remove_all(dir);
        fs::create_directories(dir / "assets" / "tonematch");
    }
    ~Session() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
    // Writes `bytes` as a content-addressed asset; returns its sha256.
    std::string put(const std::string& bytes, const std::string& as_sha = {}) const {
        const std::string sha = as_sha.empty() ? sha256_hex(bytes) : as_sha;
        std::ofstream(dir / "assets" / "tonematch" / (sha + ".nam"), std::ios::binary) << bytes;
        return sha;
    }
};

tc::PluginState state_for(const std::string& sha, const std::string& eco_sha = {},
                          ::sonora::tonematch::Architecture arch = ::sonora::tonematch::Architecture::WaveNetFeather) {
    tc::PluginState s = tc::default_state(tc::DrumClass::Snare);
    s.has_timbre = true;
    s.timbre.sha256 = sha;
    s.timbre.relative_path = ::sonora::tonematch::model_relative_path(sha);
    s.timbre.architecture = arch;
    if (!eco_sha.empty()) {
        s.timbre.eco_sha256 = eco_sha;
        s.timbre.eco_relative_path = ::sonora::tonematch::model_relative_path(eco_sha);
    }
    s.params[static_cast<std::size_t>(tc::Param::CompRatio)] = 3.0f;
    return s;
}

std::unique_ptr<TonematchDrum> fresh() {
    auto p = native::make_tonematch_drum();
    p->set_budget(tmd::Budget{1e12, 1e12});
    return p;
}

// With no network heard and Shape at its defaults, the input passes.
bool passes_clean(TonematchDrum& p) {
    tc::PluginState s = tc::default_state();
    for (std::size_t i = 0; i < tc::kParamCount; ++i) p.set_param(static_cast<std::uint32_t>(i + 1), s.params[i]);
    if (!p.prepare(48000.0, 64, 1)) return false;
    std::vector<float> x(64), y(64);
    for (int i = 0; i < 64; ++i) x[i] = 0.25f * static_cast<float>(std::sin(0.1 * i));
    const float* in[1] = {x.data()};
    float* out[1] = {y.data()};
    p.process(native::AudioBuffers{in, out, nullptr, 1, 0, 64}, nullptr, 0, native::Transport{});
    return x == y;
}

int test_loads_and_round_trips() {
    Session s;
    const std::string feather = td::read_text(td::data("feather.nam"));
    const std::string eco = td::read_text(td::data("lstm_1x16.nam"));
    const std::string sha = s.put(feather), eco_sha = s.put(eco);
    auto p = fresh();
    std::string msg;
    const tc::PluginState st = state_for(sha, eco_sha);
    CHECK(p->apply_state(st, s.dir.string(), msg) == R::Ok);
    CHECK(p->status().playing == tmd::Variant::Feather);
    CHECK(p->status().has_eco);
    CHECK(p->notice().empty());
    // The state the session saves is the one applied, through the JSON.
    const tc::PluginState back = p->capture_state();
    CHECK(back == st);
    tc::PluginState parsed;
    CHECK(tc::parse_state(tc::format_state(back), parsed).empty());
    CHECK(parsed == st);
    const auto stages = p->stages();
    CHECK(stages[1].active && stages[1].reason.empty());
    CHECK(!stages[2].active);
    return 0;
}

int test_refusals() {
    Session s;
    const std::string feather = td::read_text(td::data("feather.nam"));
    const std::string sha = sha256_hex(feather);
    std::string msg;
    // Missing: refused, named, the input passes, Shape's parameters applied.
    {
        auto p = fresh();
        CHECK(p->apply_state(state_for(sha), s.dir.string(), msg) == R::Refused);
        CHECK(p->notice().find("missing") != std::string::npos);
        CHECK(p->param(tmd::index_of(tc::Param::CompRatio)) == 3.0f);
        CHECK(p->stages()[1].reason == p->notice());
        CHECK(passes_clean(*p));
    }
    // Corrupt: the bytes no longer match the name.
    {
        std::string bad = feather;
        bad[bad.size() / 2] = bad[bad.size() / 2] == '1' ? '2' : '1';
        s.put(bad, sha);
        auto p = fresh();
        CHECK(p->apply_state(state_for(sha), s.dir.string(), msg) == R::Refused);
        CHECK(p->notice().find("sha256") != std::string::npos);
        CHECK(passes_clean(*p));
    }
    // Not a NAM file the kernels run, under its own correct name.
    {
        const std::string junk = "{\"version\": \"0.5.4\", \"architecture\": \"Transformer\"}";
        const std::string jsha = s.put(junk);
        auto p = fresh();
        CHECK(p->apply_state(state_for(jsha), s.dir.string(), msg) == R::Refused);
        CHECK(passes_clean(*p));
    }
    // The state says LSTM, the file is a WaveNet.
    {
        s.put(feather);
        auto p = fresh();
        CHECK(p->apply_state(state_for(sha, {}, ::sonora::tonematch::Architecture::Lstm), s.dir.string(), msg) ==
              R::Refused);
        CHECK(p->notice().find("LSTM") != std::string::npos);
    }
    // Oversize: refused from its size, before reading.
    {
        const std::string big(tmd::kMaxTimbreBytes + 1, ' ');
        const std::string bsha = s.put(big);
        auto p = fresh();
        CHECK(p->apply_state(state_for(bsha), s.dir.string(), msg) == R::Refused);
        CHECK(p->notice().find("over") != std::string::npos);
    }
    return 0;
}

// The file slot: the absolute asset path, the eco variant from the card.
int test_file_slot() {
    Session s;
    const std::string sha = s.put(td::read_text(td::data("feather.nam")));
    const std::string eco_sha = s.put(td::read_text(td::data("lstm_1x16.nam")));
    std::ofstream(s.dir / "assets" / "tonematch" / (sha + ".card.json"))
        << "{\"tonematch\": {\"eco_variant_sha256\": \"" << eco_sha << "\"}}";
    auto p = fresh();
    std::string err;
    const std::string path = (s.dir / "assets" / "tonematch" / (sha + ".nam")).string();
    CHECK(p->files()->load(0, path, err));
    CHECK(p->files()->path(0) == path);
    CHECK(p->status().playing == tmd::Variant::Feather && p->status().has_eco);
    CHECK(p->files()->load(0, "", err));
    CHECK(p->status().playing == tmd::Variant::None && p->status().text == tmd::kNoModelText);
    return 0;
}

}  // namespace

int main() {
    int fails = 0;
    fails += test_loads_and_round_trips();
    fails += test_refusals();
    fails += test_file_slot();
    if (fails == 0) std::printf("native_tonematch_drum_assets: ok\n");
    return fails == 0 ? 0 : 1;
}
