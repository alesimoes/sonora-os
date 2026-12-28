// SPDX-License-Identifier: GPL-3.0-or-later
#include "suite_voices.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "../src/cab_field.h"
#include "sonora/native/cab.h"
#include "sonora/native/state.h"

namespace sonora::native::suites::cab_voices {

namespace {

using measure::Chans;
using measure::Suite;

constexpr int kCabinets = 6, kMics = 3, kPositions = 3;

std::unique_ptr<Cab> cab_at(double fs, const measure::Config& config = {}) {
    auto p = make_cab_builtin();
    measure::apply(*p, config);
    p->prepare(fs, 128, 2);
    return p;
}

Chans impulse(double fs) {
    Chans x = measure::silence(fs, 0.25);
    x[0][0] = x[1][0] = 1.0f;
    return x;
}

double worst(const Chans& a, const Chans& b) {
    double m = 0.0;
    for (std::size_t c = 0; c < a.size() && c < b.size(); ++c)
        for (std::size_t n = 0; n < a[c].size() && n < b[c].size(); ++n)
            m = std::max(m, static_cast<double>(std::fabs(a[c][n] - b[c][n])));
    return m;
}

// The figure cabinet_response() is levelled by, from the rendered response.
double band_level_db(const std::vector<float>& h, double fs) {
    double sum = 0.0;
    int count = 0;
    for (double f = 100.0; f <= 5000.0; f *= std::exp2(1.0 / 12.0)) {
        sum += std::pow(10.0, measure::response_db_deg(h, f, fs).first / 10.0);
        ++count;
    }
    return 10.0 * std::log10(sum / count);
}

}  // namespace

void old_sessions(Suite& s) {
    const double fs = 48000.0;
    const Chans x = measure::noise(fs, -12.0, 0.25, 31u);
    const Chans want = measure::render(*cab_at(fs), x);
    auto old = make_cab_builtin();
    measure::set(*old, "cabinet", 4.0f);  // the state must put them back
    measure::set(*old, "low_cut", 200.0f);
    std::string err;
    const bool loaded = load_state(*old,
                                   R"({"processor":"org.sonora.cab","state_version":2,"params":)"
                                   R"({"bypass":0,"output":0,"mix":100,"trim":0,"normalise":0}})",
                                   err);
    old->prepare(fs, 128, 2);
    s.check("a state from before the cabinets: loads, on Own, cuts out", loaded ? old->param(cab::kCabinet) : 1.0, 0.0,
            loaded && old->param(cab::kCabinet) == 0.0f && old->param(cab::kLowCut) == 20.0f &&
                old->param(cab::kHighCut) == 20000.0f && old->builtin(),
            "", err);
    s.check_le("a state from before the cabinets: against a new insert, max |difference|",
               worst(want, measure::render(*old, x)), 0.0, "linear");

    // The same response through make_cab(), which has neither: the cuts at
    // their stops, the microphone and the position touch nothing.
    std::vector<float> ir(480);
    for (std::size_t i = 0; i < ir.size(); ++i)
        ir[i] = static_cast<float>(std::exp(-static_cast<double>(i) / 60.0) * std::cos(0.2 * static_cast<double>(i)));
    auto bare = make_cab();
    bare->load_ir(ir.data(), ir.size(), fs);
    bare->prepare(fs, 128, 2);
    auto own = make_cab_builtin();
    measure::apply(*own, {{"mic", 1.0f}, {"position", 2.0f}});
    own->load_ir(ir.data(), ir.size(), fs);
    own->prepare(fs, 128, 2);
    s.check_le("a loaded response on Own: against a cabinet without the new controls, max |difference|",
               worst(measure::render(*bare, x), measure::render(*own, x)), 0.0, "linear");
    s.check("make_cab() has none of them", make_cab()->descriptor().param_count, cab::kBaseParamCount,
            make_cab()->descriptor().param_count == cab::kBaseParamCount, "");
}

void every_cabinet(Suite& s) {
    const double fs = 48000.0;
    std::vector<Chans> seen;
    double off = 0.0, peak = 0.0, top = -200.0, bottom = -200.0;
    for (int c = 1; c <= kCabinets; ++c)
        for (int m = 0; m < kMics; ++m)
            for (int p = 0; p < kPositions; ++p) {
                auto cabinet = cab_at(fs, {{"cabinet", static_cast<float>(c)}, {"mic", static_cast<float>(m)},
                                           {"position", static_cast<float>(p)}});
                Chans y = measure::render(*cabinet, impulse(fs));
                off = std::max(off, std::fabs(band_level_db(y[0], fs)));
                peak = std::max(peak, static_cast<double>(cabinet->latency()));
                top = std::max(top, measure::response_db_deg(y[0], 12000.0, fs).first);
                bottom = std::max(bottom, measure::response_db_deg(y[0], 25.0, fs).first);
                seen.push_back(std::move(y));
            }
    s.check_le("54 cabinets: average level from 100 Hz to 5 kHz, furthest from 0 dB", off, 1.0, "dB");
    s.check_le("54 cabinets: latency", peak, 0.0, "samples");
    s.check_le("54 cabinets: most at 12 kHz, a speaker does not reach it", top, -8.0, "dB");
    s.check_le("54 cabinets: most at 25 Hz, under the box", bottom, -8.0, "dB");
    double nearest = 1e9;
    for (std::size_t a = 0; a < seen.size(); ++a)
        for (std::size_t b = a + 1; b < seen.size(); ++b) nearest = std::min(nearest, worst(seen[a], seen[b]));
    s.check("54 cabinets: the two most alike differ by", nearest, 1e-3, nearest >= 1e-3, "linear", "at least");

    for (int c = 1; c <= kCabinets; ++c) {
        const Chans& at48 = seen[static_cast<std::size_t>((c - 1) * kMics * kPositions)];
        double d = 0.0;
        for (double other : {44100.0, 96000.0}) {
            auto cabinet = cab_at(other, {{"cabinet", static_cast<float>(c)}, {"position", 0.0f}});
            const Chans y = measure::render(*cabinet, impulse(other));
            for (double f : {80.0, 400.0, 1000.0, 2500.0, 5000.0, 9000.0})
                d = std::max(d, std::fabs(measure::response_db_deg(y[0], f, other).first -
                                          measure::response_db_deg(at48[0], f, fs).first));
        }
        s.check_le("cabinet " + std::to_string(c) + ": 44.1 and 96 kHz against 48, 80 Hz to 9 kHz", d, 0.5, "dB");
    }
    // The cap beams the highs, the cone does not; the ribbon has fewer.
    const auto high = [&](std::size_t k) { return measure::response_db_deg(seen[k][0], 5000.0, fs).first; };
    s.check("position: Cap over Cone at 5 kHz", high(0) - high(2), 4.0, high(0) - high(2) >= 4.0, "dB", "at least");
    s.check("microphone: Dynamic over Ribbon at 5 kHz", high(1) - high(4), 4.0, high(1) - high(4) >= 4.0, "dB",
            "at least");
}

void cuts(Suite& s) {
    const double fs = 48000.0;
    const auto response = [&](const measure::Config& config, double f) {
        const Chans flat = measure::render(*cab_at(fs, {{"cabinet", 4.0f}}), impulse(fs));
        measure::Config with = config;
        with.push_back({"cabinet", 4.0f});
        const Chans y = measure::render(*cab_at(fs, with), impulse(fs));
        return measure::response_db_deg(y[0], f, fs).first - measure::response_db_deg(flat[0], f, fs).first;
    };
    s.check_le("low cut at 200 Hz: |gain at 200 Hz + 3 dB|", std::fabs(response({{"low_cut", 200.0f}}, 200.0) + 3.01),
               0.3, "dB");
    s.check_le("low cut at 200 Hz: gain at 50 Hz", response({{"low_cut", 200.0f}}, 50.0), -22.0, "dB");
    s.check_le("high cut at 4 kHz: |gain at 4 kHz + 3 dB|", std::fabs(response({{"high_cut", 4000.0f}}, 4000.0) + 3.01),
               0.3, "dB");
    s.check_le("high cut at 4 kHz: gain at 12 kHz", response({{"high_cut", 4000.0f}}, 12000.0), -16.0, "dB");

    // Both in and out again under a tone; a step would show above 5 kHz.
    auto p = cab_at(fs, {{"cabinet", 4.0f}});
    const std::uint32_t low = measure::param_index(*p, "low_cut"), high = measure::param_index(*p, "high_cut");
    const Chans x = measure::zipper_tone(fs, 1.5);
    const Chans y = measure::render(*p, x, {{24000, low, 400.0f}, {33000, high, 3000.0f}, {42000, low, 20.0f},
                                            {51000, high, 20000.0f}});
    s.check_le("cuts in and out under a tone: residue over 5 kHz",
               measure::to_db(measure::hf_residue_peak(y[0], fs, 20000)), -60.0, "dBFS");
}

void response_kept(Suite& s) {
    const double fs = 48000.0;
    const Chans x = measure::noise(fs, -12.0, 0.2, 9u);
    const std::vector<float> ir = {0.0f, 0.5f, 0.25f, -0.125f};
    auto p = cab_at(fs, {{"cabinet", 2.0f}});
    const Chans before = measure::render(*p, x);
    const bool ok = p->load_ir(ir.data(), ir.size(), fs) == Cab::LoadResult::Ok &&
                    p->load_ir(ir.data(), ir.size(), fs) == Cab::LoadResult::Ok;
    p->reset();
    s.check("a response loaded while a computed cabinet plays: taken", ok ? 0.0 : 1.0, 0.0, ok, "");
    s.check_le("and the cabinet is what it was, max |difference|", worst(before, measure::render(*p, x)), 0.0, "linear");
    measure::set(*p, "cabinet", 0.0f);
    p->prepare(fs, 128, 2);
    auto bare = make_cab();
    bare->load_ir(ir.data(), ir.size(), fs);
    bare->prepare(fs, 128, 2);
    s.check_le("back at Own: the loaded response, max |difference|",
               worst(measure::render(*bare, x), measure::render(*p, x)), 0.0, "linear");
}

void shapes(Suite& s) {
    // Figures written here, so the check stands on the geometry alone.
    cab::SpeakerModel speaker{};
    speaker.cone_radius_m = dsp::assumed(0.13);
    speaker.cone_depth_m = dsp::assumed(0.045);
    speaker.breakup_hz = dsp::assumed(1300.0);
    cab::BoxModel box{};
    box.width_m = dsp::assumed(0.77);
    box.height_m = dsp::assumed(0.755);
    box.depth_m = dsp::assumed(0.36);
    const cabinets::CabinetInfo one{0, "", cabinets::Back::Closed, false, 1, 1, 1, {{0.5, 0.5, 0.2}}, 0};
    const auto rise = [&](double cm) {
        const cab::CabField cardioid(speaker, box, one, {0.5, 0.6, 0.0, cm});
        const cab::CabField pressure(speaker, box, one, {0.0, 0.6, 0.0, cm});
        return 20.0 * std::log10(cardioid.magnitude(100.0) / pressure.magnitude(100.0));
    };
    const double near = rise(0.0), mid = rise(10.0), far = rise(30.0);
    s.check("cardioid at the grille: bass rise at 100 Hz, at least", near, 3.0, near >= 3.0, "dB", "at least");
    s.check_le("cardioid at the grille: bass rise at 100 Hz, at most", near, 10.0, "dB");
    s.check("the rise falls with distance", near - far, 1.0, near > mid && mid > far && near - far >= 1.0, "dB",
            "at least");

    // Every shape whose parts are written: the curve drawn is the response's.
    double off = 0.0;
    for (std::uint32_t c = cabinets::kFirstShape; c <= cabinets::kCabinetCount; ++c) {
        const cab::CabSetup setup{c};
        const float hz[] = {80.0f, 200.0f, 500.0f, 1000.0f, 2500.0f, 5000.0f};
        float db[6];
        if (!cab::miked_magnitude_db(setup, hz, db, 6)) continue;
        const std::vector<float> h = cab::miked_response(setup);
        for (int i = 0; i < 6; ++i)
            off = std::max(off, std::fabs(measure::response_db_deg(h, hz[i], cab::kBuiltinRate).first - db[i]));
    }
    s.check_le("shapes: response against the curve, 80 Hz to 5 kHz", off, 0.5, "dB");
}

}  // namespace sonora::native::suites::cab_voices
