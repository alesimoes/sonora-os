// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match Drum's Shape stage (shape.h).
#include "shape.h"

#include <algorithm>
#include <cmath>

#include "sonora/native/compressor.h"
#include "sonora/native/gate.h"
#include "sonora/native/saturator.h"
#include "sonora/native/tonematch_drum.h"
#include "sonora/native/transient.h"

namespace sonora::native::tonematch_drum {

// ---- bells ---------------------------------------------------------------

void ShapeBells::prepare(double rate) noexcept {
    rate_ = rate;
    reset();
}

void ShapeBells::reset() noexcept {
    for (auto& s : state_) s.reset();
}

dsp::SvfCoeffs ShapeBells::coeffs(double hz, double gain_db) const noexcept {
    // The control reaches 20 kHz; a 44.1 kHz session cannot place a bell
    // there. Held under Nyquist, where the matched design stays exact.
    const double f = std::min(hz, 0.45 * rate_);
    const dsp::FilterSpec spec{dsp::Shape::Peak, f, kShapeBellQ, gain_db};
    dsp::SvfCoeffs c = dsp::to_svf(dsp::design_matched(spec, rate_));
    // Flat: same poles, mix = the input, so a flat bell is bit-transparent
    // and a ramp away from 0 dB moves only the mix.
    if (gain_db == 0.0) {
        c.m0 = 1.0;
        c.m1 = 0.0;
        c.m2 = 0.0;
    }
    return c;
}

void ShapeBells::target(int b, double hz, double gain_db, std::uint32_t frames) noexcept {
    if (hz == hz_[b] && gain_db == db_[b]) return;
    hz_[b] = hz;
    db_[b] = gain_db;
    ramp_[b].ramp_to(coeffs(hz, gain_db), frames);
}

void ShapeBells::jump(int b, double hz, double gain_db) noexcept {
    hz_[b] = hz;
    db_[b] = gain_db;
    ramp_[b].set(coeffs(hz, gain_db));
}

float ShapeBells::tick(float x) noexcept {
    double y = x;
    for (int b = 0; b < kBands; ++b) y = state_[b].tick(ramp_[b].next(), y);
    return static_cast<float>(y);
}

// ---- the stage -----------------------------------------------------------

namespace {

// "Off" ends of the controls (plugin_state.cpp's ranges): there the native
// is bypassed, so the default Shape is exact.
constexpr float kGateOffDb = -95.999f;
constexpr float kGateFloorDb = -80.0f;  // the gate's own threshold floor
constexpr float kSatQualityOff = 3.0f;  // saturator.h: session rate, no latency

}  // namespace

ShapeStage::ShapeStage() {
    gate_.p = make_gate();
    transient_.p = make_transient();
    comp_.p = make_compressor();
    sat_.p = make_saturator();
    for (Sub* s : {&gate_, &transient_, &comp_, &sat_}) {
        s->count = std::min<std::uint32_t>(s->p->descriptor().param_count, static_cast<std::uint32_t>(s->sent.size()));
        for (std::uint32_t i = 0; i < s->count; ++i) s->sent[i] = s->p->param(i);
    }
    // Fixed choices: hard gate (not the expander), saturator at its
    // zero-latency quality, compressor without make-up (Shape's level is
    // the fit's, the output control trims it).
    gate_.p->set_param(gate::kMode, 0.0f);
    sat_.p->set_param(saturator::kQuality, kSatQualityOff);
    comp_.p->set_param(compressor::kMakeup, 0.0f);
    comp_.p->set_param(compressor::kAutoMakeup, 0.0f);
}

bool ShapeStage::prepare(double rate, std::uint32_t max_frames) {
    for (Sub* s : {&gate_, &transient_, &comp_, &sat_}) {
        if (!s->p->prepare(rate, max_frames, 1) || s->p->latency() != 0) return false;
    }
    bells_.prepare(rate);
    dry_.assign(max_frames, 0.0f);
    tmp_.assign(max_frames, 0.0f);
    max_frames_ = max_frames;
    return true;
}

void ShapeStage::reset() noexcept {
    for (Sub* s : {&gate_, &transient_, &comp_, &sat_}) s->p->reset();
    bells_.reset();
}

void ShapeStage::send(Sub& s, std::uint32_t index, float v, ParamEvent* ev, std::uint32_t& n, bool jump) noexcept {
    if (index >= s.count || s.sent[index] == v) return;
    s.sent[index] = v;
    if (jump) s.p->set_param(index, v);
    else ev[n++] = ParamEvent{0, index, v};
}

void ShapeStage::drive(const ShapeControls& c, bool jump, std::uint32_t frames) noexcept {
    n_gate_ = n_tr_ = n_comp_ = n_sat_ = 0;
    const bool gate_off = c.gate_threshold_db <= kGateOffDb;
    send(gate_, gate::kBypass, gate_off ? 1.0f : 0.0f, ev_gate_.data(), n_gate_, jump);
    send(gate_, gate::kThreshold, std::max(c.gate_threshold_db, kGateFloorDb), ev_gate_.data(), n_gate_, jump);
    send(gate_, gate::kRange, c.gate_range_db, ev_gate_.data(), n_gate_, jump);
    send(gate_, gate::kRelease, c.gate_release_ms, ev_gate_.data(), n_gate_, jump);

    const bool tr_off = c.transient_attack_db == 0.0f && c.transient_sustain_db == 0.0f;
    send(transient_, transient::kBypass, tr_off ? 1.0f : 0.0f, ev_tr_.data(), n_tr_, jump);
    send(transient_, transient::kAttack, c.transient_attack_db, ev_tr_.data(), n_tr_, jump);
    send(transient_, transient::kSustain, c.transient_sustain_db, ev_tr_.data(), n_tr_, jump);

    const bool comp_off = c.comp_ratio <= 1.0f;
    send(comp_, compressor::kBypass, comp_off ? 1.0f : 0.0f, ev_comp_.data(), n_comp_, jump);
    send(comp_, compressor::kThreshold, c.comp_threshold_db, ev_comp_.data(), n_comp_, jump);
    send(comp_, compressor::kRatio, c.comp_ratio, ev_comp_.data(), n_comp_, jump);
    send(comp_, compressor::kAttack, c.comp_attack_ms, ev_comp_.data(), n_comp_, jump);
    send(comp_, compressor::kRelease, c.comp_release_ms, ev_comp_.data(), n_comp_, jump);

    const bool sat_off = c.sat_drive_db <= 0.0f;
    send(sat_, saturator::kBypass, sat_off ? 1.0f : 0.0f, ev_sat_.data(), n_sat_, jump);
    send(sat_, saturator::kDrive, c.sat_drive_db, ev_sat_.data(), n_sat_, jump);

    for (int b = 0; b < ShapeBells::kBands; ++b) {
        if (jump) bells_.jump(b, c.bell_hz[b], c.bell_db[b]);
        else bells_.target(b, c.bell_hz[b], c.bell_db[b], frames);
    }
}

void ShapeStage::jump(const ShapeControls& c) noexcept { drive(c, true, 0); }

void ShapeStage::run(Sub& s, float* x, std::uint32_t frames, const ParamEvent* ev, std::uint32_t n) noexcept {
    const float* in[1] = {x};
    float* out[1] = {tmp_.data()};
    s.p->process(AudioBuffers{in, out, nullptr, 1, 0, frames}, ev, n, Transport{});
    std::copy(tmp_.data(), tmp_.data() + frames, x);
}

void ShapeStage::process(float* x, std::uint32_t frames, const ShapeControls& c, double amount_from,
                         double amount_to) noexcept {
    frames = std::min(frames, max_frames_);
    drive(c, false, frames);
    std::copy(x, x + frames, dry_.data());
    run(gate_, x, frames, ev_gate_.data(), n_gate_);
    run(transient_, x, frames, ev_tr_.data(), n_tr_);
    run(comp_, x, frames, ev_comp_.data(), n_comp_);
    for (std::uint32_t i = 0; i < frames; ++i) x[i] = bells_.tick(x[i]);
    run(sat_, x, frames, ev_sat_.data(), n_sat_);
    // Amount 1 (the default) leaves the shaped signal as it is, bit for bit.
    if (amount_from == 1.0 && amount_to == 1.0) return;
    const double step = frames > 0 ? (amount_to - amount_from) / frames : 0.0;
    for (std::uint32_t i = 0; i < frames; ++i) {
        const double a = amount_from + step * (i + 1);
        x[i] = static_cast<float>(a * x[i] + (1.0 - a) * dry_[i]);
    }
}

}  // namespace sonora::native::tonematch_drum
