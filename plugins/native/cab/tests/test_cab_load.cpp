// SPDX-License-Identifier: GPL-3.0-or-later
//
// A speaker in its box as an amplifier's load (ADR-0417 section 9): the
// coils, then every shape with every speaker. A pair without a load fails.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "cab_load.h"
#include "sonora/cabinets/rig.h"

namespace {

using namespace sonora;
using namespace sonora::native;

int failures = 0;

void check(bool ok, const char* what, std::uint32_t a = 0, std::uint32_t b = 0) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s (%u, %u)\n", what, a, b);
}

bool near(double a, double b, double rel) { return std::fabs(a - b) <= rel * std::fabs(b); }

// Each coil with a free-air resonance beside it, against its points.
void coils() {
    for (std::uint32_t n = 1; n <= cabinets::kSpeakerCount; ++n) {
        const cab::CoilModel k = cab::coil(n);
        check(k.dc_ohms.v > 0.0 && k.peak_ohms.v > k.dc_ohms.v && k.l1_h.v > 0.0 && k.l2_h.v > 0.0 &&
                  k.r2_ohms.v > 0.0,
              "coil is written", n);
        check(k.dc_ohms.v < cabinets::kSpeakers[n - 1].ohms, "Re under nominal", n);
        const double ratio = k.peak_ohms.v / k.dc_ohms.v, q = 0.7;
        dsp::SpeakerLoad l;
        l.r_coil = k.dc_ohms;
        l.l_coil = k.l1_h;
        l.l_eddy = k.l2_h;
        l.r_eddy = k.r2_ohms;
        l.resonance_hz = dsp::sourced(cabinets::kSpeakers[n - 1].resonance_hz);
        l.q_mechanical = dsp::assumed(q * ratio);
        l.q_electrical = dsp::assumed(q / (1.0 - 1.0 / ratio));
        double worst = 0.0;
        std::uint32_t count = 0;
        for (const cab::ImpedancePoint& p : k.published) {
            if (!(p.hz > 0.0)) break;
            ++count;
            worst = std::max(worst, std::fabs(cab::load_ohms(l, p.hz) / p.ohms - 1.0));
        }
        std::printf("speaker %u: %u points, worst %.2f %%\n", n, count, 100.0 * worst);
        check(count > 0 && worst < 0.03, "fit against its points", n);
        check(near(cab::load_ohms(l, l.resonance_hz.v), k.peak_ohms.v, 0.05), "peak ohms", n);
    }
    check(cab::coil(0).dc_ohms.v == 0.0 && cab::coil(cabinets::kSpeakerCount + 1).dc_ohms.v == 0.0, "no such coil");
}

void stiffening() {
    cab::SpeakerModel s{};
    cab::BoxModel b{};
    s.vas_litres = dsp::assumed(60.0);
    b.litres_per_speaker = dsp::assumed(20.0);
    check(near(cab::box_stiffening(s, b, cabinets::Back::Closed), 2.0, 1e-12), "closed box");
    check(cab::box_stiffening(s, b, cabinets::Back::Open) == 1.0, "open box");
}

// True if the pair's parts are written.
bool pair(std::uint32_t c, std::uint32_t n) {
    const cab::SpeakerModel s = cab::kSpeakerModels[n - 1]();
    const cab::BoxModel b = cab::kBoxModels[c - cabinets::kFirstShape]();
    const bool written = s.fs_hz.v > 0.0 && b.litres_per_speaker.v > 0.0;
    const double nominal = cabinets::kSpeakers[n - 1].ohms;
    dsp::SpeakerLoad l, half;
    l.r_coil = dsp::sourced(-1.0);
    const bool ok = cab::speaker_load(c, n, dsp::sourced(nominal), &l);
    check(ok == written, "written parts make a load, others are refused", c, n);
    if (!ok) {
        check(l.r_coil.v == -1.0, "a refusal leaves out untouched", c, n);
        return false;
    }
    const bool closed = cabinets::cabinet(c)->back == cabinets::Back::Closed;
    const double a = cab::box_stiffening(s, b, cabinets::cabinet(c)->back);
    check(near(l.resonance_hz.v, s.fs_hz.v * a, 1e-12), "resonance where the response has it", c, n);
    const double total = 1.0 / (1.0 / l.q_mechanical.v + 1.0 / l.q_electrical.v);
    const double boxed = closed ? 1.0 / (1.0 / (s.q_total.v * a) + 1.0 / b.leak_q.v) : s.q_total.v;
    check(near(total, boxed, 1e-12), "total Q is the response's", c, n);
    check(l.r_coil.origin == dsp::Origin::Sourced && l.l_coil.origin == dsp::Origin::Assumed &&
              l.q_mechanical.origin == dsp::Origin::Assumed,
          "worst origin carried", c, n);
    check(cab::speaker_load(c, n, dsp::assumed(nominal / 2.0), &half), "another tap", c, n);
    check(half.r_coil.origin == dsp::Origin::Assumed, "an assumed tap is carried", c, n);
    for (double hz : {20.0, l.resonance_hz.v, 400.0, 5000.0})
        check(near(cab::load_ohms(half, hz), cab::load_ohms(l, hz) / 2.0, 1e-9), "the curve scales to the tap", c, n);
    return true;
}

}  // namespace

int main() {
    coils();
    stiffening();
    dsp::SpeakerLoad l;
    check(!cab::speaker_load(0, 1, dsp::sourced(16.0), &l), "no cabinet");
    check(!cab::speaker_load(cabinets::kFirstShape - 1, 1, dsp::sourced(16.0), &l), "no shape");
    check(!cab::speaker_load(cabinets::kFirstShape, 0, dsp::sourced(16.0), &l), "no speaker");
    std::uint32_t made = 0;
    for (std::uint32_t c = cabinets::kFirstShape; c <= cabinets::kCabinetCount; ++c)
        for (std::uint32_t n = 1; n <= cabinets::kSpeakerCount; ++n) made += pair(c, n) ? 1u : 0u;
    check(made == cabinets::kShapeCount * cabinets::kSpeakerCount, "every pair has a load", made);
    std::printf("%u pairs, %d failures\n", made, failures);
    return failures == 0 ? 0 : 1;
}
