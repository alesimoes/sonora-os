// SPDX-License-Identifier: GPL-3.0-or-later
#include "pyin_track.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>

namespace sonora::analyze::vocalglue {

namespace {

constexpr int kThresholds = 100;
constexpr std::size_t kMaxCandidates = 6;
constexpr double kSubOctaveMargin = 0.05;
constexpr double kNegInf = -std::numeric_limits<double>::infinity();

struct Candidate {
    float cents = 0.0f;
    float mass = 0.0f;
    float aperiodicity = 1.0f;
};

// What one frame says: a few pitch candidates with probabilities, and the
// probability that none of them is real (the remainder to 1).
struct FrameEvidence {
    Candidate c[kMaxCandidates];
    std::size_t n = 0;
    double voiced = 0.0;
};

// Beta(2, 18) weights at 0.01 .. 1.00 (pYIN's prior over the YIN threshold:
// mean 0.1, so a clear dip counts for much more than a marginal one).
std::vector<double> threshold_weights() {
    std::vector<double> w(kThresholds);
    double sum = 0.0;
    for (int k = 0; k < kThresholds; ++k) {
        const double x = 0.01 * double(k + 1);
        w[std::size_t(k)] = x * std::pow(1.0 - x, 17.0);
        sum += w[std::size_t(k)];
    }
    for (double& v : w) v /= sum;
    return w;
}

std::vector<float> decimate(const std::vector<float>& in, std::size_t factor) {
    if (factor <= 1) return in;
    std::vector<float> out(in.size() / factor);
    for (std::size_t i = 0; i < out.size(); ++i) {
        float sum = 0.0f;
        for (std::size_t k = 0; k < factor; ++k) sum += in[i * factor + k];
        out[i] = sum / float(factor);
    }
    return out;
}

// YIN steps 2 and 3 (de Cheveigne and Kawahara, JASA 111(4), 2002): the
// difference function and its cumulative-mean normalisation over a window of
// `window` samples. The window is centred on the frame whatever the lag: the
// pairs compared for lag tau sit tau / 2 either side of the centre, where the
// plain YIN layout (one fixed window, x[j + tau] after it) puts the estimate
// up to 6 ms before the frame's time. That lag, a few degrees of a 5.5 Hz
// vibrato, is what stopped the vibrato scaling from cancelling it exactly.
struct Analyser {
    std::size_t tau_min = 0, tau_max = 0, window = 0, reach = 0;
    std::vector<float> samples;  // [centre - reach, centre + reach)
    std::vector<double> d;

