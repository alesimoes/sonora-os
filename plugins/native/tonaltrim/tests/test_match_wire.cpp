// SPDX-License-Identifier: GPL-3.0-or-later
//
// Match mode wired into the processor (plan tonaltrim.match_mode): `mode` is
// read at prepare() and declares the latency, taps / 2, which an impulse
// measures exactly; the adaptive default is unchanged; one target file feeds
// both modes; the File target steers the track; process() allocates nothing.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "check.h"
#include "signals.h"
#include "sonora/native/tonaltrim.h"

using namespace sonora::native;
using namespace sonora::native::tonaltrim_params;
namespace fs = std::filesystem;

namespace {
std::atomic<bool> g_counting{false};
std::atomic<long> g_allocations{0};
}  // namespace

void* operator new(std::size_t n) {
    if (g_counting.load(std::memory_order_relaxed)) g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {

constexpr double kFs = 48000.0;
constexpr std::uint32_t kBlock = 256;
using Chans = std::vector<std::vector<float>>;

Chans render(Processor& p, const Chans& x) {
    Chans y(2, std::vector<float>(x[0].size()));
    const Transport tr;
    for (std::size_t pos = 0; pos + kBlock <= x[0].size(); pos += kBlock) {
        const float* in[2] = {&x[0][pos], &x[1][pos]};
        float* out[2] = {&y[0][pos], &y[1][pos]};
        const AudioBuffers io{in, out, nullptr, 2, 0, kBlock};
        g_counting.store(true);
        p.process(io, nullptr, 0, tr);
        g_counting.store(false);
    }
    return y;
}

// Pink noise (Kellet's filter on a seeded white source), -18 dBFS RMS.
Chans pink(double seconds, std::uint32_t seed) {
    const auto n = static_cast<std::size_t>(seconds * kFs) / kBlock * kBlock;
    Chans x(2, std::vector<float>(n));
    std::uint32_t s = seed;
    for (auto& ch : x) {
        double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0, sum2 = 0;
        for (std::size_t i = 0; i < n; ++i) {
            s = s * 1664525u + 1013904223u;
            const double w = (s >> 8) * (1.0 / 8388608.0) - 1.0;
            b0 = 0.99886 * b0 + w * 0.0555179;
            b1 = 0.99332 * b1 + w * 0.0750759;
            b2 = 0.96900 * b2 + w * 0.1538520;
            b3 = 0.86650 * b3 + w * 0.3104856;
            b4 = 0.55000 * b4 + w * 0.5329522;
            b5 = -0.7616 * b5 - w * 0.0168980;
            const double v = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362;
            b6 = w * 0.115926;
            ch[i] = static_cast<float>(v);
            sum2 += v * v;
        }
        const double k = std::pow(10.0, -18.0 / 20.0) / std::sqrt(sum2 / static_cast<double>(n));
        for (float& v : ch) v = static_cast<float>(v * k);
    }
    return x;
}

// Power in dB of a band-pass (Q 1.4) around hz over the samples from `from`. The
// first-difference brightness below is dominated by 10-20 kHz, which Match
// leaves alone (it fades to 0 dB beyond 8.4 kHz), so it cannot see a match.
double band_db(const std::vector<float>& y, std::size_t from, double hz) {
    tt_test::BandPass bp(hz, 1.4, kFs);
    double s = 0.0;
    for (std::size_t i = 0; i < y.size(); ++i) {
        const double v = bp.next(y[i]);
        if (i >= from) s += v * v;
    }
    return 10.0 * std::log10(s / static_cast<double>(y.size() - from));
}

std::string write_file(const fs::path& dir, const std::string& name, const std::string& text) {
    const fs::path p = dir / name;
    std::ofstream(p, std::ios::binary) << text;
    return p.string();
}

// 300 log-spaced points from `low` to `high` Hz rising `tilt` dB per octave (on top
// of whatever the input has), every weight 1; more points than the adaptive
// reader takes.
std::string dense_tilt_json(double tilt, double low = 60.0, double high = 9000.0) {
    std::string hz = "[", db = "[", w = "[";
    for (int i = 0; i < 300; ++i) {
        const double f = low * std::pow(high / low, i / 299.0);
        const char* sep = i ? "," : "";
        char b[64];
        std::snprintf(b, sizeof b, "%.6f", f);
        hz += sep + std::string(b);
        std::snprintf(b, sizeof b, "%.6f", tilt * std::log2(f / 1000.0) - 3.0 * std::log2(f / 1000.0));
        db += sep + std::string(b);
        w += sep + std::string("1");
    }
    return "{\"bands_hz\":" + hz + "],\"db\":" + db + "],\"weight\":" + w + "]}";
}

std::unique_ptr<Processor> make(float mode, const std::string& file = "", float target = 3.0f) {
    auto p = make_tonaltrim();
    p->set_param(kMode, mode);
    p->set_param(kMatchDepth, 100.0f);
    p->set_param(kMatchAverage, 1.0f);  // the least: the engine still learns 8 s, then holds
    p->set_param(kTarget, target);
    std::string err;
    if (!file.empty() && !p->files()->load(0, file, err)) {
        std::fprintf(stderr, "load: %s\n", err.c_str());
        std::abort();
    }
    if (!p->prepare(kFs, kBlock, 2)) std::abort();
    return p;
}

// The delay of a unit impulse through process(), by its largest sample.
std::uint32_t measured_delay(Processor& p) {
    const std::uint32_t frames = (p.latency() + 1024 + kBlock - 1) / kBlock * kBlock;
    Chans x(2, std::vector<float>(frames, 0.0f));
    x[0][0] = x[1][0] = 1.0f;
    const Chans y = render(p, x);
    std::uint32_t peak = 0;
    for (std::uint32_t i = 0; i < frames; ++i)
        if (std::fabs(y[0][i]) > std::fabs(y[0][peak])) peak = i;
    return peak;
}

int test_latency_and_default() {
    auto adaptive = make(0.0f);
    CHECK(adaptive->latency() == 256);  // Live: hop 128 + 256 taps / 2, as before
    auto m = make(1.0f);
    CHECK(m->latency() == 4096);  // 8192 taps / 2 at 48 kHz
    CHECK(measured_delay(*m) == m->latency());
    // Reconfiguring: a running instance keeps its latency until prepare().
    auto q = make(0.0f);
    q->set_param(kMode, 1.0f);
    CHECK(q->latency() == 256);
    CHECK(q->prepare(kFs, kBlock, 2) && q->latency() == 4096);
    for (double rate : {44100.0, 96000.0}) {
        auto p = make_tonaltrim();
        p->set_param(kMode, 1.0f);
        CHECK(p->prepare(rate, kBlock, 2));
        std::printf("mode Match at %.0f Hz: latency %u samples\n", rate, p->latency());
        CHECK(p->latency() >= 4096 && (p->latency() & (p->latency() - 1)) == 0);
    }
    return 0;
}

int test_file_steers_and_no_alloc(const fs::path& dir) {
    // Nothing is designed from under 8 s of signal; the filter is in by 9 s.
    const Chans x = pink(dsp_quick() ? 13.0 : 16.0, 7);
    const std::string file = write_file(dir, "tilt.json", dense_tilt_json(6.0));  // 6 dB/oct above the pink input
    auto flat = make(1.0f, "", 0.0f);  // no File target: Match holds 0 dB
    auto steered = make(1.0f, file);
    const auto from = static_cast<std::size_t>(9.5 * kFs);
    const std::uint32_t lat = steered->latency();
    g_allocations.store(0);
    const Chans yf = render(*flat, x);
    const Chans ys = render(*steered, x);
    std::printf("Match, File target: allocations in process() %ld\n", g_allocations.load());
    CHECK(g_allocations.load() == 0);
    // No target: the stream, delayed.
    double worst = 0.0;
    for (std::size_t i = from; i < x[0].size(); ++i) worst = std::max(worst, static_cast<double>(std::fabs(yf[0][i] - x[0][i - lat])));
    CHECK_LE(worst, 1e-4, "Match without a File target against the delayed input");
    // The target rises 6 dB/octave against the pink input, capped at the
    // default match_range (+-12 dB): 4.5 kHz goes up and 150 Hz down.
    const double tf = band_db(yf[0], from, 4500.0) - band_db(yf[0], from, 150.0);
    const double ts = band_db(ys[0], from, 4500.0) - band_db(ys[0], from, 150.0);
    std::printf("Match, File target: 4.5 kHz minus 150 Hz %.2f -> %.2f dB\n", tf, ts);
    CHECK(ts > tf + 6.0);
    for (std::size_t c = 0; c < 2; ++c)
        for (float v : ys[c]) CHECK(std::isfinite(v));
    return 0;
}

int test_one_file_two_modes(const fs::path& dir) {
    // A dense file with weights is not an adaptive target, yet the slot takes
    // it (Match reads it) and reports its path; a file neither reads is refused.
    auto p = make_tonaltrim();
    std::string err;
    const std::string dense = write_file(dir, "dense.json", dense_tilt_json(2.0));
    CHECK(p->files()->load(0, dense, err));
    CHECK(p->files()->path(0) == dense);
    const std::string bad = write_file(dir, "bad.json", "{\"nope\": 1}");
    CHECK(!p->files()->load(0, bad, err) && !err.empty());
    CHECK(p->files()->path(0) == dense);
    CHECK(p->files()->load(0, "", err) && p->files()->path(0).empty());
    return 0;
}

// With a reference as wide as the mix (what a file does not cover is left
// alone), the Mix band reaches above the guitar band (which is flat by 8.4 kHz), and
// its learned measurement survives a load that comes before prepare().
int test_mix_band(const fs::path& dir) {
    const Chans x = pink(dsp_quick() ? 13.0 : 16.0, 11);
    const std::string file = write_file(dir, "mixtilt.json", dense_tilt_json(3.0, 20.0, 20000.0));
    const auto from = static_cast<std::size_t>(9.5 * kFs);
    auto flat = make(1.0f, "", 0.0f);
    auto p = make(1.0f, file);
    p->set_param(kMatchBand, 1.0f);
    CHECK(p->prepare(kFs, kBlock, 2));
    g_allocations.store(0);
    const Chans yf = render(*flat, x);
    const Chans y = render(*p, x);
    CHECK(g_allocations.load() == 0);
    const double tf = band_db(yf[0], from, 12000.0) - band_db(yf[0], from, 1000.0);
    const double ts = band_db(y[0], from, 12000.0) - band_db(y[0], from, 1000.0);
    std::printf("Match, Mix band: 12 kHz minus 1 kHz %.2f -> %.2f dB\n", tf, ts);
    CHECK(ts > tf + 6.0);
    const std::string saved = p->state_data()->save_data();
    CHECK(!saved.empty());
    auto q = make(1.0f, file);
    q->set_param(kMatchBand, 1.0f);
    std::string err;
    CHECK(q->state_data()->load_data(saved, err));
    CHECK(q->prepare(kFs, kBlock, 2));
    CHECK(q->state_data()->save_data() == saved);
    return 0;
}

}  // namespace

int main() {
    const fs::path dir = fs::temp_directory_path() / ("sonora_tonaltrim_match_wire_" + std::to_string(std::rand()) + "_" +
                                                       std::to_string(reinterpret_cast<std::uintptr_t>(&dir)));
    fs::create_directories(dir);
    int r = test_latency_and_default();
    r = r != 0 ? r : test_one_file_two_modes(dir);
    r = r != 0 ? r : test_file_steers_and_no_alloc(dir);
    r = r != 0 ? r : test_mix_band(dir);
    std::error_code ec;
    fs::remove_all(dir, ec);
    if (r == 0) std::printf("test_native_tonaltrim_match_wire: pass\n");
    return r;
}
