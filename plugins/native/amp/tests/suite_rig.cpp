// SPDX-License-Identifier: GPL-3.0-or-later
#include "suite_rig.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "../src/heads/head_rig.h"
#include "cab_model.h"
#include "sonora/cabinets/rig.h"
#include "sonora/native/amp.h"
#include "sonora/native/cab.h"
#include "sonora/native/response.h"

namespace sonora::native::suites::amp_rig {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;

constexpr double kFs = 48000.0;
constexpr std::uint32_t kRazor = static_cast<std::uint32_t>(amp::Voice::Razor);

std::unique_ptr<Amp> amp_at(std::uint32_t voice, const Config& config = {}) {
    auto p = make_amp_plugin();
    p->set_budget(amp::Budget{1e12, 1e12});
    measure::set(*p, "voice", static_cast<float>(voice));
    measure::apply(*p, config);
    p->prepare(kFs, 128, 2);
    return p;
}

bool plays(const Amp& p, std::uint32_t voice) { return static_cast<std::uint32_t>(p.status().voice) == voice; }

Chans input() { return measure::noise(kFs, -12.0, 0.25, 7u); }

double worst(const Chans& a, const Chans& b) {
    double m = a.size() == b.size() ? 0.0 : 1e9;
    for (std::size_t c = 0; c < a.size() && c < b.size(); ++c)
        for (std::size_t n = 0; n < a[c].size() && n < b[c].size(); ++n)
            m = std::max(m, static_cast<double>(std::fabs(a[c][n] - b[c][n])));
    return m;
}

std::vector<float> curve(const Amp& p, const std::vector<float>& hz) {
    std::vector<float> values(p.descriptor().param_count), db(hz.size());
    for (std::uint32_t i = 0; i < values.size(); ++i) values[i] = p.param(i);
    p.response()->frequency(ParamSnapshot{values.data(), static_cast<std::uint32_t>(values.size())}, kFs, hz.data(),
                            db.data(), static_cast<std::uint32_t>(hz.size()), -1);
    return db;
}

const std::vector<float> kHz = {40.0f, 100.0f, 400.0f, 1000.0f, 2500.0f, 5000.0f, 10000.0f};

const Config kMoved = {{"cab", 0.0f},     {"cab_shape", 2.0f},    {"cab_speaker", 3.0f},
                       {"cab_mic", 2.0f}, {"cab_position", 3.0f}, {"cab_distance", 20.0f},
                       {"cab_mic_on", 0.0f}};

}  // namespace

void older_voices_have_no_cabinet(Suite& s) {
    for (std::uint32_t voice = 0; voice < amp::kFirstHead; ++voice) {
        const std::string name = "voice " + std::to_string(voice);
        auto a = amp_at(voice), b = amp_at(voice, kMoved);
        const Chans x = input();
        const double d = worst(measure::render(*a, x), measure::render(*b, x));
        s.check(name + ": the cabinet's parameters change nothing", d, 0.0,
                d == 0.0 && a->latency() == b->latency(), "linear");
        const std::vector<float> db = curve(*a, kHz);
        const bool none = std::all_of(db.begin(), db.end(), [](float v) { return v == cab::kNoCurveDb; });
        s.check(name + ": no curve", none ? 0 : 1, 0, none, "");
    }
}

void every_head_is_a_rig(Suite& s) {
    for (std::uint32_t voice = amp::kFirstHead; voice < amp::kFirstHead + amp::kHeadCount; ++voice) {
        const std::string name = "voice " + std::to_string(voice);
        auto p = amp_at(voice);
        const bool ok = plays(*p, voice);
        s.check(name + ": plays with its cabinet", ok ? 0 : 1, 0, ok, "", p->notice());
        if (!ok) {
            s.check(name + ": a refused head says why", p->notice().empty() ? 1 : 0, 0, !p->notice().empty(), "");
            continue;
        }
        auto bare = amp_at(voice, {{"cab", 0.0f}});
        s.check(name + ": latency, cab off", bare->latency(), p->latency(), bare->latency() == p->latency(), "samples");
        const Chans x = input();
        const Chans first = measure::render(*p, x);
        p->reset();
        const double d = worst(first, measure::render(*p, x));
        s.check(name + ": the same after reset()", d, 0.0, d == 0.0, "linear");
    }
    const std::uint32_t latency = amp_at(kRazor)->latency();
    for (std::uint32_t shape = 1; shape <= cabinets::kShapeCount; ++shape) {
        auto p = amp_at(kRazor, {{"cab_shape", static_cast<float>(shape)}});
        s.check("latency, shape " + std::to_string(shape), p->latency(), latency,
                plays(*p, kRazor) && p->latency() == latency, "samples", p->notice());
    }
}

