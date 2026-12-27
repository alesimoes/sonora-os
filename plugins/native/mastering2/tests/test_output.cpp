// SPDX-License-Identifier: GPL-3.0-or-later
//
// The two ends of the console (ADR-0389 sections 1 and 6; plan section 7, rows
// 6, 10 and 25): the input check, the A/B, the delta, the listening checks,
// and that none of them is heard offline.
#include <cstring>

#include "audition.h"
#include "sonora/mastering2/input_check.h"
#include "m2_test.h"
#include "routes.h"
#include "sonora/dsp/loudness.h"
#include "sonora/native/mastering2.h"

using namespace m2_test;
using namespace sonora::native;
namespace m2 = sonora::native::mastering2;

namespace {

constexpr double kFs = 48000.0;

// Beats over a tone: peaks well over the loudness.
Chans programme(double seconds, std::uint32_t seed) {
    const auto n = static_cast<std::size_t>(seconds * kFs);
    Chans x = noise(n, 0.04, seed);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i % 24000) / kFs;
        const double hit = 0.6 * std::exp(-t / 0.04) * std::sin(2.0 * kPi * 70.0 * t);
        const double tone = 0.08 * std::sin(2.0 * kPi * 440.3 * static_cast<double>(i) / kFs);
        for (auto& c : x) c[i] = static_cast<float>(c[i] + hit + tone);
    }
    return x;
}

double lufs(const Chans& x, std::size_t from) {
    sonora::dsp::LoudnessMeter m;
    m.prepare(kFs, static_cast<std::uint32_t>(x.size()), nullptr, false);
    const float* p[2] = {x[0].data() + from, x[1].data() + from};
    m.process(p, static_cast<std::uint32_t>(x[0].size() - from));
    return m.integrated_lufs();
}

m2::InputState state_of(const Chans& x) {
    m2::InputCheck c;
    const float* p[2] = {x[0].data(), x[1].data()};
    c.process(p, 2, static_cast<std::uint32_t>(x[0].size()));
    return c.state(lufs(x, 0), static_cast<double>(x[0].size()) / kFs);
}

void input_check() {
    const Chans clean = programme(10.0, 3u);
    CHECK(state_of(clean) == m2::kInputOk, "the clean programme is flagged");
    Chans clipped = clean;
    for (auto& c : clipped)
        for (float& v : c) v = std::max(-0.35f, std::min(0.35f, v));
    CHECK(state_of(clipped) == m2::kInputClipped, "clipped at -9 dBFS and not seen");
    // Limited: loud and dense, its peaks just under full scale and moving.
    Chans limited = noise(48000 * 10, 1.0, 9u);
    for (auto& c : limited)
        for (float& v : c) v = static_cast<float>(0.95 * std::tanh(1.5 * v) / std::tanh(1.5));
    CHECK(state_of(limited) == m2::kInputLimited, "limited and not seen");
}

