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
constexpr double kPresenceHz = 3e3, kDepthHz = 110.0;
constexpr double kPresenceDb = 0.6, kDepthDb = 1.0;  // per division from noon
constexpr double kButterworth = 0.7071067811865476;
constexpr double kSagSeconds = 0.060;
// A stiff supply: 10 % of it at full swing with SAG at 100 %.
constexpr double kSagShare = 0.10;

double pole(double hz, double rate) { return std::exp(-dsp::kTwoPi * hz / rate); }

// A logarithmic pot, 1 at noon.
double pot(double position) noexcept SONORA_RT {
    return dsp::tone_stack_log_taper(position) / dsp::tone_stack_log_taper(0.5);
}

dsp::SvfCoeffs matched(dsp::Shape shape, double hz, double q, double db, double rate) noexcept SONORA_RT {
    return dsp::to_svf(dsp::design_matched({shape, hz, q, db}, rate));
}

// Two beam tetrodes a side of a 2.2k transformer are one of twice the load:
// half power takes one a side out, and each then sees 2.2k.
PowerSpec power_of(bool half) {
    const dsp::PowerTube tube = dsp::tube_kt88();
    return {tube.device, 480.0, -53.0, half ? 2200.0 : 4400.0, kSagShare};
}

// What a source of the load's own nominal resistance delivers into it, dB
// against 400 Hz.
double on_speaker_db(const dsp::SpeakerLoad& load, double hz) noexcept {
    const double ro = load.nominal_ohms.v;
    const auto share = [&](double f) {
        const double z = cab::load_ohms(load, f);
        return z / (z + ro);
    };
    return dsp::gain_to_db(share(hz) / share(400.0));
}

}  // namespace

void CascadeAmp::design(const HeadSpec& spec) {
    const auto fixed = [this](dsp::Shape shape, double hz, double q, double db) {
        return dsp::SvfState::derive(matched(shape, hz, q, db, top_rate_));
    };
    snub_ = fixed(dsp::Shape::LowPass, v_->snub_hz, kButterworth, 0.0);
    body_ = fixed(dsp::Shape::Peak, v_->body_hz, kButterworth, v_->body_db);
    const dsp::SpeakerLoad& load = spec.power.load;
    const bool loaded = load.r_coil.v > 0.0;
    const double res = load.resonance_hz.v > 0.0 ? load.resonance_hz.v : 100.0;
    resonance_ = fixed(dsp::Shape::Peak, res, 1.0, loaded ? on_speaker_db(load, res) : 0.0);
    coil_ = fixed(dsp::Shape::HighShelf, 2500.0, kButterworth, loaded ? on_speaker_db(load, 6000.0) : 0.0);
}

bool CascadeAmp::prepare(const HeadSpec& spec, double sample_rate, std::uint32_t channels) {
    const CascadeSpec& c = spec.cascade;
    if (c.voicing == nullptr || channels < 1 || channels > kMaxChannels) return false;
    v_ = c.voicing;
    boost_ = c.boost;
    channel_ = c.channel;
    channels_ = channels;
    factor_ = sample_rate < 60000.0 ? 4 : 2;
    top_rate_ = sample_rate * factor_;
    if (!os_.prepare(factor_, channels, kChunk)) return false;
    Channel& first = ch_[0];
    first = Channel{};
    for (std::uint32_t k = 0; k < v_->stages; ++k) {
        const StageSpec& s = v_->stage[k];
        Stage& stage = first.stage[k];
        if (!build_triode_curve(s, &stage.curve)) return false;
        stage.coupling.a = pole(s.high_pass_hz, top_rate_);
        stage.miller.a = pole(s.low_pass_hz, top_rate_);
        stage.divider = s.divider;
    }
    if (!build_power_curve(power_of(c.half_power), &first.power)) return false;
    first.stack.prepare(top_rate_, v_->stack);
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
    for (std::uint32_t k = 0; k < v_->stages; ++k) {
        ch.stage[k].coupling.z = ch.stage[k].miller.z = 0.0;
        ch.stage[k].curve.reset();
    }
    ch.stack.reset();
    ch.iron_low.z = ch.iron_high.z = 0.0;
    for (dsp::SvfState* s : {&ch.snub, &ch.body, &ch.presence, &ch.depth, &ch.resonance, &ch.coil}) s->reset();
    ch.power.reset();
    ch.sag_env = 0.0;
}

void CascadeAmp::reset() noexcept SONORA_RT {
    os_.reset();
    input_.reset();
    mono_ = true;
    for (std::uint32_t c = 0; c < channels_; ++c) clear(ch_[c]);
}

