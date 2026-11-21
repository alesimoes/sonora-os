// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tonematch renderer, generalised to Vocal Glue's natives (ADR-0312 §3):
// compressor, deesser, vocal_balance, reverb and delay render through the same
// code the host runs, offline, in blocks of 256, and
//  - the output lines up with the input whatever each processor's latency
//    (the lag of the best cross-correlation is 0);
//  - a reused renderer gives the same bits as a fresh one (the search renders
//    hundreds of times on the same stages);
//  - a parameter a plugin does not have is an error naming it;
//  - a compressor keyed from outside (the ducking) gives way to its key and
//    only to its key.
#include <cstdio>

#include "seat_space.h"
#include "seat_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::seattest;
namespace vg = sonora::analyze::vocalglue;
namespace tmt = ::sonora::analyze::tonematch;

namespace {

int lag_of(const Buf& in, const Buf& out) {
    int best_lag = 0;
    double best = -1e300;
    const std::size_t n = std::min<std::size_t>(in.size(), 30000);
    for (int lag = -16; lag <= 1500; ++lag) {
        double s = 0.0;
        for (std::size_t i = 16; i + 1600 < n; ++i) s += double(in[i]) * double(out[i + std::size_t(lag + 16) - 16]);
        if (s > best) {
            best = s;
            best_lag = lag;
        }
    }
    return best_lag;
}

void test_alignment() {
    const Buf x = voice([] {
        VoiceSpec v;
        v.seconds = 1.0;
        v.on_s = 0.9;
        v.gap_s = 0.05;
        v.seed = 21;
        return v;
    }());
    const std::vector<std::pair<const char*, ProposalStep>> cases = {
        {"compressor", step("compressor", {{"threshold", -30.0}, {"ratio", 3.0}, {"makeup", 3.0}})},
        // Ratio 1: the bell is the identity (deesser.h), so what is measured is the
        // renderer's alignment. A deep cut is a filter, and its group delay at
        // the voice's low end (a fraction of a sample) tips the integer lag.
        {"deesser", step("deesser", {{"threshold", -40.0}, {"ratio", 1.0}})},
        {"vocal_balance", step("vocal_balance", {{"depth", 40.0}})},
        {"saturator", step("saturator", {{"drive", 6.0}, {"mix", 40.0}, {"quality", 0.0}})},
    };
    for (const auto& c : cases) {
        const Buf y = through({c.second}, x);
        check(y.size() == x.size(), std::string(c.first) + ": same length");
        check(lag_of(x, y) == 0, std::string(c.first) + ": output lines up with the input, lag " + std::to_string(lag_of(x, y)));
        bool finite = true;
        for (float v : y) finite = finite && std::isfinite(v);
        check(finite, std::string(c.first) + ": finite output");
    }
}

void test_reuse_equals_fresh() {
    vg::SeatSpaceOptions o;
    o.vocal_rms_db = -20.0;
    const vg::SeatSpace space(o);
    vg::SeatPoint p = space.seed();
    p[vg::kDimDeessThr] = -12.0;
    p[vg::kDimSatDrive] = 4.0;
    p[vg::kDimVbDepth] = 30.0;
    p[vg::kDimLevel] = 3.0;
    const ChainProposal chain = space.chain(p);
    VoiceSpec vs;
    vs.seconds = 3.0;
    vs.bursts = true;
    vs.seed = 22;
    const Buf x = voice(vs);
    // Every step of the chain, the sends too (rendered as plain steps).
    ChainProposal flat;
    for (auto s : chain.steps) {
        s.target = StepTarget::Track;
        s.target_id.clear();
        s.send_db.reset();
        flat.steps.push_back(s);
    }
    std::vector<std::vector<float>> a(1, x), b(1, x), c(1, x);
    std::string err;
    tmt::NativeChainRenderer reused, fresh;
    check(reused.render_planar(flat, a, kRate, err), "first render: " + err);
    std::vector<std::vector<float>> warm(1, scaled(x, 6.0));
    check(reused.render_planar(flat, warm, kRate, err), "a different input in between: " + err);
    check(reused.render_planar(flat, b, kRate, err), "second render: " + err);
    check(fresh.render_planar(flat, c, kRate, err), "fresh render: " + err);
    check(a[0] == b[0], "a reused renderer repeats its own render bit for bit");
    check(b[0] == c[0], "a reused renderer gives the bits of a fresh one");
    check(reused.prepares() <= 8, "the stages were prepared once each, not per render: " + std::to_string(reused.prepares()));
}

void test_unknown_parameter() {
    tmt::NativeChainRenderer r;
    ChainProposal c;
    c.steps = {step("reverb", {{"no_such_knob", 1.0}})};
    std::vector<std::vector<float>> ch(1, Buf(4800, 0.1f));
    std::string err;
    check(!r.render_planar(c, ch, kRate, err) && err.find("no parameter 'no_such_knob'") != std::string::npos,
          "an unknown parameter is an error naming it: " + err);
    c.steps = {step("not_a_plugin", {})};
    err.clear();
    check(!r.render_planar(c, ch, kRate, err) && err.find("no native processor 'not_a_plugin'") != std::string::npos,
          "an unknown plugin is an error naming it: " + err);
}

double rms_db(const Buf& x, std::size_t from, std::size_t to) {
    double s = 0.0;
    for (std::size_t i = from; i < to; ++i) s += double(x[i]) * double(x[i]);
    return db10(s / double(to - from));
}

void test_keyed_compressor() {
    const std::size_t n = static_cast<std::size_t>(4.0 * kRate), half = n / 2;
    const Buf bed = scaled(pink(n, 31), -20.0);
    Buf key(n, 0.0f);
    const Buf k = scaled(pink(n, 32), -6.0);
    for (std::size_t i = half; i < n; ++i) key[i] = k[i];
    ChainProposal c;
    c.steps = {step("compressor", {{"threshold", -30.0}, {"ratio", 4.0}, {"attack", 5.0}, {"release", 100.0},
                                   {"makeup", 0.0}, {"external_sc", 1.0}})};
    std::vector<std::vector<float>> out(1, bed), keyed(1, key);
    tmt::NativeChainRenderer r;
    std::string err;
    check(r.render_planar(c, out, kRate, err, nullptr, &keyed), "keyed render: " + err);
    const std::size_t a0 = static_cast<std::size_t>(0.5 * kRate), a1 = half - static_cast<std::size_t>(0.2 * kRate);
    const std::size_t b0 = half + static_cast<std::size_t>(0.5 * kRate), b1 = n - static_cast<std::size_t>(0.2 * kRate);
    const double quiet_change = rms_db(out[0], a0, a1) - rms_db(bed, a0, a1);
    const double keyed_change = rms_db(out[0], b0, b1) - rms_db(bed, b0, b1);
    std::printf("seat renderer: bed change with the key silent %+.2f dB, with the key loud %+.2f dB\n", quiet_change, keyed_change);
    check(std::fabs(quiet_change) < 0.3, "a silent key leaves the bed alone");
    check(keyed_change < -3.0, "a loud key pulls the bed down");
}

}  // namespace

int main() {
    test_alignment();
    test_reuse_equals_fresh();
    test_unknown_parameter();
    test_keyed_compressor();
    if (failures()) std::fprintf(stderr, "%d check(s) failed\n", failures());
    return failures() ? 1 : 0;
}
