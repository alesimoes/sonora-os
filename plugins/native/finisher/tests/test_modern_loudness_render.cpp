// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Loudness stage inside the AS Finisher Master (ADR-0356 section 16;
// plan finisher.role_rack 11d), as a host drives the processor:
//   (1) on a pink-noise-plus-transients fixture, `loud` 100 raises the
//       integrated loudness (BS.1770, dsp::LoudnessMeter) by >= 1.5 LU and
//       lowers crest400 by >= 1.5 dB against 0, with `level_match` on (the
//       default); (8) the same with the A/B `match` on;
//   (2) the integrated loudness is monotone in `loud` 0..200;
//   (3) Classic with any `loud` renders as Classic without it;
//   (4) Modern at 0 renders as Modern before the stage existed, and after a
//       use, back at 0, again to the bit;
//   (5) state: v3 without `loud` loads 0 and renders the same; a saved `loud`
//       reloads equal; the Track's descriptor has no `loud`;
//   (7) while the seed's gate is `gated`, `loud` changes nothing;
//   (10) the ceiling (guard) off and on; (11) mono and stereo; latency unmoved.
// crest400 here: the mean over 400 ms windows of sample peak minus RMS (dB).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "classic_render.h"
#include "sonora/dsp/loudness.h"
#include "sonora/finisher/modern/seed.h"
#include "sonora/native/finisher.h"
#include "sonora/native/state.h"

using namespace classic_test;
using namespace sonora::native::finisher_params;
namespace fin = sonora::finisher;
namespace m = sonora::finisher::modern;

namespace {

bool stage_on() { return !m::seed_loud_curve(fin::Variant::Master).gated; }

// Pink noise (Kellett's economy filter on a fixed LCG) at about -20 dBFS RMS,
// with a kick-like thump and a click every 250 ms peaking near -1 dBFS.
Planar pink_and_transients(std::uint32_t channels, double seconds) {
    const auto n = static_cast<std::size_t>(seconds * kRate);
    Planar x(channels, std::vector<float>(n));
    for (std::uint32_t c = 0; c < channels; ++c) {
        Lcg rng(4321u + 17u * c);
        double b0 = 0.0, b1 = 0.0, b2 = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            const double w = rng.next();
            b0 = 0.99765 * b0 + w * 0.0990460;
            b1 = 0.96300 * b1 + w * 0.2965164;
            b2 = 0.57000 * b2 + w * 1.0526913;
            const double pink = (b0 + b1 + b2 + w * 0.1848) * 0.05;
            const double k = std::fmod(static_cast<double>(i) / kRate, 0.25);
            const double hit = 0.75 * std::exp(-k * 25.0) * std::sin(2.0 * kPi * 60.0 * k) +
                               0.15 * std::exp(-k * 300.0) * rng.next();
            x[c][i] = static_cast<float>(pink + hit);
        }
    }
    return x;
}

double integrated_lufs(const Planar& y, std::size_t skip) {
    sonora::dsp::LoudnessMeter meter;
    const auto ch = static_cast<std::uint32_t>(y.size());
    meter.prepare(kRate, ch, nullptr, false);
    for (std::size_t at = skip; at < y[0].size(); at += kBlock) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, y[0].size() - at));
        const float* p[2] = {y[0].data() + at, y[ch > 1 ? 1 : 0].data() + at};
        meter.process(p, n);
    }
    return meter.integrated_lufs();
}

double crest400(const Planar& y, std::size_t skip) {
    const auto win = static_cast<std::size_t>(0.4 * kRate);
    double sum = 0.0;
    int count = 0;
    for (std::size_t at = skip; at + win <= y[0].size(); at += win) {
        double peak = 0.0, ms = 0.0;
        for (const auto& c : y)
            for (std::size_t i = at; i < at + win; ++i) {
                peak = std::max(peak, static_cast<double>(std::fabs(c[i])));
                ms += static_cast<double>(c[i]) * c[i];
            }
        ms /= static_cast<double>(win * y.size());
        sum += 20.0 * std::log10(peak + 1e-12) - 10.0 * std::log10(ms + 1e-24);
        ++count;
    }
    return count > 0 ? sum / count : 0.0;
}

std::unique_ptr<sonora::native::Processor> master(float engine, float loud) {
    auto p = fin::make_processor(fin::Variant::Master);
    p->set_param(kMasterEngine, engine);
    p->set_param(kMasterLoud, loud);
    return p;
}

constexpr std::size_t kSkip = 48000;  // the first second: the level match settles

int test_descriptor() {
    auto p = fin::make_processor(fin::Variant::Master);
    const auto& d = p->descriptor();
    CHECK(kMasterLoud == kMasterGlue + 1 && kMasterCount == kMasterLoud + 1 && d.param_count == kMasterCount);
    const auto& info = d.params[kMasterLoud];
    CHECK(std::string(info.id) == "loud" && std::string(info.name) == "Loudness");
    CHECK(info.min == 0.0f && info.max == 200.0f && info.def == 0.0f && info.absent_value == 0.0f);
    CHECK(!info.automatable && !info.reconfigures && d.state_version == 3);
    CHECK(p->param(kMasterLoud) == 0.0f);
    auto t = fin::make_processor(fin::Variant::Track);
    for (std::uint32_t i = 0; i < t->descriptor().param_count; ++i)
        CHECK(std::string(t->descriptor().params[i].id) != "loud");
    return 0;
}

