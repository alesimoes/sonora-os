// SPDX-License-Identifier: GPL-3.0-or-later
//
// The target wired into the processor (ADR-0333 5a, slice D): the "target"
// file slot, the target choice, the state that carries them, and what a bad
// file does. The processor is driven the way a host does (process() blocks);
// the files are written to a private temp folder.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <new>
#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "sonora/native/state.h"
#include "sonora/native/tonaltrim.h"
#include "sonora/tonaltrim/target.h"
#include "sonora/tonaltrim/target_slot.h"

using namespace sonora::native;
namespace fs = std::filesystem;
namespace tt = sonora::tonaltrim;
using namespace sonora::native::tonaltrim_params;

// Every operator new counts while g_counting is set, which render() does
// around process() only: loading a file (a control thread) may allocate, the
// audio thread may not (CLAUDE.md, real-time rules; plan test 11).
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
constexpr std::uint32_t kBlock = 128;
using Chans = std::vector<std::vector<float>>;

// Pink noise (Kellet's filter on white noise), scaled to `dbfs` RMS: close to
// the Neutral target, so a tilted target is audible instead of every band
// sitting on the 3 dB ceiling as white noise would.
Chans pink(double seconds, double dbfs, std::uint32_t seed) {
    const auto n = static_cast<std::size_t>(seconds * kFs);
    Chans x(2, std::vector<float>(n));
    std::uint32_t s = seed;
    for (std::size_t c = 0; c < 2; ++c) {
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
            x[c][i] = static_cast<float>(v);
            sum2 += v * v;
        }
        const double k = std::pow(10.0, dbfs / 20.0) / std::sqrt(sum2 / static_cast<double>(n));
        for (float& v : x[c]) v = static_cast<float>(v * k);
    }
    return x;
}

Chans sine(double hz, double seconds, double dbfs) {
    const auto n = static_cast<std::size_t>(seconds * kFs);
    Chans x(2, std::vector<float>(n));
    for (std::size_t i = 0; i < n; ++i) {
        const auto v = static_cast<float>(std::pow(10.0, dbfs / 20.0) * std::sin(6.283185307179586 * hz * i / kFs));
        x[0][i] = x[1][i] = v;
    }
    return x;
}

// A switch of one parameter at a block boundary (frame -> value).
struct Switch {
    std::size_t frame;
    std::uint32_t index;
    float value;
};

Chans render(Processor& p, const Chans& x, const std::vector<Switch>& switches = {}) {
    Chans y(2, std::vector<float>(x[0].size()));
    const Transport tr;
    for (std::size_t pos = 0; pos < x[0].size(); pos += kBlock) {
        for (const Switch& s : switches) {
            if (s.frame == pos) p.set_param(s.index, s.value);
        }
        const float* in[2] = {&x[0][pos], &x[1][pos]};
        float* out[2] = {&y[0][pos], &y[1][pos]};
        const AudioBuffers io{in, out, nullptr, 2, 0, kBlock};
        g_counting.store(true);
        p.process(io, nullptr, 0, tr);
        g_counting.store(false);
    }
    return y;
}

double max_diff(const Chans& a, const Chans& b) {
    double w = 0.0;
    for (std::size_t c = 0; c < 2; ++c) {
        for (std::size_t i = 0; i < a[c].size(); ++i) w = std::fmax(w, std::fabs(static_cast<double>(a[c][i]) - b[c][i]));
    }
    return w;
}

// Brightness: power of the first difference over the power of a 16-sample
// mean (about the octave bands above 1.5 kHz against those under 1.5 kHz).
double brightness_db(const std::vector<float>& y, std::size_t from) {
    double hf = 0.0, lf = 0.0;
    for (std::size_t i = from + 16; i < y.size(); ++i) {
        const double d = static_cast<double>(y[i]) - y[i - 1];
        double m = 0.0;
        for (int k = 0; k < 16; ++k) m += y[i - static_cast<std::size_t>(k)];
        hf += d * d;
        lf += (m / 16.0) * (m / 16.0);
    }
    return 10.0 * std::log10(hf / lf);
}

std::string write_file(const fs::path& dir, const std::string& name, const std::string& text) {
    const fs::path p = dir / name;
    std::ofstream f(p, std::ios::binary);
    f << text;
    return p.string();
}

std::string shape_json(double tilt_db_per_octave) {
    std::vector<double> hz, db;
    for (double f = 31.25; f <= 16000.0; f *= 2.0) {
        hz.push_back(f);
        db.push_back(tilt_db_per_octave * std::log2(f / 1000.0));
    }
    tt::TargetShape s;
    std::string err, text;
    if (!tt::target_from_points(hz, db, s, err) || !tt::target_to_json(s, text, err)) std::abort();
    return text;
}