    void load(const std::vector<float>& x, long centre) {
        const long start = centre - long(reach);
        for (std::size_t j = 0; j < samples.size(); ++j) {
            const long at = start + long(j);
            samples[j] = (at >= 0 && at < long(x.size())) ? x[std::size_t(at)] : 0.0f;
        }
    }
    double rms() const {
        double e = 0.0;
        const std::size_t from = reach - window / 2;
        for (std::size_t j = 0; j < window; ++j) e += double(samples[from + j]) * double(samples[from + j]);
        return std::sqrt(e / double(window));
    }
    void cmndf() {
        d[0] = 1.0;
        double running = 0.0;
        for (std::size_t tau = 1; tau <= tau_max + 1; ++tau) {
            const std::size_t lo = reach - window / 2 - tau / 2;
            const float* a = &samples[lo];
            const float* b = &samples[lo + tau];
            double sum = 0.0;
            for (std::size_t j = 0; j < window; ++j) {
                const double diff = double(a[j]) - double(b[j]);
                sum += diff * diff;
            }
            running += sum;
            d[tau] = running > 0.0 ? sum * double(tau) / running : 1.0;
        }
    }
    // The value of the parabola through the dip's three points, at its
    // bottom. A period that falls between two samples (a 330 Hz note at the
    // 16 kHz the analysis runs at is 48.5 samples) reads 0.16 at the nearest
    // lag where its octave, an exact 97 samples, reads 0.005: compared as
    // they stand, the octave wins a note the true period should keep.
    double depth(std::size_t tau) const {
        const double lo = d[tau - 1], mid = d[tau], hi = d[tau + 1];
        const double denom = lo - 2.0 * mid + hi;
        if (denom <= 0.0) return mid;
        return std::max(0.0, mid - (lo - hi) * (lo - hi) / (8.0 * denom));
    }
    double refine(std::size_t tau) const {
        const double a = d[tau - 1], b = d[tau], c = d[tau + 1];
        const double denom = a - 2.0 * b + c;
        if (denom == 0.0) return double(tau);
        return double(tau) + std::clamp((a - c) / (2.0 * denom), -1.0, 1.0);
    }
};

// The threshold distribution turned into candidates: the threshold s picks
// a local minimum of d below s (YIN's first one, see below) and hands it the
// weight of s.
void evidence_of(const Analyser& a, double rate_d, double a4_hz, double octave_cost,
                 const std::vector<double>& weights, FrameEvidence& ev) {
    struct Min {
        std::size_t tau;
        double value;
        double mass;
    };
    Min mins[64];
    std::size_t nm = 0;
    for (std::size_t tau = a.tau_min; tau <= a.tau_max && nm < 64; ++tau) {
        if (a.d[tau] < a.d[tau - 1] && a.d[tau] <= a.d[tau + 1]) mins[nm++] = {tau, a.depth(tau), 0.0};
    }
    double voiced = 0.0;
    for (int k = 0; k < kThresholds; ++k) {
        const double s = 0.01 * double(k + 1);
        // Among the dips under s take the shortest lag unless a longer one is
        // more periodic by more than octave_cost per octave of lag: plain
        // pYIN lets a noisy sub-octave dip win whenever it is a little lower
        // than the true one, and a whole note drops an octave.
        std::size_t pick = nm, first = nm;
        double best = 0.0;
        for (std::size_t m = 0; m < nm; ++m) {
            if (!(mins[m].value < s)) continue;
            if (first == nm) first = m;
            const double cost = mins[m].value + octave_cost * std::log2(double(mins[m].tau) / double(mins[first].tau));
            if (pick == nm || cost < best) pick = m, best = cost;
        }
        if (pick < nm) {
            mins[pick].mass += weights[std::size_t(k)];
            voiced += weights[std::size_t(k)];
        }
    }
    // A dip at half a longer dip's lag is that pitch's own octave: the long
    // lag is a sub-octave of it. Thresholds under the short dip's value can
    // only pick the long one, and with the Beta prior that is a large share of
    // the mass, so the long dip's mass moves to the short one unless the short
    // is clearly less periodic. The margin is far tighter than octave_cost: a
    // narrow /a/ on E4 has a strong second harmonic that leaves a short dip
    // 0.2 above the true one, and must keep its note. 0.05 was chosen inside
    // the 0 .. 0.15 range where the noise, narrow, wide and Klatt vowel tests
    // all pass (0.25 lets that /a/ jump an octave).
    for (std::size_t j = nm; j-- > 0;) {
        if (mins[j].mass <= 0.0) continue;
        for (std::size_t i = 0; i < j; ++i) {
            const double ratio = double(mins[j].tau) / double(mins[i].tau);
            if (std::fabs(ratio - 2.0) > 0.08 || mins[i].value >= mins[j].value + kSubOctaveMargin) continue;
            mins[i].mass += mins[j].mass;
            mins[j].mass = 0.0;
            break;
        }
    }
    std::sort(mins, mins + nm, [](const Min& x, const Min& y) { return x.mass > y.mass; });
    ev.n = 0;
    for (std::size_t m = 0; m < nm && ev.n < kMaxCandidates && mins[m].mass > 0.0; ++m) {
        Candidate& c = ev.c[ev.n++];
        c.cents = float(pitch::hz_to_cents(rate_d / a.refine(mins[m].tau), a4_hz));
        c.mass = float(mins[m].mass);
        c.aperiodicity = float(mins[m].value);
    }
    ev.voiced = voiced;
}

// The log-triangular transition: weight (1 - |j| / (J + 1)) for |j| <= J,
// normalised, so the sum over destinations is 1.
std::vector<double> log_kernel(int jump) {
    std::vector<double> k(std::size_t(jump) + 1);
    double sum = 0.0;
    for (int j = -jump; j <= jump; ++j) sum += 1.0 - double(std::abs(j)) / double(jump + 1);
    for (int j = 0; j <= jump; ++j) k[std::size_t(j)] = std::log((1.0 - double(j) / double(jump + 1)) / sum);
    return k;
}

struct Model {
    std::size_t bins = 0;
    double cents_min = 0.0, bin_cents = 20.0;
    std::size_t bin_of(double cents) const {
        const double b = std::lround((cents - cents_min) / bin_cents);
        return std::size_t(std::clamp(b, 0.0, double(bins - 1)));
    }
    double cents_of(std::size_t bin) const { return cents_min + bin_cents * double(bin); }
};

// log P(frame | state) for every state: voiced bins first, then unvoiced bins.
// A voiced bin has the frame's voiced probability times its share of the
// candidates (a little smoothed to the neighbouring bins, and with a floor so
// one wrong frame cannot veto a path); an unvoiced bin has what is left over,
// spread evenly over the bins (an unvoiced frame says nothing about pitch).
void observation(const FrameEvidence& ev, const Model& m, std::vector<double>& obs) {
    const double pv = std::clamp(ev.voiced, 1e-3, 1.0 - 1e-3);
    const double floor_share = 0.02 / double(m.bins);
    std::vector<double> q(m.bins, 0.0);
    double total = 0.0;
    for (std::size_t i = 0; i < ev.n; ++i) {
        const std::size_t b = m.bin_of(ev.c[i].cents);
        const double w = ev.c[i].mass;
        q[b] += 0.6 * w;
        if (b > 0) q[b - 1] += 0.2 * w;
        if (b + 1 < m.bins) q[b + 1] += 0.2 * w;
        total += w;
    }
    for (std::size_t b = 0; b < m.bins; ++b) {
        const double share = total > 0.0 ? 0.98 * q[b] / total : 0.0;
        obs[b] = std::log(pv * (share + floor_share));
        obs[m.bins + b] = std::log((1.0 - pv) / double(m.bins));
    }
}

struct Viterbi {
    Model m;
    std::vector<double> kernel;  // log, [0..J]
    int jump = 0;
    double stay = 0.0, flip = 0.0;  // log
    std::vector<std::uint16_t> back;  // frames * 2 * bins
    std::vector<double> delta, next, obs;

