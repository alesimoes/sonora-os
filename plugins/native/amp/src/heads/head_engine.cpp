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
// A first error over this means the circuit has changed regime since the last
// sample, and its slope with it.
constexpr double kFreshSlopeVolts = 0.1;
// Two passes nearer than this say more of the solvers' tolerances than of the
// loop's slope.
constexpr double kSecantVolts = 1e-3;
// A bend of the tap's voltage over this in a sample is a jump, not a curve.
constexpr double kJumpVolts = 5.0;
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
    double tap[3] = {};  // the last tap voltages the loop agreed on, newest first
    double slope = 0.0;  // of the loop's error, as last known; 0: not known
    // The inverter's plates at rest: as the power stage was biased, and now. A
    // pot before them can move them (grid current through it), and the coupling
    // capacitors keep that from the power stage.
    double biased[2] = {}, rest[2] = {};
};

}  // namespace

struct HeadEngine::State {
    std::array<Amplifier, kMaxChannels> unit;
    dsp::Oversampler os;
    VoiceInput input;
    std::uint32_t channels = 0, cells = 0, factor = 1;
    dsp::Node cell_out[kMaxHeadCells] = {}, plate[2] = {};
    dsp::ValveTables tables;  // both amplifiers' valves read the same few
    double rate = 48000.0;
    double level = 1.0;
    double tap = 0.0;
    bool loop = false;
    // Both inputs have been the same bits since reset(): unit[0] plays for
    // both, and unit[1] is out of date until part_channels().
    bool mono = true;
    Controls target{}, applied{};
    double sag = kOwnSag;
    std::uint64_t misses = 0;
    std::uint32_t passes = 0;

    bool build(const HeadSpec& spec, Amplifier& a, double top_rate, const char** error);
    std::uint32_t playing() const noexcept SONORA_RT { return mono ? 1 : channels; }
    bool resting(const Amplifier& a) const noexcept SONORA_RT;
    void rest_chain(Amplifier& a, bool restart) noexcept SONORA_RT;
    void apply(const Controls& c) noexcept SONORA_RT;
    void move_bright(std::uint32_t frames) noexcept SONORA_RT;
    void part_channels() noexcept SONORA_RT;
    double loop_slope(const Amplifier& a) const noexcept SONORA_RT;
    double power_tick(Amplifier& a, double x) noexcept SONORA_RT;
    void run(Amplifier& a, double* top, std::uint32_t n) noexcept SONORA_RT;
    void reset() noexcept SONORA_RT;
    void process(float* const* io, std::uint32_t frames) noexcept SONORA_RT;
    void calibrate();
};

// Each cell is biased from the one before it, so the chain is prepared in the
// signal's order.
bool HeadEngine::State::build(const HeadSpec& spec, Amplifier& a, double top_rate, const char** error) {
    double rest = 0.0;
    for (std::uint32_t k = 0; k < cells; ++k) {
        if (!a.cell[k].prepare(spec.cell[k], top_rate, rest, applied.data(), kHeadKnobCount, error, &tables))
            return false;
        rest = a.cell[k].rest_voltage(cell_out[k]);
    }
    if (!a.inverter.prepare(spec.inverter, top_rate, rest, applied.data(), kHeadKnobCount, error, &tables)) return false;
    for (std::uint32_t p = 0; p < 2; ++p) a.biased[p] = a.rest[p] = a.inverter.rest_voltage(plate[p]);
    return a.power.prepare(spec.power, top_rate, a.biased[0], a.biased[1], error);
}

bool HeadEngine::State::resting(const Amplifier& a) const noexcept SONORA_RT {
    for (std::uint32_t k = 0; k < cells; ++k)
        if (!a.cell[k].at_rest()) return false;
    return a.inverter.at_rest();
}

// Each cell's rest is the next one's: without this, a pot that moved a plate
// by a volt is a volt's step into what follows, a click out of silence.
void HeadEngine::State::rest_chain(Amplifier& a, bool restart) noexcept SONORA_RT {
    double rest = 0.0;
    for (std::uint32_t k = 0; k < cells; ++k) {
        a.cell[k].set_rest_input(rest);
        if (restart) a.cell[k].reset();
        rest = a.cell[k].rest_voltage(cell_out[k]);
    }
    a.inverter.set_rest_input(rest);
    if (restart) a.inverter.reset();
    for (std::uint32_t p = 0; p < 2; ++p) a.rest[p] = a.inverter.rest_voltage(plate[p]);
}