// The file, when given, is loaded before prepare so that the first block
// already steers to it (a load into a running instance glides instead).
std::unique_ptr<Processor> strong(float target, const std::string& file = "") {
    auto p = make_tonaltrim();
    p->set_param(kDepth, 100.0f);
    p->set_param(kTonal, 100.0f);
    p->set_param(kMatch, 0.0f);  // on by default; an old state, compared below, has it off
    p->set_param(kTarget, target);
    std::string err;
    if (!file.empty() && !p->files()->load(0, file, err)) std::abort();
    if (!p->prepare(kFs, kBlock, 2)) std::abort();
    return p;
}

int test_choice_moves_the_tilt(const Chans& x) {
    auto neutral = strong(0.0f), warm = strong(1.0f), open = strong(2.0f);
    const std::size_t from = x[0].size() / 2;
    const double bn = brightness_db(render(*neutral, x)[0], from);
    const double bw = brightness_db(render(*warm, x)[0], from);
    const double bo = brightness_db(render(*open, x)[0], from);
    std::printf("  brightness: warm %.2f, neutral %.2f, open %.2f dB\n", bw, bn, bo);
    CHECK(bw < bn - 0.5);
    CHECK(bo > bn + 0.5);
    return 0;
}

int test_file_equals_its_shape(const Chans& x, const fs::path& dir) {
    // A saved shape that is the factory "open" curve sounds like the choice.
    tt::TargetShape open;
    std::string err, text;
    CHECK(tt::factory_target("open", open) && tt::target_to_json(open, text, err));
    auto from_file = strong(3.0f, write_file(dir, "open.json", text));
    CHECK(from_file->files() != nullptr && from_file->files()->slot_count() == 1);
    CHECK(std::string(from_file->files()->slot(0).id) == "target");
    auto choice = strong(2.0f);
    const double d = max_diff(render(*from_file, x), render(*choice, x));
    std::printf("  file(open) vs choice Open: max |diff| %.3g\n", d);
    CHECK_LE(d, 1e-4, "a file holding the factory shape against the factory choice");
    // No file loaded: File is Neutral.
    auto none = strong(3.0f), neutral = strong(0.0f);
    CHECK(max_diff(render(*none, x), render(*neutral, x)) == 0.0);
    return 0;
}

int test_state_round_trip(const Chans& x, const fs::path& dir) {
    const std::string path = write_file(dir, "bright.json", shape_json(1.0));
    auto a = strong(3.0f, path);
    std::string err;
    const std::string saved = save_state(*a);
    CHECK(saved.find("\"target\"") != std::string::npos);
    CHECK(saved.find("bright.json") != std::string::npos);

    auto b = make_tonaltrim();
    CHECK(load_state(*b, saved, err));
    CHECK(b->files()->path(0) == path);
    CHECK(b->param(kTarget) == 3.0f);
    CHECK(b->prepare(kFs, kBlock, 2));
    CHECK(save_state(*b) == saved);
    CHECK(max_diff(render(*a, x), render(*b, x)) == 0.0);

    // The shape matters: the same choice with the slot empty sounds different.
    auto d1 = strong(3.0f), d2 = strong(3.0f);
    CHECK(d2->files()->load(0, path, err));
    CHECK(max_diff(render(*d1, x), render(*d2, x)) > 1e-3);

    // A default slot is not written.
    CHECK(save_state(*strong(0.0f)).find("bright.json") == std::string::npos);
    // The empty path clears back to the default.
    CHECK(a->files()->load(0, "", err) && a->files()->path(0).empty());
    return 0;
}

// A state saved before `target` existed (nine parameters, no files) loads
// with Neutral, sounds like a fresh instance, and saves back with the new
// parameter at its default.
int test_pre_target_state(const Chans& x) {
    const std::string old_state =
        "{\"processor\": \"org.sonora.tonaltrim\", \"state_version\": 1, \"params\": {\"bypass\": 0, "
        "\"depth\": 100, \"range\": 3, \"speed\": 1, \"tonal\": 100, \"low\": 30, \"high\": 16000, "
        "\"stereo\": 0, \"match\": 0}}";
    auto p = make_tonaltrim();
    std::string err;
    CHECK(load_state(*p, old_state, err));
    CHECK(p->param(kTarget) == 0.0f);
    // What came later holds what that session was doing.
    CHECK(p->param(kMatch) == 0.0f && p->param(kRole) == 0.0f && p->param(kMatchLevel) == 0.0f);
    CHECK(make_tonaltrim()->param(kMatch) == 1.0f && make_tonaltrim()->param(kMatchLevel) == 1.0f);
    CHECK(p->files()->path(0).empty());
    CHECK(p->prepare(kFs, kBlock, 2));
    auto fresh = strong(0.0f);
    CHECK(max_diff(render(*p, x), render(*fresh, x)) == 0.0);
    const std::string again = save_state(*p);
    CHECK(again.find("\"target\"") != std::string::npos);
    auto q = make_tonaltrim();
    CHECK(load_state(*q, again, err) && save_state(*q) == again);
    return 0;
}

