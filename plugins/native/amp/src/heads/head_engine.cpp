// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine of head_engine.h (slice A3 of planning/plans/native-classic-heads.md).
//
//   gate, TIGHT --> oversampler up --> cells, each over the whole chunk
//     --> inverter and power stage, solved together sample by sample
//   --> level --> oversampler down
//
// A cell has no path back to an earlier one, so running it over the chunk
// gives the same samples as running the chain sample by sample, with less
// memory traffic. Only the feedback loop has to go one sample at a time.
#include "head_engine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

#include "sonora/dsp/circuit_cell.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/oversampling.h"

namespace sonora::native::amp {

namespace {

// Volts at the first grid for full scale: 0.25 V at -18 dBFS, as VoiceEngine
// (voice_engine.cpp), so the two kinds of voice are driven alike.
const double kVoltsPerFs = 0.25 / dsp::db_to_gain(-18.0);
// The loop agrees when the tap's voltage is this close to what the inverter
// was solved with: under -80 dB of the inverter's swing through its gain.
constexpr double kLoopVolts = 1e-4;
// The panel's sag at which the supply is the circuit's own (HeadKnobs::sag).
constexpr double kOwnSag = 30.0;
// Bright is a switch that moves while playing: this long from end to end.
constexpr double kBrightSeconds = 0.020;

using Controls = std::array<double, kHeadKnobCount>;

// Is the tap wired to anything in the inverter? Without it there is no loop to
// solve, and iterating would only spend time.
bool reads_feedback(const dsp::CircuitSpec& c) noexcept {
    for (const dsp::Part& p : c.part) {
        if (p.kind == dsp::PartKind::End) break;
        if (p.a == dsp::kFeedback || p.b == dsp::kFeedback) return true;
        if (p.kind == dsp::PartKind::Pot && p.w == dsp::kFeedback) return true;
    }
    for (std::uint32_t i = 0; i < c.triodes; ++i)
        if (c.triode[i].grid == dsp::kFeedback || c.triode[i].cathode == dsp::kFeedback) return true;
    return false;
}

// One amplifier's circuit, and what its loop remembers.
struct Amplifier {
    std::array<dsp::CircuitCell, kMaxHeadCells> cell;
    dsp::CircuitCell inverter;
    dsp::PowerStage power;
    double tap1 = 0.0, tap2 = 0.0;  // the last two accepted tap voltages
};

}  // namespace

struct HeadEngine::State {
    std::array<Amplifier, kMaxChannels> unit;
    dsp::Oversampler os;
    VoiceInput input;
    std::uint32_t channels = 0, cells = 0, factor = 1;
    double rate = 48000.0;
    double level = 1.0;
    double tap = 0.0;
    bool loop = false;
    // Both inputs have been the same bits since reset(): unit[0] plays for both.
    bool mono = true;
    Controls target{}, applied{};
    double sag = kOwnSag;
    std::uint64_t misses = 0;
    std::uint32_t passes = 0;

