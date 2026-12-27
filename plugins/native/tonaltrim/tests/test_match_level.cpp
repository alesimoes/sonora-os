// SPDX-License-Identifier: GPL-3.0-or-later
//
// Match keeps the level, matches only what the reference covers, and works on
// the band its role gives it (plan native-finishers-v2, sections 1.1 and 5.1):
//   1. through the processor as inserted: the filter that comes in after 8 s
//      leaves the K-weighted loudness where it was (with the level match off
//      the same curve moves it by more than 2 dB, so the test means something);
//   2. a reference that stops at 1 kHz, of the track's own shape up to there,
//      asks for nothing, whatever the track has above (the review of
//      2026-12-27 heard 8 to 12 dB of broadband gain); one under an octave
//      matches nothing, and the editor's two meters say both;
//   3. every role has a grid of its own size, the same latency, and room at
//      44.1 kHz; a kick is never raised under 35 Hz;
//   4. a measurement comes back with the state of the role it was made under,
//      and is not another role's.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "match_helpers.h"
#include "sonora/dsp/loudness.h"
#include "sonora/native/processor_base.h"
#include "sonora/native/state.h"
#include "sonora/native/tonaltrim.h"
#include "sonora/native/tonaltrim_telemetry.h"
#include "sonora/plugin/telemetry.h"
#include "sonora/tonaltrim/match_roles.h"
#include "sonora/tonaltrim/match_target.h"

using namespace sonora::native;
using namespace sonora::native::tonaltrim_params;
using namespace sonora::tonaltrim;
namespace fs = std::filesystem;
namespace ui = sonora::native::tonaltrim_ui;