void cabinet_is_as_cabs(Suite& s) {
    const cabinets::Rig r = cabinets::rig(kRazor, {});
    auto with = amp_at(kRazor), bare = amp_at(kRazor, {{"cab", 0.0f}});
    auto box = make_cab_builtin();
    measure::apply(*box, {{"cabinet", static_cast<float>(r.cabinet)},
                          {"speaker", static_cast<float>(r.speaker)},
                          {"mic", static_cast<float>(r.mic)},
                          {"position", 1.0f},
                          {"distance", static_cast<float>(cabinets::kDefaultDistanceCm)}});
    box->prepare(kFs, 128, 2);
    const Chans x = input();
    const Chans rig = measure::render(*with, x);
    const Chans split = measure::render(*box, measure::render(*bare, x));
    const double peak = measure::peak(rig[0]);
    const double d = peak > 0.0 ? worst(rig, split) / peak : 1e9;
    s.check("cab on = cab off into AS Cab, same choices / peak", d, 1e-5, plays(*with, kRazor) && d <= 1e-5, "linear",
            with->notice());
}

void mic_and_cabinet_switch_off(Suite& s) {
    const Chans x = input();
    auto both = amp_at(kRazor), no_mic = amp_at(kRazor, {{"cab_mic_on", 0.0f}});
    auto bare = amp_at(kRazor, {{"cab", 0.0f}}), neither = amp_at(kRazor, {{"cab", 0.0f}, {"cab_mic_on", 0.0f}});
    const Chans with = measure::render(*both, x), flat = measure::render(*no_mic, x);
    const Chans head = measure::render(*bare, x);
    const double peak = measure::peak(with[0]);
    const double mic = worst(with, flat) / peak, box = worst(flat, head) / peak;
    s.check("mic off: the output moves / peak", mic, 1e-3, mic > 1e-3, "linear");
    s.check("mic off: the cabinet is still there / peak", box, 1e-3, box > 1e-3, "linear");
    const double d = worst(head, measure::render(*neither, x));
    s.check("cabinet and mic off: the head alone", d, 0.0, d == 0.0, "linear");
    s.check("mic off: latency", no_mic->latency(), both->latency(), no_mic->latency() == both->latency(), "samples");
    const bool drawn = curve(*both, kHz) != curve(*no_mic, kHz);
    s.check("mic off: the curve drawn moves", drawn ? 0 : 1, 0, drawn, "");
}

void speaker_loads_the_head(Suite& s) {
    const float other = cabinets::rig(kRazor, {}).speaker == 2 ? 3.0f : 2.0f;
    auto a = amp_at(kRazor, {{"cab", 0.0f}}), b = amp_at(kRazor, {{"cab", 0.0f}, {"cab_speaker", other}});
    const Chans x = input();
    const Chans ya = measure::render(*a, x);
    const double peak = measure::peak(ya[0]);
    const double d = peak > 0.0 ? worst(ya, measure::render(*b, x)) / peak : 0.0;
    s.check("cab off: another speaker moves the output / peak", d, 1e-3,
            plays(*a, kRazor) && plays(*b, kRazor) && d > 1e-3, "linear", a->notice());
}

void curve_is_the_cabinet(Suite& s) {
    for (std::uint32_t voice = amp::kFirstHead; voice < amp::kFirstHead + amp::kHeadCount; ++voice) {
        auto p = amp_at(voice);
        std::vector<float> want(kHz.size());
        const bool drawn = cab::miked_magnitude_db(
            amp::cab_setup(cabinets::rig(voice, {}), 1, cabinets::kDefaultDistanceCm), kHz.data(), want.data(),
            static_cast<std::uint32_t>(kHz.size()));
        const bool same = drawn && curve(*p, kHz) == want;
        s.check("voice " + std::to_string(voice) + ": the curve is its matched cabinet's", same ? 0 : 1, 0, same, "");
    }
    const std::vector<float> off = curve(*amp_at(kRazor, {{"cab", 0.0f}}), kHz);
    const bool none = std::all_of(off.begin(), off.end(), [](float v) { return v == cab::kNoCurveDb; });
    s.check("cab off: no curve", none ? 0 : 1, 0, none, "");
}

}  // namespace sonora::native::suites::amp_rig
