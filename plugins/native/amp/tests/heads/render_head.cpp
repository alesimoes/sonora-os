// SPDX-License-Identifier: GPL-3.0-or-later
//
// A head's render, to be listened to. Not a test.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <cstdlib>
#include <vector>
#include "cab_stage.h"
#include "heads/head_engine.h"
#include "heads/head_rig.h"
using namespace sonora;
using namespace sonora::native;
static double now_us() {
    return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
// To -18 dBFS over the 0.1 s windows within 25 dB of the loudest, so two
// renders compare at one level.
static void level_match(std::vector<float>& y) {
    constexpr std::size_t kWin = 4800;
    std::vector<double> e;
    double top = 0.0, sum = 0.0, peak = 0.0;
    std::size_t n = 0;
    for (std::size_t p = 0; p + kWin <= y.size(); p += kWin) {
        double s = 0.0;
        for (std::size_t i = 0; i < kWin; ++i) s += static_cast<double>(y[p + i]) * y[p + i];
        e.push_back(s / kWin);
        top = std::max(top, e.back());
    }
    for (double v : e)
        if (v > 3e-3 * top) sum += v, ++n;
    if (n == 0) return;
    for (float v : y) peak = std::max(peak, static_cast<double>(std::fabs(v)));
    const double g = std::min(std::pow(10.0, -18.0 / 20.0) / std::sqrt(sum / n), 0.95 / peak);
    for (float& v : y) v = static_cast<float>(g * v);
}
// amp-head-render in out voice channel [instances]
// in, out: raw mono float32 at 48 kHz. voice: the "voice" choice's index (5 razor
// to 13 apex); channel: 0 to 2. The head with its matched cabinet at fixed knobs
// (input +14.8 dB, gains 6, masters 5, the rest at noon, TIGHT 63), level-matched.
// With instances, times that many in turn per 128-sample block and writes nothing.
int main(int argc, char** argv) {
    if (argc < 5) return 64;
    const unsigned voice = std::atoi(argv[3]), channel = std::atoi(argv[4]);
    const int instances = argc > 5 ? std::atoi(argv[5]) : 0;
    amp::HeadSwitches sw; sw.channel = channel; sw.boost = true;
    const cabinets::Rig r = cabinets::rig(voice, {});
    const char* why = "";
    const amp::HeadSpec spec = amp::loaded_head(voice, sw, r, &why);
    const int n = std::max(instances, 1);
    std::vector<amp::HeadEngine> h(n); std::vector<cab::CabStage> cs(n);
    amp::HeadKnobs k;
    using K = amp::HeadKnob;
    auto set = [&](K a, double x) { k.pos[amp::at(a)] = x / 10.0; };
    for (K a : {K::Gain, K::Gain2, K::Gain3}) set(a, 6);
    for (K a : {K::Master, K::Master2, K::Master3}) set(a, 5);
    k.pos[amp::at(K::Bright)] = 0.0; k.pos[amp::at(K::Cut)] = 0.3; k.tight_hz = 63; k.gate_db = -80;
    for (int i = 0; i < n; ++i) {
        if (!h[i].prepare(spec, amp::HeadQuality::Eco, 48000, 1)) { std::fprintf(stderr, "%s %s\n", why, h[i].error()); return 1; }
        h[i].set_knobs(k, true); h[i].reset();
        if (!cs[i].prepare(amp::cab_setup(r, 1, 2.5), 48000, 1)) return 2;
    }
    FILE* f = std::fopen(argv[1], "rb"); if (!f) return 3;
    std::vector<float> x; float b[4096]; size_t got; while ((got = std::fread(b, 4, 4096, f)) > 0) x.insert(x.end(), b, b + got); std::fclose(f);
    const float in = float(std::pow(10.0, 14.8 / 20.0));
    for (float& s : x) s *= in;
    x.resize((x.size() + 127) / 128 * 128);
    std::vector<double> t;
    std::vector<float> y = x;
    for (size_t p = 0; p < x.size(); p += 128) {
        const double t0 = now_us();
        for (int i = 0; i < n; ++i) {
            float block[128]; std::copy(x.begin() + p, x.begin() + p + 128, block);
            for (int d = 0; d < 128; d += 16) {
                float* io[2] = {block + d, nullptr};
                h[i].set_knobs(k, false); h[i].process(io, 16); cs[i].process(io, 16);
            }
            std::copy(block, block + 128, y.begin() + p);
        }
        t.push_back(now_us() - t0);
    }
    if (instances > 0) {
        std::sort(t.begin(), t.end());
        std::printf("voice %u ch %u x%d: us/128 p50 %.0f p999 %.0f max %.0f\n", voice, channel, n, t[t.size() / 2], t[size_t(0.999 * (t.size() - 1))], t.back());
        return 0;
    }
    level_match(y);
    FILE* out = std::fopen(argv[2], "wb"); std::fwrite(y.data(), 4, y.size(), out); std::fclose(out);
    return 0;
}