    bool build(const HeadSpec& spec, Amplifier& a, double top_rate, const char** error) const;
    void apply(const Controls& c) noexcept SONORA_RT;
    void move_bright(std::uint32_t frames) noexcept SONORA_RT;
    void part_channels() noexcept SONORA_RT;
    double power_tick(Amplifier& a, double x) noexcept SONORA_RT;
    void run(Amplifier& a, double* top, std::uint32_t n) noexcept SONORA_RT;
    void reset() noexcept SONORA_RT;
    void process(float* const* io, std::uint32_t frames) noexcept SONORA_RT;
    void calibrate();
};

// Each cell is biased from the one before it, so the chain is prepared in the
// signal's order.
bool HeadEngine::State::build(const HeadSpec& spec, Amplifier& a, double top_rate, const char** error) const {
    double rest = 0.0;
    for (std::uint32_t k = 0; k < cells; ++k) {
        if (!a.cell[k].prepare(spec.cell[k], top_rate, rest, applied.data(), kHeadKnobCount, error)) return false;
        rest = a.cell[k].rest_voltage(spec.cell[k].output[0]);
    }
    if (!a.inverter.prepare(spec.inverter, top_rate, rest, applied.data(), kHeadKnobCount, error)) return false;
    return a.power.prepare(spec.power, top_rate, a.inverter.rest_voltage(spec.inverter.output[0]),
                           a.inverter.rest_voltage(spec.inverter.output[1]), error);
}

// Both amplifiers always, also while one plays: they must be alike when the
// inputs part, and a moving knob is the only time it costs anything.
void HeadEngine::State::apply(const Controls& c) noexcept SONORA_RT {
    if (c == applied) return;
    applied = c;
    for (std::uint32_t ch = 0; ch < channels; ++ch) {
        for (std::uint32_t k = 0; k < cells; ++k) unit[ch].cell[k].set_controls(applied.data());
        unit[ch].inverter.set_controls(applied.data());
    }
}

// The other pots follow parameters that are smoothed already; Bright is a
// switch, so its ramp is made here.
void HeadEngine::State::move_bright(std::uint32_t frames) noexcept SONORA_RT {
    constexpr std::uint32_t b = at(HeadKnob::Bright);
    Controls c = target;
    const double step = frames / (kBrightSeconds * rate);
    c[b] = applied[b] + dsp::clamp(target[b] - applied[b], -step, step);
    apply(c);
}

void HeadEngine::State::part_channels() noexcept SONORA_RT {
    for (std::uint32_t k = 0; k < cells; ++k) unit[1].cell[k].copy_state(unit[0].cell[k]);
    unit[1].inverter.copy_state(unit[0].inverter);
    unit[1].power.copy_state(unit[0].power);
    unit[1].tap1 = unit[0].tap1;
    unit[1].tap2 = unit[0].tap2;
    mono = false;
}

// The inverter and the power stage at one instant: find the tap voltage that
// the inverter, the valves and the load agree on. Newton on
// g(f) = tap * out(f) - f, from the last two samples' line.
double HeadEngine::State::power_tick(Amplifier& a, double x) noexcept SONORA_RT {
    double f = loop ? 2.0 * a.tap1 - a.tap2 : 0.0;
    double plate[dsp::kMaxOutputs] = {};
    double out = 0.0;
    std::uint32_t pass = 1;
    for (;; ++pass) {
        a.inverter.solve(x, f, plate);
        out = a.power.solve(plate[0], plate[1]);
        if (!loop) break;
        const double err = tap * out - f;
        if (std::fabs(err) <= kLoopVolts) break;
        if (pass == kMaxLoopPasses || !std::isfinite(err)) {
            ++misses;
            break;
        }
        double slope = tap * (a.power.slope_a() * a.inverter.feedback_slope(0) +
                              a.power.slope_b() * a.inverter.feedback_slope(1)) -
                       1.0;
        // Negative feedback keeps this at -1 or below; where it does not, the
        // plain fixed-point step is the safe one.
        if (!(slope < -0.5)) slope = -1.0;
        f -= err / slope;
    }
    passes = std::max(passes, pass);
    a.inverter.commit();
    a.power.commit();
    if (!std::isfinite(out)) out = 0.0;
    a.tap2 = a.tap1;
    a.tap1 = tap * out;
    return out;
}

void HeadEngine::State::run(Amplifier& a, double* top, std::uint32_t n) noexcept SONORA_RT {
    for (std::uint32_t i = 0; i < n; ++i) top[i] *= kVoltsPerFs;
    for (std::uint32_t k = 0; k < cells; ++k) {
        double out[dsp::kMaxOutputs] = {};
        for (std::uint32_t i = 0; i < n; ++i) {
            a.cell[k].solve(top[i], 0.0, out);
            a.cell[k].commit();
            top[i] = out[0];
        }
    }
    for (std::uint32_t i = 0; i < n; ++i) top[i] = level * power_tick(a, top[i]);
}

void HeadEngine::State::reset() noexcept SONORA_RT {
    os.reset();
    input.reset();
    for (std::uint32_t ch = 0; ch < channels; ++ch) {
        Amplifier& a = unit[ch];
        for (std::uint32_t k = 0; k < cells; ++k) a.cell[k].reset();
        a.inverter.reset();
        a.power.reset();
        a.tap1 = a.tap2 = 0.0;
    }
    mono = true;
}

void HeadEngine::State::process(float* const* io, std::uint32_t frames) noexcept SONORA_RT {
    move_bright(frames);
    if (mono && channels == 2 && std::memcmp(io[0], io[1], frames * sizeof(float)) != 0) part_channels();
    // Both channels go through the gate, TIGHT and the oversampler even while
    // one amplifier plays: they are cheap, and their states then need no copy.
    input.process(io, channels, frames);
    const std::uint32_t n = frames * factor;
    double* top[kMaxChannels] = {};
    for (std::uint32_t c = 0; c < channels; ++c) top[c] = os.up(c, io[c], frames);
    run(unit[0], top[0], n);
    for (std::uint32_t c = 1; c < channels; ++c) {
        if (mono) std::memcpy(top[c], top[0], n * sizeof(double));
        else run(unit[c], top[c], n);
    }
    for (std::uint32_t c = 0; c < channels; ++c) os.down(c, io[c], frames);
}

// As VoiceEngine::calibrate(): E2, B2 and E3, twelve harmonics each at 1/k, at
// -12 dBFS with the controls at noon, in and out under a loudspeaker-like
// low-pass. Leaves `level` set and the circuit at rest.
void HeadEngine::State::calibrate() {
    const auto frames = static_cast<std::uint32_t>(0.25 * rate);
    const std::uint32_t from = frames / 5;
    std::vector<double> chord(frames, 0.0);
    double peak = 0.0;
    for (std::uint32_t i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / rate;
        for (double f0 : {82.4, 123.5, 164.8})
            for (int k = 1; k <= 12; ++k) chord[i] += std::sin(dsp::kTwoPi * f0 * k * t + k * k) / k;
        peak = std::max(peak, std::fabs(chord[i]));
    }
    const double scale = dsp::db_to_gain(-12.0) / peak;
    const double pole = std::exp(-dsp::kTwoPi * 4000.0 / rate);
    double ear_in = 0.0, ear_out = 0.0, in2 = 0.0, out2 = 0.0;
    float buf[kMaxChannels][kChunk];
    float* io[kMaxChannels] = {buf[0], buf[1]};
    for (std::uint32_t pos = 0; pos + kChunk <= frames; pos += kChunk) {
        for (std::uint32_t i = 0; i < kChunk; ++i) buf[0][i] = buf[1][i] = static_cast<float>(scale * chord[pos + i]);
        process(io, kChunk);
        for (std::uint32_t i = 0; i < kChunk; ++i) {
            const double x = scale * chord[pos + i];
            ear_in = x + pole * (ear_in - x);
            ear_out = buf[0][i] + pole * (ear_out - buf[0][i]);
            if (pos < from) continue;
            in2 += ear_in * ear_in;
            out2 += ear_out * ear_out;
        }
    }
    if (out2 > 0.0 && std::isfinite(out2)) level = dsp::clamp(std::sqrt(in2 / out2), 1e-3, 1e3);
    reset();
}

HeadEngine::HeadEngine() = default;
HeadEngine::~HeadEngine() = default;

bool HeadEngine::prepare(const HeadSpec& spec, HeadQuality quality, double sample_rate, std::uint32_t channels) {
    s_.reset();
    error_ = "";
    const auto refuse = [this](const char* why) {
        error_ = why;
        return false;
    };
    if (spec.cells == 0) return refuse("this head has no circuit yet");
    if (spec.cells > kMaxHeadCells || spec.inverter.outputs != 2) return refuse("this head's circuit is not one");
    if (channels < 1 || channels > kMaxChannels || !(sample_rate > 0.0)) return refuse("unsupported session");

    auto s = std::make_unique<State>();
    s->channels = channels;
    s->cells = spec.cells;
    s->rate = sample_rate;
    const std::uint32_t base = quality == HeadQuality::Standard ? 4 : 2;
    s->factor = sample_rate < 60000.0 ? base : base / 2;
    const double top_rate = sample_rate * s->factor;
    if (!s->os.prepare(s->factor, channels, kChunk)) return refuse("the oversampler refused this session");
    s->target = s->applied = HeadKnobs{}.pos;
    const char* why = "a circuit of this head cannot be solved";
    for (std::uint32_t c = 0; c < channels; ++c)
        if (!s->build(spec, s->unit[c], top_rate, &why)) return refuse(why);
    s->tap = spec.power.feedback_tap.v;
    s->loop = s->tap != 0.0 && reads_feedback(spec.inverter);
    s->input.prepare(sample_rate);
    s_ = std::move(s);

    set_knobs(HeadKnobs{}, true);
    s_->reset();
    s_->calibrate();
    s_->misses = 0;
    s_->passes = 0;
    return true;
}

std::uint32_t HeadEngine::latency() const noexcept { return s_ ? s_->os.latency() : 0; }
double HeadEngine::level() const noexcept { return s_ ? s_->level : 1.0; }

void HeadEngine::reset() noexcept SONORA_RT {
    if (s_) s_->reset();
}

void HeadEngine::set_knobs(const HeadKnobs& k, bool jump) noexcept SONORA_RT {
    if (!s_) return;
    s_->input.set(k.gate_db, k.tight_hz, jump ? 0 : kChunk);
    s_->target = k.pos;
    if (jump) s_->apply(k.pos);
    if (k.sag != s_->sag || jump) {
        s_->sag = k.sag;
        for (std::uint32_t c = 0; c < s_->channels; ++c) s_->unit[c].power.set_sag(k.sag / kOwnSag);
    }
}

void HeadEngine::process(float* const* io, std::uint32_t frames) noexcept SONORA_RT {
    if (!s_ || frames == 0 || frames > kChunk) return;
    s_->process(io, frames);
}

std::uint64_t HeadEngine::restarts() const noexcept {
    std::uint64_t n = 0;
    if (!s_) return n;
    for (std::uint32_t c = 0; c < s_->channels; ++c) {
        const Amplifier& a = s_->unit[c];
        for (std::uint32_t k = 0; k < s_->cells; ++k) n += a.cell[k].restarts();
        n += a.inverter.restarts() + a.power.restarts();
    }
    return n;
}

std::uint64_t HeadEngine::loop_misses() const noexcept { return s_ ? s_->misses : 0; }
std::uint32_t HeadEngine::max_loop_passes() const noexcept { return s_ ? s_->passes : 0; }

}  // namespace sonora::native::amp