int test_bad_file_keeps_previous(const Chans& x, const fs::path& dir) {
    const std::string good = write_file(dir, "good.json", shape_json(-1.0));
    // Every way a file can be unusable, each refused with a reason.
    const std::vector<std::pair<const char*, std::string>> bad = {
        {"garbage.json", "this is not json"},
        {"keys.json", "{\"bands_hz\": [100,200,300,400,500,600,700,800,900], \"db\": [0,0,0,0,0,0,0,0,0], \"x\": 1}"},
        {"short.json", "{\"bands_hz\": [100, 200], \"db\": [1, 2]}"},
        {"nan.json", "{\"bands_hz\": [1,2,3,4,5,6,7,8,9], \"db\": [0,0,0,0,0,0,0,0,\"a\"]}"},
        {"empty.json", ""},
    };
    auto kept = strong(3.0f), clean = strong(3.0f);
    std::string err;
    CHECK(kept->files()->load(0, good, err) && clean->files()->load(0, good, err));
    for (const auto& b : bad) {
        err.clear();
        CHECK(!kept->files()->load(0, write_file(dir, b.first, b.second), err));
        CHECK(!err.empty());
        CHECK(kept->files()->path(0) == good);
    }
    // Just over the cap: refused by size, with the reason, previous kept.
    err.clear();
    const std::string huge = write_file(dir, "huge.json", std::string(tt::TargetSlot::kMaxFileBytes + 1, ' '));
    CHECK(!kept->files()->load(0, huge, err));
    CHECK(err.find("too large") != std::string::npos);
    CHECK(kept->files()->path(0) == good);
    err.clear();
    CHECK(!kept->files()->load(0, (dir / "missing.json").string(), err));
    CHECK(!err.empty());
    CHECK(kept->files()->path(0) == good);
    CHECK(!kept->files()->load(7, good, err));
    // A state that names a bad file is refused whole, and the shape stays.
    const std::string st = "{\"processor\": \"org.sonora.tonaltrim\", \"state_version\": 1, \"params\": {}, \"files\": {\"target\": \"" +
                           (dir / "garbage.json").string() + "\"}}";
    CHECK(!load_state(*kept, st, err));
    CHECK(!err.empty());
    CHECK(kept->files()->path(0) == good);
    // Audio: bit-identical to an instance that never saw a bad file.
    CHECK(max_diff(render(*kept, x), render(*clean, x)) == 0.0);
    return 0;
}

// Every 1.5 s the choice moves (Neutral, Open, File, Warm, Neutral) on a
// tone; the output may not step faster than the input's own slope allows,
// with the headroom of the 3 dB ceiling (x1.41) and a little for the FIR.
int test_switch_is_click_free(const fs::path& dir) {
    const Chans x = sine(1000.0, 8.0, -12.0);
    std::string err;
    auto p = strong(0.0f);
    CHECK(p->files()->load(0, write_file(dir, "tilt.json", shape_json(2.0)), err));
    const auto sec = static_cast<std::size_t>(kFs);
    const std::vector<Switch> sw = {{sec, kTarget, 2.0f}, {sec * 5 / 2, kTarget, 3.0f},
                                    {sec * 4, kTarget, 1.0f}, {sec * 11 / 2, kTarget, 0.0f}};
    g_allocations.store(0);
    const Chans y = render(*p, x, sw);
    std::printf("  allocations inside process() across four switches and a file taken over: %ld\n",
                g_allocations.load());
    CHECK(g_allocations.load() == 0);
    double dx = 0.0, dy = 0.0;
    for (std::size_t i = 2048; i + 1 < x[0].size(); ++i) {
        dx = std::fmax(dx, std::fabs(static_cast<double>(x[0][i + 1]) - x[0][i]));
        dy = std::fmax(dy, std::fabs(static_cast<double>(y[0][i + 1]) - y[0][i]));
    }
    std::printf("  switching on a tone: max step in %.5f, out %.5f (x%.3f)\n", dx, dy, dy / dx);
    CHECK_LE(dy / dx, 1.5, "output step over input step, across four target switches");
    return 0;
}

}  // namespace

int main() {
    const fs::path dir = fs::temp_directory_path() / ("sonora_tonaltrim_wire_" + std::to_string(std::rand()) + "_" +
                                                       std::to_string(reinterpret_cast<std::uintptr_t>(&dir)));
    fs::create_directories(dir);
    const Chans x = pink(dsp_quick() ? 8.0 : 12.0, -18.0, 5);
    int r = 0;
    r = r != 0 ? r : test_choice_moves_the_tilt(x);
    r = r != 0 ? r : test_file_equals_its_shape(x, dir);
    r = r != 0 ? r : test_state_round_trip(x, dir);
    r = r != 0 ? r : test_pre_target_state(x);
    r = r != 0 ? r : test_bad_file_keeps_previous(x, dir);
    r = r != 0 ? r : test_switch_is_click_free(dir);
    std::error_code ec;
    fs::remove_all(dir, ec);
    if (r == 0) std::printf("test_native_tonaltrim_wire: pass\n");
    return r;
}