// Only what plays: part_channels() copies the pots with the rest.
void HeadEngine::State::apply(const Controls& c) noexcept SONORA_RT {
    if (c == applied) return;
    applied = c;
    for (std::uint32_t ch = 0; ch < playing(); ++ch) {
        Amplifier& a = unit[ch];
        const bool silent = resting(a);
        for (std::uint32_t k = 0; k < cells; ++k) a.cell[k].set_controls(applied.data());
        a.inverter.set_controls(applied.data());
        if (silent) rest_chain(a, false);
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
    for (std::uint32_t n = 0; n < 3; ++n) unit[1].tap[n] = unit[0].tap[n];
    unit[1].slope = unit[0].slope;
    for (std::uint32_t p = 0; p < 2; ++p) unit[1].rest[p] = unit[0].rest[p];
    mono = false;
}

// d(err) / d(f) of power_tick() at the last solve. Negative feedback keeps it
// at -1 or below; where it does not, the plain fixed-point step is the safe one.
double HeadEngine::State::loop_slope(const Amplifier& a) const noexcept SONORA_RT {
    const double s = tap * (a.power.slope_a() * a.inverter.feedback_slope(0) +
                            a.power.slope_b() * a.inverter.feedback_slope(1)) -
                     1.0;
    return s < -0.5 ? s : -1.0;
}

// Where the loop is expected: on the last three samples' parabola, unless it
// has just jumped (the load's current cut off), when a parabola overshoots.
double predicted(const double (&tap)[3]) noexcept SONORA_RT {
    const double first = tap[0] - tap[1], second = first - (tap[1] - tap[2]);
    return std::fabs(second) > kJumpVolts ? tap[0] : tap[0] + first + second;
}

// The inverter and the power stage at one instant: find the tap voltage that
// the inverter, the valves and the load agree on. Newton on
// g(f) = tap * out(f) - f, which falls with f. The slope costs a third of a
// solve and moves slowly, so the last one serves, brought up to date by the
// secant through the last two passes, while it does its work: a step that
// leaves over a tenth of the error, or a first error too large to be the
// prediction's, has it worked out again. Where both plates cut off, g is
// a cliff between two gentle slopes and Newton goes from one to the other for
// ever: when a step has not halved the error, the next one is the secant
// between the nearest points on either side.
double HeadEngine::State::power_tick(Amplifier& a, double x) noexcept SONORA_RT {
    double f = loop ? predicted(a.tap) : 0.0;
    double plates[dsp::kMaxOutputs] = {};
    double out = 0.0, f_last = 0.0, err_last = 0.0;
    double lo = 0.0, err_lo = 0.0, hi = 0.0, err_hi = 0.0;  // err > 0 at lo, < 0 at hi; 0: not known
    std::uint32_t pass = 1;
    for (;; ++pass) {
        a.inverter.solve(x, f, plates);
        out = a.power.solve(a.biased[0] + (plates[0] - a.rest[0]), a.biased[1] + (plates[1] - a.rest[1]));
        if (!loop) break;
        const double err = tap * out - f, size = std::fabs(err);
        if (size <= kLoopVolts) break;
        if (pass == kMaxLoopPasses || !std::isfinite(err)) {
            ++misses;
            break;
        }
        (err > 0.0 ? lo : hi) = f;
        (err > 0.0 ? err_lo : err_hi) = err;
        const double before = std::fabs(err_last), moved = f - f_last;
        if (a.slope == 0.0 || size > (pass == 1 ? kFreshSlopeVolts : 0.1 * before)) {
            a.slope = loop_slope(a);
        } else if (pass > 1 && std::fabs(moved) > kSecantVolts) {
            const double secant = (err - err_last) / moved;
            if (secant < -0.5) a.slope = secant;
        }
        const bool stuck = pass > 1 && size > 0.5 * before && err_lo != 0.0 && err_hi != 0.0;
        f_last = f;
        err_last = err;
        f = stuck ? lo + (hi - lo) * (err_lo / (err_lo - err_hi)) : f - err / a.slope;
    }
    passes = std::max(passes, pass);
    a.inverter.commit();
    a.power.commit();
    if (!std::isfinite(out)) out = 0.0;
    a.tap[2] = a.tap[1];
    a.tap[1] = a.tap[0];
    // Silence stays silence: the last bits of the rest point go round no loop.
    a.tap[0] = a.inverter.at_rest() ? 0.0 : tap * out;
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
    mono = true;
    Amplifier& a = unit[0];
    rest_chain(a, true);
    a.power.reset();
    for (double& t : a.tap) t = 0.0;
    a.slope = 0.0;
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
    for (std::uint32_t k = 0; k < spec.cells; ++k) s->cell_out[k] = spec.cell[k].output[0];
    for (std::uint32_t p = 0; p < 2; ++p) s->plate[p] = spec.inverter.output[p];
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
