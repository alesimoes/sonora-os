// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/neural_render/signals.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "sonora/json/json.h"

namespace sonora::neural_render {

namespace {

constexpr double kPi = 3.14159265358979323846;

// xorshift32 (Marsaglia 2003): the generator's whole state is one word, so
// a seed fully determines a signal on every platform.
struct Rng {
    std::uint32_t s;
    explicit Rng(std::uint32_t seed) : s(seed != 0 ? seed : 0x9E3779B9u) {
        for (int i = 0; i < 8; ++i) next();  // small seeds start correlated
    }
    std::uint32_t next() {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    double uniform() { return (next() >> 8) * (1.0 / 16777216.0); }  // [0, 1)
    double bipolar() { return 2.0 * uniform() - 1.0; }
    int range(int lo, int hi) { return lo + static_cast<int>(next() % static_cast<std::uint32_t>(hi - lo + 1)); }
};

double db_to_lin(double db) { return std::pow(10.0, db / 20.0); }

// 10 ms raised-cosine in and out, so no signal starts or ends on a step.
void fade_edges(std::vector<float>& x, double rate, double in_seconds = 0.01, double out_seconds = 0.01) {
    auto ramp = [&](double seconds, bool front) {
        const std::size_t n = std::min(static_cast<std::size_t>(seconds * rate), x.size() / 2);
        for (std::size_t i = 0; i < n; ++i) {
            const auto g = static_cast<float>(0.5 - 0.5 * std::cos(kPi * (static_cast<double>(i) + 0.5) / static_cast<double>(n)));
            x[front ? i : x.size() - 1 - i] *= g;
        }
    };
    ramp(in_seconds, true);
    ramp(out_seconds, false);
}

void normalise_peak(std::vector<float>& x, double dbfs) {
    float peak = 0.0f;
    for (float v : x) peak = std::max(peak, std::fabs(v));
    if (peak <= 0.0f) return;
    const auto g = static_cast<float>(db_to_lin(dbfs) / peak);
    for (float& v : x) v *= g;
}

std::vector<float> make_sine(const SignalSpec& s, double rate) {
    const auto n = static_cast<std::size_t>(s.seconds * rate);
    std::vector<float> x(n);
    // Level interpolates in dB so a ramp is exponential in amplitude;
    // sine (dbfs_to == dbfs) is the constant case. Phase accumulates, so a
    // changing level never changes the frequency.
    double phase = 0.0;
    const double step = 2.0 * kPi * s.f1 / rate;
    for (std::size_t i = 0; i < n; ++i) {
        const double t = n > 1 ? static_cast<double>(i) / static_cast<double>(n - 1) : 0.0;
        x[i] = static_cast<float>(db_to_lin(s.dbfs + (s.dbfs_to - s.dbfs) * t) * std::sin(phase));
        phase += step;
    }
    fade_edges(x, rate);
    return x;
}

std::vector<float> make_sweep(const SignalSpec& s, double rate) {
    const auto n = static_cast<std::size_t>(s.seconds * rate);
    std::vector<float> x(n);
    const double l = std::log(s.f2 / s.f1);
    const double k = 2.0 * kPi * s.f1 * s.seconds / l;
    const double a = db_to_lin(s.dbfs);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / rate;
        x[i] = static_cast<float>(a * std::sin(k * (std::exp(t * l / s.seconds) - 1.0)));
    }
    fade_edges(x, rate);
    return x;
}

// Pink noise, Paul Kellet's refined filter (musicdsp.org, public domain):
// -3 dB/oct within 0.05 dB over the audio band. The level then changes
// slowly (a random walk of 4 s steps in [dbfs_min, dbfs_max]) so the net
// sees every level, not only the peak.
std::vector<float> make_pink(const SignalSpec& s, double rate) {
    Rng rng(s.seed);
    const auto n = static_cast<std::size_t>(s.seconds * rate);
    std::vector<float> x(n);
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const double w = rng.bipolar();
        b0 = 0.99886 * b0 + w * 0.0555179;
        b1 = 0.99332 * b1 + w * 0.0750759;
        b2 = 0.96900 * b2 + w * 0.1538520;
        b3 = 0.86650 * b3 + w * 0.3104856;
        b4 = 0.55000 * b4 + w * 0.5329522;
        b5 = -0.7616 * b5 - w * 0.0168980;
        x[i] = static_cast<float>(b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362);
        b6 = w * 0.115926;
    }
    normalise_peak(x, 0.0);
    const std::size_t seg = static_cast<std::size_t>(4.0 * rate);
    for (std::size_t at = 0; at < n; at += seg) {
        const double lvl = s.dbfs_min + (s.dbfs_max - s.dbfs_min) * rng.uniform();
        const auto g = static_cast<float>(db_to_lin(lvl));
        const std::size_t end = std::min(n, at + seg);
        for (std::size_t i = at; i < end; ++i) x[i] *= g;
    }
    fade_edges(x, rate);
    return x;
}

// One Karplus-Strong string (K. Karplus, A. Strong, Computer Music J. 7(2),
// 1983) with the loop's half-sample delay and the pitch tuned by a
// first-order allpass (D. Jaffe, J. O. Smith, Computer Music J. 7(2), 1983).
// The excitation is a low-passed noise burst combed at the pick position, so
// the spectrum falls the way a plucked string's does. Our own synthesis, no
// recording.
std::vector<float> make_note(Rng& rng, double rate, int midi, double seconds) {
    const double f0 = 440.0 * std::pow(2.0, (midi - 69) / 12.0);
    const double period = rate / f0;
    const double total = period - 0.5;  // the averaging filter's delay
    const auto len = static_cast<std::size_t>(std::floor(total - 0.3));
    const double frac = total - static_cast<double>(len);
    const double c = (1.0 - frac) / (1.0 + frac);
    std::vector<double> buf(len);
    double lp = 0.0;
    const double bright = 0.35 + 0.5 * rng.uniform();
    for (double& v : buf) {
        lp += bright * (rng.bipolar() - lp);
        v = lp;
    }
    const std::size_t pick = std::max<std::size_t>(1, static_cast<std::size_t>(static_cast<double>(len) * (0.1 + 0.3 * rng.uniform())));
    std::vector<double> combed(buf);
    for (std::size_t i = 0; i < len; ++i) combed[i] = buf[i] - buf[(i + len - pick) % len];
    buf = combed;
    // Decay per loop pass from a target T60 of 1-3 s, so low strings ring
    // on and high ones die sooner, as in the instrument.
    const double t60 = 1.0 + 2.0 * rng.uniform();
    const double loop_gain = std::pow(10.0, -3.0 * period / (t60 * rate));
    const auto n = static_cast<std::size_t>(seconds * rate);
    std::vector<float> out(n);
    std::size_t pos = 0;
    double ap_x = 0.0, ap_y = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double cur = buf[pos];
        const double nxt = buf[(pos + 1) % len];
        const double avg = loop_gain * 0.5 * (cur + nxt);
        const double y = c * (avg - ap_y) + ap_x;
        ap_x = avg;
        ap_y = y;
        buf[pos] = y;
        pos = (pos + 1) % len;
        out[i] = static_cast<float>(cur);
    }
    return out;
}

