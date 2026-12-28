// SPDX-License-Identifier: GPL-3.0-or-later
//
// The impedance of cab_load.h, from the parts cab_model.cpp makes its response
// of (R. H. Small 1972 for the closed box).
#include "cab_load.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <initializer_list>

#include "sonora/dsp/math.h"

namespace sonora::native::cab {

namespace {

// A value is no better than the worst thing it is made of.
dsp::Value from(double v, std::initializer_list<dsp::Value> parts) noexcept {
    dsp::Origin worst = dsp::Origin::Sourced;
    for (const dsp::Value& p : parts) worst = std::min(worst, p.origin);
    return {v, worst};
}

}  // namespace

double box_stiffening(const SpeakerModel& speaker, const BoxModel& box, cabinets::Back back) noexcept {
    if (back != cabinets::Back::Closed || !(box.litres_per_speaker.v > 0.0)) return 1.0;
    return std::sqrt(1.0 + speaker.vas_litres.v / box.litres_per_speaker.v);
}

bool speaker_load(std::uint32_t cabinet, std::uint32_t speaker, dsp::Value nominal_ohms, dsp::SpeakerLoad* out) noexcept {
    const cabinets::CabinetInfo* c = cabinets::cabinet(cabinet);
    if (c == nullptr || cabinet < cabinets::kFirstShape || speaker < 1 || speaker > cabinets::kSpeakerCount)
        return false;
    const SpeakerModel s = kSpeakerModels[speaker - 1]();
    const BoxModel b = kBoxModels[cabinet - cabinets::kFirstShape]();
    const CoilModel k = coil(speaker);
    if (!(s.fs_hz.v > 0.0 && s.q_total.v > 0.0 && s.vas_litres.v > 0.0 && b.litres_per_speaker.v > 0.0 &&
          b.leak_q.v > 0.0 && k.dc_ohms.v > 0.0 && k.peak_ohms.v > k.dc_ohms.v && nominal_ohms.v > 0.0))
        return false;

    const bool closed = c->back == cabinets::Back::Closed;
    const double a = box_stiffening(s, b, c->back);
    const double ratio = k.peak_ohms.v / k.dc_ohms.v;
    const double qm_free = s.q_total.v * ratio, qe_free = s.q_total.v / (1.0 - 1.0 / ratio);
    const double qm = closed ? 1.0 / (1.0 / (qm_free * a) + 1.0 / b.leak_q.v) : qm_free;
    const double qe = qe_free * a;
    // What an open box does not use must not lower the origin.
    const dsp::Value vas = closed ? s.vas_litres : dsp::sourced(0.0);
    const dsp::Value litres = closed ? b.litres_per_speaker : dsp::sourced(0.0);
    const dsp::Value leak = closed ? b.leak_q : dsp::sourced(0.0);
    const double tap = nominal_ohms.v / cabinets::kSpeakers[speaker - 1].ohms;

    dsp::SpeakerLoad l;
    l.nominal_ohms = nominal_ohms;
    l.r_coil = from(k.dc_ohms.v * tap, {k.dc_ohms, nominal_ohms});
    l.l_coil = from(k.l1_h.v * tap, {k.l1_h, nominal_ohms});
    l.resonance_hz = from(s.fs_hz.v * a, {s.fs_hz, vas, litres});
    l.q_mechanical = from(qm, {s.q_total, k.dc_ohms, k.peak_ohms, vas, litres, leak});
    l.q_electrical = from(qe, {s.q_total, k.dc_ohms, k.peak_ohms, vas, litres});
    l.l_eddy = from(k.l2_h.v * tap, {k.l2_h, nominal_ohms});
    l.r_eddy = from(k.r2_ohms.v * tap, {k.r2_ohms, nominal_ohms});
    *out = l;
    return true;
}

double load_ohms(const dsp::SpeakerLoad& load, double hz) noexcept {
    const double w = 2.0 * dsp::kPi * hz, w0 = 2.0 * dsp::kPi * load.resonance_hz.v;
    const std::complex<double> s(0.0, w);
    std::complex<double> z = load.r_coil.v + s * load.l_coil.v;
    if (load.l_eddy.v > 0.0 && load.r_eddy.v > 0.0) {
        const std::complex<double> l2 = s * load.l_eddy.v;
        z += l2 * load.r_eddy.v / (l2 + load.r_eddy.v);
    }
    if (w0 > 0.0 && load.q_mechanical.v > 0.0 && load.q_electrical.v > 0.0) {
        const std::complex<double> band = s * w0 / load.q_mechanical.v;
        z += load.r_coil.v * (load.q_mechanical.v / load.q_electrical.v) * band / (s * s + band + w0 * w0);
    }
    return std::abs(z);
}

}  // namespace sonora::native::cab