void CascadeAmp::set_tone(const HeadKnobs& k, bool jump) noexcept SONORA_RT {
    const std::uint32_t ramp = jump ? 0 : kChunk * factor_;
    const auto at_knob = [](const HeadKnobs& h, HeadKnob n) { return h.pos[at(n)]; };
    const auto moved = [&](HeadKnob n) { return jump || at_knob(k, n) != at_knob(knobs_, n); };
    if (moved(HeadKnob::Presence)) {
        const double db = 10.0 * kPresenceDb * (at_knob(k, HeadKnob::Presence) - 0.5);
        presence_.ramp_to(matched(dsp::Shape::HighShelf, kPresenceHz, kButterworth, db, top_rate_), ramp);
    }
    if (moved(HeadKnob::Depth)) {
        const double db = 10.0 * kDepthDb * (at_knob(k, HeadKnob::Depth) - 0.5);
        depth_.ramp_to(matched(dsp::Shape::LowShelf, kDepthHz, kButterworth, db, top_rate_), ramp);
    }
    // Rhythm's tone knobs are lead's too.
    const std::uint32_t bank = channel_ == 0 ? 0 : 1;
    const HeadKnob bass = channel_knob(HeadKnob::Bass, bank), middle = channel_knob(HeadKnob::Middle, bank),
                   treble = channel_knob(HeadKnob::Treble, bank);
    if (moved(bass) || moved(middle) || moved(treble)) {
        const double b = dsp::tone_stack_log_taper(at_knob(k, bass));
        for (std::uint32_t c = 0; c < channels_; ++c)
            ch_[c].stack.set(at_knob(k, treble), b, at_knob(k, middle));
    }
}

void CascadeAmp::set_knobs(const HeadKnobs& k, bool jump) noexcept SONORA_RT {
    input_.set(k.gate_db, k.tight_hz, jump ? 0 : kChunk);
    set_tone(k, jump);
    target_.gain = v_->gain_at_noon * pot(k.pos[at(channel_knob(HeadKnob::Gain, channel_))]);
    target_.master = v_->drive_at_noon * pot(k.pos[at(channel_knob(HeadKnob::Master, channel_))]);
    if (jump) now_ = target_;
    sag_depth_ = kSagShare * 0.01 * k.sag;
    knobs_ = k;
}

double CascadeAmp::tick(Channel& ch, double x, const Drive& d) noexcept SONORA_RT {
    double v = x;
    for (std::uint32_t k = 0; k < v_->stages; ++k) {
        if (k != v_->boost_at || boost_) v = ch.stage[k].tick(v);
        if (k == v_->stack_after) v = ch.stack.tick(v);
        if (k == v_->gain_after) v *= d.gain;
    }
    v = ch.snub.tick(snub_, v);
    v = ch.body.tick(body_, v);
    v *= d.master;
    v = ch.presence.tick(presence_.next(), v);
    v = ch.depth.tick(depth_.next(), v);
    const double ratio = 1.0 - sag_depth_ * dsp::clamp(ch.sag_env, 0.0, 1.0);
    v = ratio * ch.power.process(v / ratio);
    ch.sag_env += sag_step_ * (std::fabs(v) / kPlateVolts - ch.sag_env);
    v = ch.iron_high.low(ch.iron_low.high(v)) / kPlateVolts;
    v = ch.coil.tick(coil_, ch.resonance.tick(resonance_, v));
    return v;
}

void CascadeAmp::process(float* const* io, std::uint32_t frames) noexcept SONORA_RT {
    if (frames == 0 || frames > kChunk) return;
    if (mono_ && channels_ == 2 && std::memcmp(io[0], io[1], frames * sizeof(float)) != 0) {
        // The tables are the same size, so the copy allocates nothing.
        ch_[1] = ch_[0];
        mono_ = false;
    }
    input_.process(io, channels_, frames);
    const std::uint32_t n = frames * factor_;
    const Drive step = {(target_.gain - now_.gain) / n, (target_.master - now_.master) / n};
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
            d.master += step.master;
            top[c][i] = level_ * tick(ch_[c], kVoltsPerFs * top[c][i], d);
        }
    }
    for (std::uint32_t c = playing; c < channels_; ++c) std::memcpy(top[c], top[0], n * sizeof(double));
    for (std::uint32_t c = 0; c < channels_; ++c) os_.down(c, io[c], frames);
    now_ = target_;
}

}  // namespace sonora::native::amp