std::vector<float> make_pluck(const SignalSpec& s, double rate) {
    Rng rng(s.seed);
    std::vector<float> all;
    for (int k = 0; k < s.notes; ++k) {
        const int midi = rng.range(s.midi_min, s.midi_max);
        std::vector<float> note = make_note(rng, rate, midi, s.seconds);
        // A 1 ms attack keeps the pluck's transient (and avoids a step), the
        // 50 ms release ends the note; the level is set after the fades so the
        // peak is the one asked for.
        fade_edges(note, rate, 0.001, 0.05);
        normalise_peak(note, s.dbfs_min + (s.dbfs_max - s.dbfs_min) * rng.uniform());
        all.insert(all.end(), note.begin(), note.end());
    }
    return all;
}

bool number(const json::Value& v, const char* key, double* out, std::string* error) {
    const json::Value* f = v.find(key);
    if (f == nullptr) return true;
    if (!f->is_number() || !f->to_double(*out) || !std::isfinite(*out)) {
        *error = std::string("signal field \"") + key + "\" is not a finite number";
        return false;
    }
    return true;
}

bool integer(const json::Value& v, const char* key, int* out, std::string* error) {
    const json::Value* f = v.find(key);
    if (f == nullptr) return true;
    std::int64_t n = 0;
    if (!f->is_number() || !f->to_int64(n) || n < -1000000 || n > 1000000) {
        *error = std::string("signal field \"") + key + "\" is not an integer";
        return false;
    }
    *out = static_cast<int>(n);
    return true;
}

}  // namespace

