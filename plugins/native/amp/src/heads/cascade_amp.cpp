// SPDX-License-Identifier: GPL-3.0-or-later
#include "cascade_amp.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "../valve_curves.h"
#include "cab_load.h"
#include "sonora/dsp/math.h"

namespace sonora::native::amp {

namespace {

// As VoiceEngine and HeadEngine: 0.25 V at the first grid at -18 dBFS.
const double kVoltsPerFs = 0.25 / dsp::db_to_gain(-18.0);
constexpr double kPlateVolts = 300.0;
constexpr double kIronLowHz = 30.0, kIronHighHz = 9e3;
constexpr double kButterworth = 0.7071067811865476;
constexpr double kSagSeconds = 0.060;
constexpr double kBrightHz = 1.5e3;
constexpr double kBrightSeconds = 0.020;  // a switch thrown while playing
// The cut control's low-pass, open and fully turned.
constexpr double kCutOpenHz = 14e3, kCutShutHz = 1.8e3;
constexpr double kGainPotOhms = 1e6;  // gain_cap_f's track

double pole(double hz, double rate) noexcept SONORA_RT { return std::exp(-dsp::kTwoPi * hz / rate); }

// A logarithmic pot, 1 at noon.
double pot(double position) noexcept SONORA_RT {
    return dsp::tone_stack_log_taper(position) / dsp::tone_stack_log_taper(0.5);
}

dsp::SvfCoeffs matched(dsp::Shape shape, double hz, double q, double db, double rate) noexcept SONORA_RT {
    return dsp::to_svf(dsp::design_matched({shape, hz, q, db}, rate));
}

// What a source of the load's own nominal resistance delivers into it, dB
// against 400 Hz.
double on_speaker_db(const dsp::SpeakerLoad& load, double output_ohms, double hz) noexcept {
    const double ro = output_ohms * load.nominal_ohms.v;
    const auto share = [&](double f) {
        const double z = cab::load_ohms(load, f);
        return z / (z + ro);
    };
    return dsp::gain_to_db(share(hz) / share(400.0));
}

}  // namespace

// Not real-time. The floor is the unbypassed stage's small-signal gain over
// the bypassed one's, both solved from the device law; the zero is Rk Ck's.
bool CascadeAmp::cathode_shelf(const StageSpec& s, double farads, double& floor, OnePole& filter) const {
    StageSpec shut = s, open = s;
    shut.bypassed = true;
    open.bypassed = false;
    dsp::ValveCurve bypassed, unbypassed;
    if (!build_triode_curve(shut, &bypassed) || !build_triode_curve(open, &unbypassed)) return false;
    const double full = bypassed.slope(0.0);
    if (!(full != 0.0)) return false;
    floor = dsp::clamp(unbypassed.slope(0.0) / full, 0.01, 1.0);
    const double zero_hz = 1.0 / (dsp::kTwoPi * s.r_cathode * farads);
    filter.a = pole(zero_hz / floor, top_rate_);
    return true;
}

// Not real-time.
bool CascadeAmp::build_stage(std::uint32_t k, Stage* stage) const {
    const StageSpec& s = v_.stage[k];
    double cathode_v = 0.0;
    if (!build_triode_curve(s, &stage->curve, &cathode_v)) return false;
    stage->coupling.a = pole(s.high_pass_hz, top_rate_);
    stage->miller.a = pole(s.low_pass_hz, top_rate_);
    stage->divider = s.divider;
    if (v_.coupling_f[k] > 0.0 && s.r_source > 0.0) {
        stage->charge = 1.0 - std::exp(-1.0 / (s.r_source * v_.coupling_f[k] * top_rate_));
        stage->conducts_v = cathode_v;
    }
    if (v_.cathode_f[k] > 0.0 && !cathode_shelf(s, v_.cathode_f[k], stage->cathode_floor, stage->cathode))
        return false;
    if (v_.shelf_floor[k] < 1.0) {
        stage->shelf_floor = v_.shelf_floor[k];
        stage->shelf.a = pole(v_.shelf_hz[k] / v_.shelf_floor[k], top_rate_);
    }
    return true;
}

void CascadeAmp::design(const HeadSpec& spec) {
    const auto fixed = [this](dsp::Shape shape, double hz, double q, double db) {
        return dsp::SvfState::derive(matched(shape, hz, q, db, top_rate_));
    };
    snub_ = fixed(dsp::Shape::LowPass, v_.snub_hz, kButterworth, 0.0);
    body_ = fixed(dsp::Shape::Peak, v_.body_hz, kButterworth, v_.body_db);
    scoop_ = fixed(dsp::Shape::Peak, v_.scoop_hz, 1.0, v_.scoop_db);
    const dsp::SpeakerLoad& load = spec.power.load;
    const bool loaded = load.r_coil.v > 0.0;
    const double res = load.resonance_hz.v > 0.0 ? load.resonance_hz.v : 100.0;
    const auto on = [&](double hz) { return loaded ? on_speaker_db(load, v_.output_ohms, hz) : 0.0; };
    resonance_ = fixed(dsp::Shape::Peak, res, 1.0, on(res));
    coil_ = fixed(dsp::Shape::HighShelf, 2500.0, kButterworth, on(6000.0));
    bright_step_ = 1.0 / (kBrightSeconds * top_rate_);
}

// The latency is the session rate's alone: a head that asks for a higher
// factor gets it inside the round trip of the usual one.
bool CascadeAmp::prepare_oversampler(double sample_rate, std::uint32_t channels, bool full) {
    const std::uint32_t usual = sample_rate < 60000.0 ? 4 : 2;
    const std::uint32_t more = full ? v_.oversample : v_.eco_oversample;
    factor_ = usual * more;
    // At 192 kHz half of the extra is already in the session rate.
    if (sample_rate >= 120000.0 && more > 1) factor_ /= 2;
    top_rate_ = sample_rate * factor_;
    std::uint32_t latency = 0;
    if (factor_ != usual) {
        dsp::Oversampler plain;
        if (!plain.prepare(usual, 1, kChunk)) return false;
        latency = plain.latency();
    }
    return os_.prepare(factor_, channels, kChunk, 0.4535, 100.0, v_.up_share, latency);
}

bool CascadeAmp::prepare(const HeadSpec& spec, double sample_rate, std::uint32_t channels, bool full) {
    if (!spec.cascade.on || channels < 1 || channels > kMaxChannels) return false;
    v_ = spec.cascade.voicing;
    channels_ = channels;
    if (!prepare_oversampler(sample_rate, channels, full)) return false;
    Channel& first = ch_[0];
    first = Channel{};
    for (std::uint32_t k = 0; k < v_.stages; ++k)
        if (!build_stage(k, &first.stage[k])) return false;
    if (!build_power_curve(v_.power, &first.power)) return false;
    first.stack.prepare(top_rate_, v_.stack);
    jumper_floor_ = 1.0;
    if (v_.jumpered && v_.jumper_cathode_f > 0.0) {
        StageSpec bright = v_.stage[0];
        bright.r_cathode = v_.jumper_r_cathode;
        if (!cathode_shelf(bright, v_.jumper_cathode_f, jumper_floor_, first.jumper)) return false;
    }
    first.bright.a = pole(kBrightHz, top_rate_);
    first.lift.a = pole(v_.lift_hz / v_.lift_floor, top_rate_);
    first.iron_low.a = pole(kIronLowHz, top_rate_);
    first.iron_high.a = pole(kIronHighHz, top_rate_);
    for (std::uint32_t ch = 1; ch < channels; ++ch) ch_[ch] = first;
    design(spec);
    // Each ADAA curve adds half a top-rate sample: three at most, under half a
    // session sample, which like the filters' own delay is not counted.
    latency_ = os_.latency();
    sag_step_ = 1.0 - dsp::time_constant_coeff(kSagSeconds, top_rate_);
    input_.prepare(sample_rate);
    calibrate(sample_rate);
    return true;
}

// As HeadEngine's: a chord at -12 dBFS with the controls at noon leaves as
// loud as it came in, both under a loudspeaker-like low-pass.
void CascadeAmp::calibrate(double sample_rate) {
    level_ = 1.0;
    set_knobs(HeadKnobs{}, true);
    reset();
    const auto frames = static_cast<std::uint32_t>(0.25 * sample_rate);
    const std::uint32_t from = frames / 5;
    std::vector<double> chord(frames, 0.0);
    double peak = 0.0;
    for (std::uint32_t i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / sample_rate;
        for (double f0 : {82.4, 123.5, 164.8})
            for (int k = 1; k <= 12; ++k) chord[i] += std::sin(dsp::kTwoPi * f0 * k * t + k * k) / k;
        peak = std::max(peak, std::fabs(chord[i]));
    }
    const double scale = dsp::db_to_gain(-12.0) / peak;
    OnePole ear_in, ear_out;
    ear_in.a = ear_out.a = pole(4000.0, sample_rate);
    double in2 = 0.0, out2 = 0.0;
    float buf[kMaxChannels][kChunk];
    float* io[kMaxChannels] = {buf[0], buf[1]};
    for (std::uint32_t at = 0; at + kChunk <= frames; at += kChunk) {
        for (std::uint32_t i = 0; i < kChunk; ++i) buf[0][i] = buf[1][i] = static_cast<float>(scale * chord[at + i]);
        process(io, kChunk);
        for (std::uint32_t i = 0; i < kChunk; ++i) {
            const double x = ear_in.low(scale * chord[at + i]), y = ear_out.low(buf[0][i]);
            if (at < from) continue;
            in2 += x * x;
            out2 += y * y;
        }
    }
    if (out2 > 0.0 && std::isfinite(out2)) level_ = dsp::clamp(std::sqrt(in2 / out2), 1e-3, 1e3);
    reset();
}

void CascadeAmp::clear(Channel& ch) noexcept SONORA_RT {
    for (std::uint32_t k = 0; k < v_.stages; ++k) {
        Stage& s = ch.stage[k];
        s.coupling.z = s.miller.z = s.cathode.z = s.shelf.z = 0.0;
        ch.stage[k].curve.reset();
    }
    ch.stack.reset();
    ch.iron_low.z = ch.iron_high.z = ch.bright.z = ch.cut.z = ch.lift.z = ch.jumper.z = 0.0;
    ch.cap_x = ch.cap_y = ch.bcap_x = ch.bcap_y = 0.0;
    for (dsp::SvfState* s : {&ch.snub, &ch.body, &ch.scoop, &ch.presence, &ch.depth, &ch.resonance, &ch.coil}) s->reset();
    ch.power.reset();
    ch.sag_env = 0.0;
}

void CascadeAmp::reset() noexcept SONORA_RT {
    os_.reset();
    input_.reset();
    mono_ = true;
    for (std::uint32_t c = 0; c < channels_; ++c) clear(ch_[c]);
    now_ = target_;
}

void CascadeAmp::set_tone(const HeadKnobs& k, bool jump) noexcept SONORA_RT {
    const std::uint32_t ramp = jump ? 0 : kChunk * factor_;
    const CascadeKnobs& n = v_.knobs;
    const auto moved = [&](std::uint8_t i) { return i != kNoKnob && (jump || k.pos[i] != knobs_.pos[i]); };
    if (moved(n.presence)) {
        const double db = 10.0 * v_.presence_step_db * (k.pos[n.presence] - 0.5);
        presence_.ramp_to(matched(dsp::Shape::HighShelf, v_.presence_hz, kButterworth, db, top_rate_), ramp);
    }
    if (moved(n.depth)) {
        const double db = 10.0 * v_.depth_step_db * (k.pos[n.depth] - 0.5);
        depth_.ramp_to(matched(dsp::Shape::LowShelf, v_.depth_hz, kButterworth, db, top_rate_), ramp);
    }
    if (moved(n.cut)) cut_pole_ = pole(kCutOpenHz * std::pow(kCutShutHz / kCutOpenHz, k.pos[n.cut]), top_rate_);
    if (moved(n.bass) || moved(n.middle) || moved(n.treble)) {
        const auto at_or_noon = [&](std::uint8_t i) { return i == kNoKnob ? 0.5 : k.pos[i]; };
        const double b = dsp::tone_stack_log_taper(at_or_noon(n.bass));
        const double t = v_.treble_log ? dsp::tone_stack_log_taper(at_or_noon(n.treble)) : at_or_noon(n.treble);
        const double m = n.middle == kNoKnob ? v_.middle_fixed : k.pos[n.middle];
        for (std::uint32_t c = 0; c < channels_; ++c) ch_[c].stack.set(t, b, m);
    }
}

// A capacitor from the top of the Gain pot to its wiper (cascade.h).
void CascadeAmp::gain_capacitor(double farads, double position, double& share, double& high_pass) const noexcept
    SONORA_RT {
    if (!(farads > 0.0)) return;
    const double a = dsp::tone_stack_log_taper(position);
    // Backward Euler: the corner is far above the band at a low Gain, where
    // it stays a stable differentiator.
    const double t = kGainPotOhms * farads * a * (1.0 - a) * top_rate_;
    share = v_.gain_at_noon / dsp::tone_stack_log_taper(0.5) * (1.0 - a);
    high_pass = t / (1.0 + t);
}

void CascadeAmp::set_knobs(const HeadKnobs& k, bool jump) noexcept SONORA_RT {
    input_.set(k.gate_db, k.tight_hz, jump ? 0 : kChunk);
    set_tone(k, jump);
    const CascadeKnobs& n = v_.knobs;
    const auto turned = [&](std::uint8_t i) { return i == kNoKnob ? 1.0 : pot(k.pos[i]); };
    target_.gain = v_.gain_at_noon * turned(n.gain);
    // The second pot: a channel of its own beside the first, or a volume after it.
    target_.gain2 = (v_.jumpered ? v_.gain_at_noon : 1.0) * turned(n.gain2);
    target_.master = v_.drive_at_noon * turned(n.master);
    const bool bright_on = n.bright != kNoKnob && k.pos[n.bright] >= 0.5;
    // The bright capacitor bridges the Gain pot: all of it at 0, none at 10.
    target_.bright = !bright_on ? 0.0
                     : v_.bright_cap_f > 0.0
                         ? 1.0
                         : v_.bright_max * (1.0 - (n.gain == kNoKnob ? 0.5 : k.pos[n.gain]));
    target_.cap = target_.cap_pole = target_.bcap = target_.bcap_pole = 0.0;
    if (n.gain != kNoKnob) {
        gain_capacitor(v_.gain_cap_f, k.pos[n.gain], target_.cap, target_.cap_pole);
        // Its weight and corner follow the pot with the switch off too, so
        // that `bright` alone fades it in.
        gain_capacitor(v_.bright_cap_f, k.pos[n.gain], target_.bcap, target_.bcap_pole);
    }
    if (jump) now_ = target_;
    sag_depth_ = v_.power.sag * 0.01 * k.sag;
    knobs_ = k;
}

double CascadeAmp::tick(Channel& ch, double x, const Drive& d) noexcept SONORA_RT {
    double v = x;
    for (std::uint32_t k = 0; k < v_.stages; ++k) {
        v = ch.stage[k].tick(v);
        if (k == v_.stack_after) v = ch.stack.tick(v);
        if (k == v_.gain_after) {
            if (v_.lift_floor < 1.0) v = v_.lift_floor * v + (1.0 - v_.lift_floor) * ch.lift.high(v);
            const double treble = ch.bright.high(v);
            ch.cap_y = d.cap_pole * (ch.cap_y + v - ch.cap_x);
            ch.cap_x = v;
            if (v_.bright_cap_f > 0.0) {
                ch.bcap_y = d.bcap_pole * (ch.bcap_y + v - ch.bcap_x);
                ch.bcap_x = v;
                v = d.gain * v + d.cap * ch.cap_y + d.bright * d.bcap * ch.bcap_y;
            } else if (v_.jumpered) {
                const double first =
                    jumper_floor_ < 1.0 ? jumper_floor_ * v + (1.0 - jumper_floor_) * ch.jumper.high(v) : v;
                v = d.gain * (first + treble) + d.gain2 * v;
                if (v_.gain_cap_f > 0.0) v += d.cap * ch.cap_y;
            } else {
                v = d.gain * (v + d.bright * treble) + d.cap * ch.cap_y;
            }
        }
        if (k == v_.gain2_after) v *= d.gain2;
    }
    v = ch.snub.tick(snub_, v);
    v = ch.body.tick(body_, v);
    v = ch.scoop.tick(scoop_, v);
    v *= d.master;
    if (v_.knobs.presence != kNoKnob) v = ch.presence.tick(presence_.next(), v);
    if (v_.knobs.depth != kNoKnob) v = ch.depth.tick(depth_.next(), v);
    if (v_.knobs.cut != kNoKnob) {
        ch.cut.a = cut_pole_;
        v = ch.cut.low(v);
    }
    const double ratio = 1.0 - sag_depth_ * dsp::clamp(ch.sag_env, 0.0, 1.0);
    v = ratio * ch.power.process(v / ratio);
    ch.sag_env += sag_step_ * (std::fabs(v) / kPlateVolts - ch.sag_env);
    v = ch.iron_high.low(ch.iron_low.high(v)) / kPlateVolts;
    return ch.coil.tick(coil_, ch.resonance.tick(resonance_, v));
}

// The second channel takes up where the shared one is. The state alone: the
// curves' tables are the same from prepare().
void CascadeAmp::part_channels() noexcept SONORA_RT {
    const Channel& from = ch_[0];
    Channel& to = ch_[1];
    for (std::uint32_t k = 0; k < v_.stages; ++k) {
        to.stage[k].coupling = from.stage[k].coupling;
        to.stage[k].miller = from.stage[k].miller;
        to.stage[k].curve.copy_state(from.stage[k].curve);
        to.stage[k].cathode = from.stage[k].cathode;
        to.stage[k].shelf = from.stage[k].shelf;
    }
    to.stack = from.stack;
    to.iron_low = from.iron_low;
    to.iron_high = from.iron_high;
    to.bright = from.bright;
    to.cut = from.cut;
    to.lift = from.lift;
    to.cap_x = from.cap_x;
    to.cap_y = from.cap_y;
    to.bcap_x = from.bcap_x;
    to.bcap_y = from.bcap_y;
    to.jumper = from.jumper;
    to.snub = from.snub;
    to.body = from.body;
    to.scoop = from.scoop;
    to.presence = from.presence;
    to.depth = from.depth;
    to.resonance = from.resonance;
    to.coil = from.coil;
    to.power.copy_state(from.power);
    to.sag_env = from.sag_env;
}

void CascadeAmp::process(float* const* io, std::uint32_t frames) noexcept SONORA_RT {
    if (frames == 0 || frames > kChunk) return;
    if (mono_ && channels_ == 2 && std::memcmp(io[0], io[1], frames * sizeof(float)) != 0) {
        part_channels();
        mono_ = false;
    }
    input_.process(io, channels_, frames);
    const std::uint32_t n = frames * factor_;
    const Drive step = {(target_.gain - now_.gain) / n, (target_.gain2 - now_.gain2) / n,
                        (target_.master - now_.master) / n, 0.0,
                        (target_.cap - now_.cap) / n, (target_.cap_pole - now_.cap_pole) / n,
                        (target_.bcap - now_.bcap) / n, (target_.bcap_pole - now_.bcap_pole) / n};
    double* top[kMaxChannels] = {};
    for (std::uint32_t c = 0; c < channels_; ++c) top[c] = os_.up(c, io[c], frames);
    const std::uint32_t playing = mono_ ? 1 : channels_;
    const dsp::SvfRamp presence = presence_, depth = depth_;
    for (std::uint32_t c = 0; c < playing; ++c) {
        // Each channel walks the same ramp.
        presence_ = presence;
        depth_ = depth;
        Drive d = now_;
        for (std::uint32_t i = 0; i < n; ++i) {
            d.gain += step.gain;
            d.gain2 += step.gain2;
            d.master += step.master;
            d.cap += step.cap;
            d.cap_pole += step.cap_pole;
            d.bcap += step.bcap;
            d.bcap_pole += step.bcap_pole;
            d.bright += dsp::clamp(target_.bright - d.bright, -bright_step_, bright_step_);
            top[c][i] = level_ * tick(ch_[c], kVoltsPerFs * top[c][i], d);
        }
    }
    for (std::uint32_t c = playing; c < channels_; ++c) std::memcpy(top[c], top[0], n * sizeof(double));
    for (std::uint32_t c = 0; c < channels_; ++c) os_.down(c, io[c], frames);
    const double reached = now_.bright + dsp::clamp(target_.bright - now_.bright, -bright_step_ * n, bright_step_ * n);
    now_ = target_;
    now_.bright = reached;
}

}  // namespace sonora::native::amp
