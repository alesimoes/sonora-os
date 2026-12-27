// SPDX-License-Identifier: GPL-3.0-or-later
#include "voice_engine.h"

#include <algorithm>
#include <cmath>

#include "sonora/dsp/math.h"
#include "valve_curves.h"

namespace sonora::native::amp {

namespace {

// Volts at the first grid for full scale: 0.25 V at -18 dBFS, the reference
// the suite's other valve stages use (valve_stage.h, kReferenceGridV).
const double kVoltsPerFs = 0.25 / dsp::db_to_gain(-18.0);
// The output plates swing about this far at most: 0 dBFS before the level.
constexpr double kPlateVolts = 300.0;
constexpr double kPowerInHz = 20.0;
// The output transformer's band, a guitar amplifier's narrow one.
constexpr double kIronLowHz = 35.0;
constexpr double kIronHighHz = 14e3;
constexpr double kBrightHz = 1.5e3;
constexpr double kBrightMax = 2.5;  // +11 dB of treble past the Gain pot at 0
constexpr double kPresenceHz = 2.5e3;
constexpr double kDepthHz = 90.0;
constexpr double kShelfDb = 0.9;    // per panel division: 9 dB at 10
constexpr double kSagSeconds = 0.060;

double pole(double hz, double rate) { return std::exp(-dsp::kTwoPi * hz / rate); }

// A logarithmic pot, 1 at noon.
double pot(double division) noexcept SONORA_RT {
    return dsp::tone_stack_log_taper(0.1 * division) / dsp::tone_stack_log_taper(0.5);
}

}  // namespace

bool VoiceEngine::build_channel(const VoiceSpec& spec, double top_rate, Channel* ch) const {
    *ch = Channel{};
    for (std::uint32_t k = 0; k < spec.stages; ++k) {
        const StageSpec& s = spec.stage[k];
        Stage& stage = ch->stage[k];
        if (!build_triode_curve(s, &stage.curve)) return false;
        stage.coupling.a = pole(s.high_pass_hz, top_rate);
        stage.miller.a = pole(s.low_pass_hz, top_rate);
        stage.divider = s.divider;
    }
    if (!build_power_curve(spec.power, &ch->power)) return false;
    ch->stack.prepare(top_rate, spec.stack);
    ch->bright.a = pole(kBrightHz, top_rate);
    ch->power_in.a = pole(kPowerInHz, top_rate);
    ch->iron_low.a = pole(kIronLowHz, top_rate);
    ch->iron_high.a = pole(kIronHighHz, top_rate);
    return true;
}

bool VoiceEngine::prepare(std::uint32_t voice, double sample_rate, std::uint32_t channels) {
    if (voice < 1 || voice > kVoiceCount || channels < 1 || channels > kMaxChannels) return false;
    spec_ = &voice_spec(voice);
    channels_ = channels;
    factor_ = sample_rate < 60000.0 ? 4 : 2;
    top_rate_ = sample_rate * factor_;
    if (!os_.prepare(factor_, channels, kChunk)) return false;
    if (!build_channel(*spec_, top_rate_, &ch_[0])) return false;
    // Every channel's own state over copies of the same tables.
    for (std::uint32_t c = 1; c < channels; ++c) ch_[c] = ch_[0];
    // In half samples of the top rate: one per curve, up to whole samples.
    const std::uint32_t halves = spec_->stages + 1;
    const std::uint32_t whole = (halves + 2 * factor_ - 1) / (2 * factor_);
    pad_ = (2 * factor_ * whole - halves) / 2;
    latency_ = os_.latency() + whole;
    sag_step_ = 1.0 - dsp::time_constant_coeff(kSagSeconds, top_rate_);
    input_.prepare(sample_rate);
    calibrate(sample_rate);
    return true;
}

void VoiceEngine::calibrate(double sample_rate) {
    level_ = 1.0;
    set_knobs(VoiceKnobs{}, true);
    reset();
    // E2, B2 and E3, twelve harmonics each at 1/k: a chord's level and
    // crest are what drive an amplifier, a sine's are not.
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

void VoiceEngine::reset() noexcept SONORA_RT {
    os_.reset();
    input_.reset();
    for (std::uint32_t c = 0; c < channels_; ++c) {
        Channel& ch = ch_[c];
        for (std::uint32_t k = 0; k < spec_->stages; ++k) {
            ch.stage[k].coupling.z = ch.stage[k].miller.z = 0.0;
            ch.stage[k].curve.reset();
        }
        ch.stack.reset();
        ch.bright.z = ch.power_in.z = ch.iron_low.z = ch.iron_high.z = 0.0;
        ch.presence_state.reset();
        ch.depth_state.reset();
        ch.power.reset();
        ch.sag_env = 0.0;
        ch.pad.fill(0.0);
        ch.pad_at = 0;
    }
}

void VoiceEngine::set_shelves(const VoiceKnobs& k, bool jump) noexcept SONORA_RT {
    const std::uint32_t ramp = jump ? 0 : kChunk * factor_;
    if (jump || k.presence != knobs_.presence) {
        const dsp::FilterSpec s = {dsp::Shape::HighShelf, kPresenceHz, 0.7071067811865476, kShelfDb * k.presence};
        const dsp::SvfCoeffs to = dsp::to_svf(dsp::design_matched(s, top_rate_));
        for (std::uint32_t c = 0; c < channels_; ++c) ch_[c].presence.ramp_to(to, ramp);
    }
    if (jump || k.depth != knobs_.depth) {
        const dsp::FilterSpec s = {dsp::Shape::LowShelf, kDepthHz, 0.7071067811865476, kShelfDb * k.depth};
        const dsp::SvfCoeffs to = dsp::to_svf(dsp::design_matched(s, top_rate_));
        for (std::uint32_t c = 0; c < channels_; ++c) ch_[c].depth.ramp_to(to, ramp);
    }
}

void VoiceEngine::set_knobs(const VoiceKnobs& k, bool jump) noexcept SONORA_RT {
    input_.set(k.gate_db, k.tight_hz, jump ? 0 : kChunk);
    set_shelves(k, jump);
    if (jump || k.treble != knobs_.treble || k.bass != knobs_.bass || k.middle != knobs_.middle) {
        const double bass = dsp::tone_stack_log_taper(0.1 * k.bass);
        for (std::uint32_t c = 0; c < channels_; ++c) ch_[c].stack.set(0.1 * k.treble, bass, 0.1 * k.middle);
    }
    target_.gain = spec_->gain_at_noon * pot(k.gain);
    target_.master = spec_->drive_at_noon * pot(k.master);
    if (jump) now_ = target_;
    // The bright capacitor bridges the Gain pot: all of it at 0, none at 10.
    bright_amount_ = k.bright ? kBrightMax * (1.0 - 0.1 * k.gain) : 0.0;
    sag_depth_ = spec_->power.sag * 0.01 * k.sag;
    knobs_ = k;
}

// The supply drops with the output stage's average swing, and the pair's
// whole characteristic shrinks with it: r f(x / r). The envelope is the last
// sample's, so nothing is solved.
double VoiceEngine::power_stage(Channel& ch, double x) noexcept SONORA_RT {
    const double ratio = 1.0 - sag_depth_ * dsp::clamp(ch.sag_env, 0.0, 1.0);
    const double v = ratio * ch.power.process(x / ratio);
    ch.sag_env += sag_step_ * (std::fabs(v) / kPlateVolts - ch.sag_env);
    return v;
}

double VoiceEngine::tick(Channel& ch, double x, const Drive& d) noexcept SONORA_RT {
    double v = ch.stage[0].tick(x);
    if (spec_->stack_first) v = ch.stack.tick(v);
    v = d.gain * (v + bright_amount_ * ch.bright.high(v));
    for (std::uint32_t k = 1; k < spec_->stages; ++k) v = ch.stage[k].tick(v);
    if (!spec_->stack_first) v = ch.stack.tick(v);
    v = ch.power_in.high(d.master * v);
    v = ch.presence_state.tick(ch.presence.next(), v);
    v = ch.depth_state.tick(ch.depth.next(), v);
    v = power_stage(ch, v);
    v = ch.iron_high.low(ch.iron_low.high(v)) / kPlateVolts;
    if (pad_ == 0) return v;
    const double late = ch.pad[ch.pad_at];
    ch.pad[ch.pad_at] = v;
    ch.pad_at = ch.pad_at + 1 == pad_ ? 0 : ch.pad_at + 1;
    return late;
}

void VoiceEngine::process(float* const* io, std::uint32_t frames) noexcept SONORA_RT {
    if (frames == 0 || frames > kChunk) return;
    input_.process(io, channels_, frames);
    const std::uint32_t n = frames * factor_;
    const Drive step = {(target_.gain - now_.gain) / n, (target_.master - now_.master) / n};
    for (std::uint32_t c = 0; c < channels_; ++c) {
        double* top = os_.up(c, io[c], frames);
        Drive d = now_;
        for (std::uint32_t i = 0; i < n; ++i) {
            d.gain += step.gain;
            d.master += step.master;
            top[i] = level_ * tick(ch_[c], kVoltsPerFs * top[i], d);
        }
        os_.down(c, io[c], frames);
    }
    now_ = target_;
}

}  // namespace sonora::native::amp