bool parse_signal(const json::Value& v, SignalSpec* out, std::string* error) {
    SignalSpec s;
    if (!v.is_object()) {
        *error = "a signal is not an object";
        return false;
    }
    const json::Value* kind = v.find("kind");
    if (kind == nullptr || !kind->is_string()) {
        *error = "a signal has no \"kind\"";
        return false;
    }
    s.kind = kind->text();
    static const char* const kinds[] = {"sweep", "noise", "level_ramp", "sine", "pluck"};
    if (std::find_if(std::begin(kinds), std::end(kinds), [&](const char* k) { return s.kind == k; }) == std::end(kinds)) {
        *error = "unknown signal kind \"" + s.kind + "\"";
        return false;
    }
    int seed = 1;
    const bool ok = number(v, "seconds", &s.seconds, error) && number(v, "f1", &s.f1, error) &&
                    number(v, "f2", &s.f2, error) && number(v, "dbfs", &s.dbfs, error) &&
                    number(v, "dbfs_to", &s.dbfs_to, error) && number(v, "dbfs_min", &s.dbfs_min, error) &&
                    number(v, "dbfs_max", &s.dbfs_max, error) && integer(v, "midi_min", &s.midi_min, error) &&
                    integer(v, "midi_max", &s.midi_max, error) && integer(v, "notes", &s.notes, error) &&
                    integer(v, "count", &s.count, error) && integer(v, "seed", &seed, error);
    if (!ok) return false;
    if (v.find("dbfs_to") == nullptr) s.dbfs_to = s.dbfs;
    s.seed = static_cast<std::uint32_t>(seed);
    if (s.seconds <= 0.0 || s.seconds > 600.0) {
        *error = "signal \"seconds\" must be in (0, 600]";
        return false;
    }
    if (s.f1 <= 0.0 || (s.kind == "sweep" && s.f2 <= s.f1) || s.dbfs > 12.0 || s.dbfs_max > 12.0) {
        *error = "signal frequency or level out of range";
        return false;
    }
    if (s.midi_min < 12 || s.midi_max > 108 || s.midi_min > s.midi_max || s.notes < 1 || s.count < 1) {
        *error = "signal midi range, notes or count out of range";
        return false;
    }
    *out = s;
    return true;
}

std::vector<float> synthesize(const SignalSpec& s, double rate) {
    if (s.kind == "sweep") return make_sweep(s, rate);
    if (s.kind == "noise") return make_pink(s, rate);
    if (s.kind == "level_ramp" || s.kind == "sine") return make_sine(s, rate);
    if (s.kind == "pluck") return make_pluck(s, rate);
    return {};
}

std::vector<float> build_set(const SetSpec& set, double rate, double gap_seconds) {
    const std::vector<float> gap(static_cast<std::size_t>(gap_seconds * rate), 0.0f);
    std::vector<float> all = gap;
    for (const SignalSpec& spec : set.signals) {
        for (int i = 0; i < spec.count; ++i) {
            SignalSpec one = spec;
            one.seed = spec.seed + static_cast<std::uint32_t>(i);
            const std::vector<float> x = synthesize(one, rate);
            all.insert(all.end(), x.begin(), x.end());
            all.insert(all.end(), gap.begin(), gap.end());
        }
    }
    return all;
}

}  // namespace sonora::neural_render
