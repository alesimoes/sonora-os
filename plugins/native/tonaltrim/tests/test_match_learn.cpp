// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Learn button (ADR-0385 amendment 5) and Low cut / High cut:
//   - a step up of `match_take` forgets and learns again, then holds;
//   - a host that hands the count over only after prepare() keeps what the
//     state restored;
//   - outside Low cut / High cut the correction is 0 dB.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "match_helpers.h"
#include "sonora/native/state.h"
#include "sonora/native/tonaltrim.h"

using namespace mt_test;
using namespace sonora::native;
using namespace sonora::native::tonaltrim_params;
namespace fs = std::filesystem;

namespace {

constexpr double kRate = 48000.0;
constexpr std::uint32_t kPeriod = 1u << 17, kBlock = 256;

double bump(double f, double fc) {
    const double x = std::log2(f / fc) / 0.6;
    return std::pow(10.0, 0.8 * std::exp(-0.5 * x * x)) / f;
}
double verse(double f) { return bump(f, 200.0); }
double chorus(double f) { return bump(f, 2000.0); }

std::vector<float> seconds_of(double (*shape)(double), unsigned seed, double seconds) {
    const double scale = 0.1 / rms_of(shaped_multisine(kPeriod, kRate, shape, 1.0, seed));
    const auto loop = shaped_multisine(kPeriod, kRate, shape, scale, seed);
    std::vector<float> x(static_cast<std::size_t>(seconds * kRate) / kBlock * kBlock);
    for (std::size_t i = 0; i < x.size(); ++i) x[i] = loop[i % loop.size()];
    return x;
}

std::vector<float> render(Processor& p, const std::vector<float>& x) {
    std::vector<float> y(x.size());
    const Transport tr;
    for (std::size_t pos = 0; pos + kBlock <= x.size(); pos += kBlock) {
        const float* in[1] = {&x[pos]};
        float* out[1] = {&y[pos]};
        const AudioBuffers io{in, out, nullptr, 1, 0, kBlock};
        p.process(io, nullptr, 0, tr);
    }
    return y;
}

std::unique_ptr<Processor> make(const std::string& file) {
    auto p = make_tonaltrim();
    std::string err;
    p->set_param(kMode, 1.0f);
    p->set_param(kTarget, 3.0f);
    if (!p->files()->load(0, file, err)) std::abort();
    return p;
}

int learn_button(const std::string& file) {
    auto p = make(file);
    CHECK(p->prepare(kRate, kBlock, 1));
    p->set_param(kMatchLock, 1.0f);
    p->set_param(kMatchTake, 1.0f);
    render(*p, seconds_of(verse, 5, 12.0));
    const std::string first = p->state_data()->save_data();
    CHECK(!first.empty());
    render(*p, seconds_of(chorus, 6, 12.0));
    CHECK(p->state_data()->save_data() == first);  // held

    p->set_param(kMatchTake, 2.0f);
    render(*p, seconds_of(chorus, 6, 2.0));
    CHECK(p->state_data()->save_data().empty());  // learning again
    render(*p, seconds_of(chorus, 6, 10.0));
    const std::string second = p->state_data()->save_data();
    CHECK(!second.empty() && second != first);
    p->set_param(kMatchTake, 1.0f);  // an undo
    render(*p, seconds_of(verse, 5, 1.0));
    CHECK(p->state_data()->save_data() == second);

    std::string err;
    auto late = make(file);
    CHECK(late->prepare(kRate, kBlock, 1));
    CHECK(late->state_data()->load_data(second, err));
    late->set_param(kMatchLock, 1.0f);
    late->set_param(kMatchTake, 2.0f);
    render(*late, seconds_of(verse, 5, 2.0));
    CHECK(late->state_data()->save_data() == second);
    return 0;
}

int cuts(const std::string&) {
    MatchEngine e;
    CHECK(e.prepare(kRate, 1));
    MatchParams mp;
    mp.low_hz = 500.0;
    mp.high_hz = 2000.0;
    e.set_params(mp);
    std::vector<double> t(e.grid_size());
    for (std::uint32_t i = 0; i < e.grid_size(); ++i) t[i] = -10.0 * std::log10(e.grid_hz()[i]);
    e.set_target(t.data(), nullptr);
    run_mono(e, seconds_of(verse, 5, 12.0), 12.0, kBlock);
    double outside = 0.0, inside = 0.0;
    for (std::uint32_t i = 0; i < e.grid_size(); ++i) {
        const double f = e.grid_hz()[i], g = std::fabs(e.applied_db()[i]);
        if (f < 500.0 / 1.5 || f > 2000.0 * 1.5) outside = std::max(outside, g);
        else if (f > 500.0 && f < 2000.0) inside = std::max(inside, g);
    }
    std::printf("cuts 500..2000 Hz: most applied inside %.2f dB, outside %.3g dB\n", inside, outside);
    CHECK(outside == 0.0 && inside > 0.5);
    return 0;
}

}  // namespace

int main() {
    const fs::path dir = fs::temp_directory_path() /
                         ("sonora_tonaltrim_learn_" + std::to_string(reinterpret_cast<std::uintptr_t>(&verse)));
    fs::create_directories(dir);
    const std::string file = (dir / "target.json").string();
    {
        std::string hz, db;
        for (int i = 0; i < 300; ++i) {
            const double f = 60.0 * std::pow(150.0, i / 299.0);
            hz += (i ? "," : "") + std::to_string(f);
            db += (i ? "," : "") + std::to_string(-10.0 * std::log10(f));
        }
        std::ofstream(file) << "{\"bands_hz\":[" << hz << "],\"db\":[" << db << "]}";
    }
    int r = learn_button(file);
    r = r != 0 ? r : cuts(file);
    std::error_code ec;
    fs::remove_all(dir, ec);
    if (r == 0) std::printf("test_native_tonaltrim_match_learn: pass\n");
    return r;
}