namespace {

constexpr double kFs = 48000.0;
constexpr std::uint32_t kBlock = 256;
constexpr std::uint32_t kPeriod = 1u << 17;  // 2.73 s

std::string target_file(const fs::path& dir, const char* name, double lo, double hi, const std::function<double(double)>& db) {
    std::string hz = "[", lv = "[";
    for (int i = 0; i < 400; ++i) {
        const double f = lo * std::pow(hi / lo, i / 399.0);
        const char* sep = i ? "," : "";
        char b[64];
        std::snprintf(b, sizeof b, "%.6f", f);
        hz += sep + std::string(b);
        std::snprintf(b, sizeof b, "%.6f", db(f));
        lv += sep + std::string(b);
    }
    const fs::path p = dir / name;
    std::ofstream(p, std::ios::binary) << "{\"bands_hz\":" + hz + "],\"db\":" + lv + "]}";
    return p.string();
}

double white_db(double) { return 0.0; }

std::unique_ptr<Processor> match_with(const std::string& file, MatchRole role = MatchRole::None) {
    auto p = make_tonaltrim();
    p->set_param(kMode, 1.0f);
    p->set_param(kTarget, 3.0f);
    p->set_param(kMatchAverage, 1.0f);  // the least: 8 s are learned all the same
    p->set_param(kRole, static_cast<float>(role));
    std::string err;
    if (!file.empty() && !p->files()->load(0, file, err)) {
        std::fprintf(stderr, "load: %s\n", err.c_str());
        std::abort();
    }
    return p;
}

// `seconds` of the loop on both channels; the output's left channel.
std::vector<float> render(Processor& p, const std::vector<float>& loop, double seconds) {
    const auto n = static_cast<std::size_t>(seconds * kFs) / kBlock * kBlock;
    std::vector<float> x(kBlock), l(kBlock), r(kBlock), y;
    y.reserve(n);
    const Transport tr;
    for (std::size_t pos = 0; pos < n; pos += kBlock) {
        for (std::uint32_t i = 0; i < kBlock; ++i) x[i] = loop[(pos + i) % loop.size()];
        const float* in[2] = {x.data(), x.data()};
        float* out[2] = {l.data(), r.data()};
        p.process(AudioBuffers{in, out, nullptr, 2, 0, kBlock}, nullptr, 0, tr);
        y.insert(y.end(), l.begin(), l.end());
    }
    return y;
}

// K-weighted loudness of the 3 s that end at `until`.
double lufs(const std::vector<float>& y, double until) {
    sonora::dsp::LoudnessMeter m;
    if (!m.prepare(kFs, 1, nullptr, false)) std::abort();
    const auto end = static_cast<std::size_t>(until * kFs), from = end - static_cast<std::size_t>(3.5 * kFs);
    const float* in[1] = {&y[from]};
    m.process(in, static_cast<std::uint32_t>(end - from));
    return m.short_term_lufs();
}

int level_is_kept(const fs::path& dir) {
    // White against a pink track: down at the bottom, 12 dB up at the top.
    const std::vector<float> track = mt_test::pink_multisine(kPeriod, 0.05, 3);
    const std::string file = target_file(dir, "white.json", 80.0, 6000.0, white_db);
    double moved[2] = {0.0, 0.0};
    for (const bool kept : {true, false}) {
        auto p = match_with(file);
        CHECK(p->param(kMatch) == 1.0f && p->param(kMatchLevel) == 1.0f);  // as inserted
        if (!kept) p->set_param(kMatch, 0.0f);
        CHECK(p->prepare(kFs, kBlock, 2));
        const std::vector<float> y = render(*p, track, 16.0);
        moved[kept ? 0 : 1] = lufs(y, 15.9) - lufs(y, 7.5);
        for (const float v : y) CHECK(std::isfinite(v));
    }
    std::printf("the filter coming in moves the loudness by %+.2f dB; %+.2f dB with the level match off\n", moved[0], moved[1]);
    CHECK(std::fabs(moved[1]) > 2.0);
    CHECK_LE(std::fabs(moved[0]), 0.5, "loudness step when the first filter comes in, dB");
    return 0;
}

// The engine alone, so that the gains can be read point by point.
int narrow_reference_is_matched_where_it_is() {
    MatchEngine e;
    CHECK(e.prepare(kFs, 1));
    MatchParams mp;
    mp.average_seconds = 1.0;
    e.set_params(mp);
    // Pink, and 20 dB more of it above 2 kHz.
    const auto power = [](double f) { return (f > 2000.0 ? 100.0 : 1.0) / f; };
    std::vector<float> track = mt_test::shaped_multisine(kPeriod, kFs, power, 1.0, 5);
    const double k = 0.05 / mt_test::rms_of(track);
    for (float& v : track) v = static_cast<float>(v * k);
    std::vector<double> hz, db;
    for (int i = 0; i < 200; ++i) {
        hz.push_back(80.0 * std::pow(12.5, i / 199.0));  // to 1 kHz
        db.push_back(-10.0 * std::log10(hz.back()) + 30.0);
    }
    MatchTarget t;
    std::string err;
    CHECK(match_target_from_points(hz, db, {}, e.grid_hz(), t, err));
    e.set_target(t.db.data(), t.weight.data(), {t.cover_first, t.cover_last});
    mt_test::run_mono(e, track, 14.0, 512);
    CHECK(e.designs() > 0);
    double worst = 0.0;
    for (const double g : e.applied_db()) worst = std::max(worst, std::fabs(g));
    CHECK_LE(worst, 1.0, "largest gain for a reference of the track's own shape up to 1 kHz, dB");
    return 0;
}

int meters_say_what_is_covered(const fs::path& dir) {
    const std::vector<float> silence(kBlock, 0.0f);
    struct Case {
        double lo, hi;
        bool warned, flat;
    };
    for (const Case& c : {Case{60.0, 9000.0, false, false}, Case{60.0, 1000.0, true, false}, Case{5000.0, 16000.0, true, true}}) {
        auto p = match_with(target_file(dir, "cover.json", c.lo, c.hi, white_db));
        CHECK(p->prepare(kFs, kBlock, 2));
        render(*p, silence, 0.1);
        sonora::plugin::TelemetrySnapshot s;
        auto* base = dynamic_cast<ProcessorBase*>(p.get());
        CHECK(base != nullptr && base->telemetry().read(s));
        const float low = s.meters[ui::kMeterRefLow], high = s.meters[ui::kMeterRefHigh];
        CHECK(c.warned ? high > 0.0f : low == 0.0f && high == 0.0f);
        if (c.warned && !c.flat) CHECK(std::fabs(low - 80.0f) < 0.1f && std::fabs(high - 1000.0f) < 0.1f);
        if (c.flat) CHECK(low == high);
    }
    return 0;
}

int every_role_has_its_grid() {
    std::set<std::uint32_t> sizes;
    for (std::uint32_t r = 0; r < static_cast<std::uint32_t>(MatchRole::Count); ++r) {
        const auto role = static_cast<MatchRole>(r);
        const MatchGridSpec spec = match_role_spec(role);
        const std::uint32_t n = match_grid_size(spec);
        std::printf("role %u: %.0f Hz .. %.0f Hz, %u points\n", r, spec.low_hz, spec.high_hz, n);
        CHECK(n >= 598 && n <= kMatchMaxGridPoints);
        // None and Guitar are the same grid; no two others share a size.
        CHECK(sizes.insert(n).second == (role != MatchRole::Guitar));
        for (const double rate : {44100.0, 48000.0}) {
            auto p = match_with("", role);
            CHECK(p->prepare(rate, kBlock, 2));
            CHECK(p->latency() == 4096);
        }
    }
    // White against pink asks a kick's lowest points down and nothing there up;
    // turned round (a steeper target) it asks them up, and gets nothing.
    MatchEngine e;
    CHECK(e.prepare(kFs, 1, match_role_spec(MatchRole::Kick)));
    std::vector<double> steep(e.grid_size());
    for (std::size_t i = 0; i < steep.size(); ++i) steep[i] = -25.0 * std::log10(e.grid_hz()[i]);
    e.set_target(steep.data(), nullptr);
    mt_test::run_mono(e, mt_test::pink_multisine(kPeriod, 0.05, 3), 12.0, 512);
    CHECK(e.designs() > 0);
    double raised = -100.0, above = -100.0;
    for (std::size_t i = 0; i < steep.size(); ++i) {
        if (e.grid_hz()[i] < 35.0) raised = std::max(raised, e.applied_db()[i]);
        else if (e.grid_hz()[i] < 60.0) above = std::max(above, e.applied_db()[i]);
    }
    CHECK_LE(raised, 0.0, "kick: largest gain under 35 Hz, dB");
    CHECK(above > 1.0);
    return 0;
}

int a_measurement_belongs_to_its_role(const fs::path& dir) {
    const std::vector<float> track = mt_test::pink_multisine(kPeriod, 0.05, 3);
    auto p = match_with(target_file(dir, "role.json", 20.0, 20000.0, white_db), MatchRole::Kick);
    CHECK(p->prepare(kFs, kBlock, 2));
    render(*p, track, 10.0);
    const std::string saved = save_state(*p);
    CHECK(saved.find("match-learned 3 ") != std::string::npos);
    std::string err;
    auto q = make_tonaltrim();
    CHECK(load_state(*q, saved, err));
    CHECK(q->param(kRole) == static_cast<float>(MatchRole::Kick));
    CHECK(save_state(*q) == saved);  // before prepare() and after it
    CHECK(q->prepare(kFs, kBlock, 2));
    CHECK(save_state(*q) == saved);
    // The same state into an instance that is running under no role, whose
    // audio thread sees the measurement before the role's prepare().
    auto run = match_with("");
    CHECK(run->prepare(kFs, kBlock, 2));
    render(*run, track, 0.5);
    CHECK(load_state(*run, saved, err));
    render(*run, track, 0.1);
    CHECK(run->prepare(kFs, kBlock, 2));
    render(*run, track, 0.1);
    CHECK(save_state(*run).find("match-learned 3 ") != std::string::npos);
    // Another role learns again.
    q->set_param(kRole, static_cast<float>(MatchRole::Snare));
    CHECK(q->prepare(kFs, kBlock, 2));
    render(*q, track, 0.5);
    CHECK(q->latency() == 4096);
    auto fresh = make_tonaltrim();
    CHECK(load_state(*fresh, save_state(*q), err));
    return 0;
}

}  // namespace

int main() {
    const fs::path dir = fs::temp_directory_path() / ("sonora_tonaltrim_match_level_" + std::to_string(std::rand()) + "_" +
                                                       std::to_string(reinterpret_cast<std::uintptr_t>(&dir)));
    fs::create_directories(dir);
    int r = level_is_kept(dir);
    r = r != 0 ? r : narrow_reference_is_matched_where_it_is();
    r = r != 0 ? r : meters_say_what_is_covered(dir);
    r = r != 0 ? r : every_role_has_its_grid();
    r = r != 0 ? r : a_measurement_belongs_to_its_role(dir);
    std::error_code ec;
    fs::remove_all(dir, ec);
    if (r == 0) std::printf("test_native_tonaltrim_match_level: pass\n");
    return r;
}