void auditions() {
    const Chans x = programme(12.0, 5u);
    const auto make = [&](std::uint32_t index, float value) {
        auto p = make_mastering2();
        p->set_param(m2::kMacroLoud, 100.0f);
        if (index != 0) p->set_param(index, value);
        CHECK(p->prepare(kFs, 128, 2));
        return p;
    };
    auto plain = make(0, 0.0f);
    const Chans master = render(*plain, x);
    const std::uint32_t lat = plain->latency();

    // A/B: the input, sample-aligned, as loud as the master.
    auto ab = make(m2::kAb, 1.0f);
    const Chans a = render(*ab, x);
    const std::size_t from = static_cast<std::size_t>(6.0 * kFs);
    CHECK(std::fabs(lufs(a, from) - lufs(master, from)) < 0.2, "A is %.2f LU from B", lufs(a, from) - lufs(master, from));
    const std::size_t at = from + 100;
    double sxy = 0.0, sxx = 0.0;
    for (std::size_t i = at; i < at + 4800; ++i) {
        sxy += static_cast<double>(a[0][i + lat]) * x[0][i];
        sxx += static_cast<double>(x[0][i]) * x[0][i];
    }
    double residual = 0.0;
    for (std::size_t i = at; i < at + 4800; ++i) {
        residual = std::max(residual, std::fabs(a[0][i + lat] - sxy / sxx * x[0][i]));
    }
    // 100 ms of the same signal at one gain: what is left is the gain's drift.
    CHECK(residual < 0.01 * peak(x[0]), "A is not the delayed input: %g", residual);

    // Delta and A add up to the master.
    auto delta = make(m2::kDelta, 1.0f);
    const Chans d = render(*delta, x);
    double w = 0.0;
    for (std::size_t i = from; i < d[0].size(); ++i) w = std::max(w, std::fabs(double(d[0][i]) + a[0][i] - master[0][i]));
    CHECK(w < 1e-5, "delta + input against the master: %g", w);

    auto mono = make(m2::kCheck, m2::kCheckMono);
    const Chans m = render(*mono, x);
    CHECK(max_diff({m[0]}, {m[1]}, 0, 48000) == 0.0, "mono check is not mono");
    auto phone = make(m2::kCheck, m2::kCheckPhone);
    const Chans ph = render(*phone, x);
    const double low = db(tone_power(ph[0], kFs, 70.0, from, from + 48000) / tone_power(master[0], kFs, 70.0, from, from + 48000));
    CHECK(low < -40.0, "70 Hz through the phone: %.1f dB", low);

    // None of it is printed.
    for (const std::uint32_t index : {std::uint32_t(m2::kAb), std::uint32_t(m2::kDelta), std::uint32_t(m2::kCheck)}) {
        auto p = make(index, 1.0f);
        CHECK(max_diff(render(*p, x, 128, {}, true), master, 0) == 0.0, "parameter %u is heard offline", index);
    }
}

// Glue with its automatic make-up is glue, not level.
void glue_keeps_the_loudness() {
    const Chans x = programme(16.0, 11u);
    const auto make = [&](float on) {
        auto p = make_mastering2();
        p->set_param(m2::stage_on(m2::kStageGlue), on);
        for (std::uint32_t i = 0; i < m2::kRouteCount; ++i) {
            if (std::strcmp(m2::kRoutes[i].id, "s07_threshold") == 0) p->set_param(m2::kRouteBase + i, -30.0f);
        }
        CHECK(p->prepare(kFs, 128, 2));
        return p;
    };
    const auto from = static_cast<std::size_t>(8.0 * kFs);
    const double moved = lufs(render(*make(1.0f), x), from) - lufs(render(*make(0.0f), x), from);
    CHECK(std::fabs(moved) < 0.5, "the glue stage moves the loudness by %.2f LU", moved);
}

// The target and the ceiling follow the destination.
void destinations() {
    const Chans x = programme(4.0, 7u);
    for (const std::uint32_t d : {m2::kDestStreaming, m2::kDestCd, m2::kDestCustom}) {
        auto p = make_mastering2();
        p->set_param(m2::kDestination, static_cast<float>(d));
        p->set_param(m2::kCeilingDbtp, -4.0f);
        p->set_param(m2::kMacroLoud, 100.0f);
        p->set_param(m2::kRouteBase, 12.0f);  // the input trim
        CHECK(p->prepare(kFs, 128, 2));
        const Chans y = render(*p, x);
        const double want = d == m2::kDestCustom ? -4.0 : m2::kPresets[d].ceiling_dbtp;
        const double got = 20.0 * std::log10(peak(y[0]));
        CHECK(got <= want + 1e-3 && got > want - 1.0, "destination %u peaks at %.2f dBFS", d, got);
    }
}

}  // namespace

int main() {
    input_check();
    auditions();
    glue_keeps_the_loudness();
    destinations();
    return finish("mastering2 output");
}