    void init(std::size_t frames) {
        back.assign(frames * 2 * m.bins, 0);
        delta.assign(2 * m.bins, std::log(0.5 / double(m.bins)));
        next.assign(2 * m.bins, 0.0);
        obs.assign(2 * m.bins, 0.0);
    }

    // Best predecessor of bin b among bins of one voicing, by the kernel.
    void window_max(const double* from, std::size_t b, double& best, std::size_t& arg) const {
        best = kNegInf;
        arg = b;
        const long lo = std::max<long>(0, long(b) - jump), hi = std::min<long>(long(m.bins) - 1, long(b) + jump);
        for (long s = lo; s <= hi; ++s) {
            const double v = from[s] + kernel[std::size_t(std::labs(s - long(b)))];
            if (v > best) best = v, arg = std::size_t(s);
        }
    }

    void step(std::size_t frame) {
        const std::size_t B = m.bins;
        std::uint16_t* bp = &back[frame * 2 * B];
        for (std::size_t b = 0; b < B; ++b) {
            double mv, mu;
            std::size_t av, au;
            window_max(delta.data(), b, mv, av);
            window_max(delta.data() + B, b, mu, au);
            // voiced destination
            if (mv + stay >= mu + flip) next[b] = mv + stay + obs[b], bp[b] = std::uint16_t(av);
            else next[b] = mu + flip + obs[b], bp[b] = std::uint16_t(B + au);
            // unvoiced destination
            if (mu + stay >= mv + flip) next[B + b] = mu + stay + obs[B + b], bp[B + b] = std::uint16_t(B + au);
            else next[B + b] = mv + flip + obs[B + b], bp[B + b] = std::uint16_t(av);
        }
        delta.swap(next);
    }