// (1), (8), (10): the stage's effect through the whole Master chain.
int test_louder_and_denser() {
    const Planar x = pink_and_transients(2, 6.0);
    for (float match : {0.0f, 1.0f})
        for (float guard : {0.0f, 1.0f}) {
            auto a = master(1.0f, 0.0f), b = master(1.0f, 100.0f);
            for (auto* p : {a.get(), b.get()}) p->set_param(kMatch, match), p->set_param(kGuard, guard);
            CHECK(a->param(kLevelMatch) == 1.0f);
            const Planar ya = render(*a, x), yb = render(*b, x);
            CHECK(!ya.empty() && !yb.empty() && a->latency() == b->latency());
            const double la = integrated_lufs(ya, kSkip), lb = integrated_lufs(yb, kSkip);
            const double ca = crest400(ya, kSkip), cb = crest400(yb, kSkip);
            std::printf("  match %.0f guard %.0f: loud 0 %.2f LUFS crest400 %.2f dB; loud 100 %.2f LUFS crest400 %.2f dB\n",
                        match, guard, la, ca, lb, cb);
            if (!stage_on()) {
                CHECK(ya == yb);  // (7) gated: `loud` changes nothing
                continue;
            }
            CHECK(lb - la >= 1.5 && ca - cb >= 1.5);
        }
    return 0;
}

// (2) monotone in `loud`.
int test_monotone() {
    const Planar x = pink_and_transients(2, 4.0);
    double last = -1e9;
    for (float loud = 0.0f; loud <= 200.0f; loud += 25.0f) {
        auto p = master(1.0f, loud);
        const double l = integrated_lufs(render(*p, x), kSkip);
        std::printf("  loud %3.0f %%: %.2f LUFS\n", loud, l);
        CHECK(std::isfinite(l) && l >= last - 1e-9);
        if (stage_on() && loud > 0.0f) CHECK(l > last);
        last = l;
    }
    return 0;
}

// (3) Classic never runs it; (4) Modern at 0 is untouched, also after a use.
int test_identity() {
    const Planar x = make_signal(Signal::Transients, 2, static_cast<std::size_t>(0.75 * kRate));
    auto classic = master(0.0f, 0.0f), classic_loud = master(0.0f, 150.0f);
    CHECK(render(*classic, x) == render(*classic_loud, x));
    auto fresh = fin::make_processor(fin::Variant::Master);
    fresh->set_param(kMasterEngine, 1.0f);
    auto zero = master(1.0f, 0.0f);
    const Planar ref = render(*fresh, x);
    CHECK(ref == render(*zero, x));
    // Up to 100 % for a while, back to 0: once the 20 ms fade is over, the
    // output is the untouched one again (the stage feeds nothing back).
    auto used = master(1.0f, 0.0f);
    CHECK(used->prepare(kRate, kBlock, 2));
    Planar y(2, std::vector<float>(x[0].size()));
    const sonora::native::Transport tr;
    for (std::size_t at = 0, b = 0; at < x[0].size(); at += kBlock, ++b) {
        used->set_param(kMasterLoud, b >= 20 && b < 60 ? 100.0f : 0.0f);
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, x[0].size() - at));
        const float* in[2] = {x[0].data() + at, x[1].data() + at};
        float* out[2] = {y[0].data() + at, y[1].data() + at};
        used->process(sonora::native::AudioBuffers{in, out, nullptr, 2, 0, n}, nullptr, 0, tr);
    }
    const std::size_t from = 70 * kBlock;
    for (std::size_t c = 0; c < 2; ++c)
        CHECK(std::equal(y[c].begin() + static_cast<long>(from), y[c].end(), ref[c].begin() + static_cast<long>(from)));
    if (stage_on()) CHECK(y != ref);
    return 0;
}

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream o;
    o << f.rdbuf();
    return o.str();
}

// (5) state: absent = 0, saved = reloaded.
int test_state() {
    const std::string old = read_file(std::string(FINISHER_GOLDEN_DIR) + "/classic_state_master_v3_pre_loud.json");
    CHECK(!old.empty() && old.find("\"loud\"") == std::string::npos && old.find("\"glue\"") != std::string::npos);
    std::string err;
    auto a = fin::make_processor(fin::Variant::Master);
    a->set_param(kMasterLoud, 77.0f);
    CHECK(sonora::native::load_state(*a, old, err) && a->param(kMasterLoud) == 0.0f);
    auto b = master(1.0f, 120.0f);
    const std::string saved = sonora::native::save_state(*b);
    CHECK(saved.find("\"loud\": 120") != std::string::npos);
    auto c = fin::make_processor(fin::Variant::Master);
    CHECK(sonora::native::load_state(*c, saved, err));
    for (std::uint32_t i = 0; i < c->descriptor().param_count; ++i) CHECK(c->param(i) == b->param(i));
    return 0;
}

// (11) mono renders, finite, latency unmoved by `loud`.
int test_mono() {
    const Planar x = pink_and_transients(1, 1.5);
    auto a = master(1.0f, 0.0f), b = master(1.0f, 200.0f);
    const Planar ya = render(*a, x), yb = render(*b, x);
    CHECK(!ya.empty() && !yb.empty() && a->latency() == b->latency());
    for (float v : yb[0]) CHECK(std::isfinite(v));
    if (stage_on()) CHECK(integrated_lufs(yb, kSkip / 2) > integrated_lufs(ya, kSkip / 2));
    return 0;
}

}  // namespace

int main() {
    std::printf("  loudness stage gate: %s\n", stage_on() ? "on" : "gated");
    const int failed =
        test_descriptor() + test_louder_and_denser() + test_monotone() + test_identity() + test_state() + test_mono();
    if (failed == 0) std::printf("test_native_finisher_modern_loudness_render: pass\n");
    return failed == 0 ? 0 : 1;
}