    // States of the best path, one per frame.
    void decode(std::size_t frames, std::vector<std::uint16_t>& path) const {
        path.assign(frames, 0);
        std::size_t s = std::size_t(std::max_element(delta.begin(), delta.end()) - delta.begin());
        for (std::size_t f = frames; f-- > 0;) {
            path[f] = std::uint16_t(s);
            s = back[f * 2 * m.bins + s];
        }
    }
};

bool check_config(const PyinConfig& c, uint32_t rate, std::string& why) {
    if (rate < 8000) {
        why = "pitch: sample rate " + std::to_string(rate) + " Hz is below 8000 Hz";
        return false;
    }
    if (!(c.min_hz >= 40.0 && c.max_hz > c.min_hz && c.max_hz <= 2000.0) || !(c.hop_ms >= 5.0 && c.hop_ms <= 10.0) ||
        !(c.bin_cents >= 5.0 && c.bin_cents <= 50.0) || !(c.max_jump_cents >= c.bin_cents) ||
        !(c.voicing_switch > 0.0 && c.voicing_switch < 0.5) || !(c.octave_cost >= 0.0 && c.octave_cost <= 1.0) || !(c.gate_db > -200.0 && c.gate_db < 0.0) ||
        !(c.a4_hz >= 400.0 && c.a4_hz <= 480.0)) {
        why = "pitch: the pYIN configuration is out of range";
        return false;
    }
    return true;
}

}  // namespace

bool PyinTracker::track(const std::vector<float>& mono, uint32_t rate, pitch::Contour& out, std::string& why) {
    if (!check_config(config_, rate, why)) return false;
    for (const float s : mono) {
        if (!std::isfinite(s)) {
            why = "pitch: the audio holds a non-finite sample";
            return false;
        }
    }
    const std::size_t factor = std::max<std::size_t>(1, rate / 16000);
    const std::vector<float> x = decimate(mono, factor);
    const double rate_d = double(rate) / double(factor);

    Analyser a;
    a.tau_min = std::max<std::size_t>(2, std::size_t(rate_d / config_.max_hz));
    a.tau_max = std::size_t(std::ceil(rate_d / config_.min_hz));
    a.window = a.tau_max;
    a.reach = a.window / 2 + (a.tau_max + 1) / 2 + a.tau_max + 4;  // the widest pair, tau_max + 1 apart
    a.samples.assign(2 * a.reach, 0.0f);
    a.d.assign(a.tau_max + 2, 1.0);

    pitch::Contour c;
    c.rate = rate;
    c.hop = std::max<std::size_t>(1, std::size_t(std::lround(config_.hop_ms * rate / 1000.0)));
    c.length = mono.size();
    c.a4_hz = config_.a4_hz;
    c.frames.assign(mono.size() / c.hop + 1, pitch::PitchFrame{});
    const std::size_t frames = c.frames.size();

    Viterbi v;
    v.m.cents_min = pitch::hz_to_cents(config_.min_hz, config_.a4_hz);
    v.m.bin_cents = config_.bin_cents;
    v.m.bins = std::size_t(std::ceil((pitch::hz_to_cents(config_.max_hz, config_.a4_hz) - v.m.cents_min) /
                                     config_.bin_cents)) + 1;
    v.jump = int(config_.max_jump_cents / config_.bin_cents);
    v.kernel = log_kernel(v.jump);
    v.stay = std::log(1.0 - config_.voicing_switch);
    v.flip = std::log(config_.voicing_switch);
    v.init(frames);

    const std::vector<double> weights = threshold_weights();
    std::vector<FrameEvidence> evidence(frames);
    const double gate = std::pow(10.0, config_.gate_db / 20.0);
    for (std::size_t i = 0; i < frames; ++i) {
        const long centre = long(i * c.hop / factor);
        a.load(x, centre);
        if (a.rms() >= gate) {
            a.cmndf();
            evidence_of(a, rate_d, config_.a4_hz, config_.octave_cost, weights, evidence[i]);
        }
        observation(evidence[i], v.m, v.obs);
        v.step(i);
    }

    std::vector<std::uint16_t> path;
    v.decode(frames, path);
    for (std::size_t i = 0; i < frames; ++i) {
        if (path[i] >= v.m.bins) continue;
        const double bin_cents = v.m.cents_of(path[i]);
        const FrameEvidence& ev = evidence[i];
        const Candidate* best = nullptr;
        for (std::size_t k = 0; k < ev.n; ++k) {
            if (std::fabs(double(ev.c[k].cents) - bin_cents) > 1.5 * config_.bin_cents) continue;
            if (!best || ev.c[k].mass > best->mass) best = &ev.c[k];
        }
        pitch::PitchFrame& f = c.frames[i];
        f.voiced = true;
        f.cents = float(best ? best->cents : bin_cents);
        f.confidence = best ? float(std::clamp(1.0 - double(best->aperiodicity), 0.0, 1.0)) : 0.3f;
    }
    out = std::move(c);
    return true;
}

}  // namespace sonora::analyze::vocalglue
