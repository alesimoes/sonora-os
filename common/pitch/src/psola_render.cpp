// SPDX-License-Identifier: GPL-3.0-or-later
//
// The editor's render (ADR-0360 section 4): pitch-synchronous overlap-add
// (Moulines and Charpentier, Speech Communication 9, 1990), offline, one pass
// over the region. The grains are cut from the linear-prediction residual and
// the overlap-added residual is filtered back (psola_lpc.h says why): the
// marks, the windows and the placement are TD-PSOLA's.
//
// How the invariants are kept:
//   - A synthesis mark that sits on its own analysis mark with ratio and
//     formant 1 is "plain": its grain is the input. Between two plain marks
//     the output is the input, copied. So identity is not a property of the
//     overlap-add; nothing is computed there.
//   - Where the pitch curve leaves 1 the synthesis marks drift off the
//     analysis marks: the synthesis phase advances by ratio x the source
//     phase. Where the curve is 1 again the marks must sit on analysis marks
//     again, so the drift over the stretch has to be a whole number of
//     cycles. The remainder (half a cycle at most) is spread over the stretch
//     as a small pitch offset, tapered to nothing at both ends: the join is a
//     glide inside one signal, never a crossfade of two. A stretch that runs
//     into the end of the voiced run needs no such landing and gets none: its
//     pitch is exact, and its last grain fades into the unvoiced input.
//   - No changed grain reaches past a plain mark or out of the frames whose
//     curves differ from 1, so the samples outside an edit are the input's.
//   - A grain is the two source periods around its analysis mark under Hann
//     halves. Raising the pitch packs the pulses closer and the power rises
//     with the ratio; a stretched envelope (formant up) passes more of each
//     pulse. 1 / sqrt(formant x ratio) on each grain keeps the power.
//   - Inside an edited stretch the output is the filtered residual; beside a
//     plain mark it fades to the input with the plain mark's own share of the
//     overlap, so the filter's memory of the edit never meets the copy as a
//     step.
//   - Unvoiced marks are always plain; gain is a per-sample ramp applied last.
#include <algorithm>
#include <cmath>
#include <utility>

#include "psola_grain.h"
#include "psola_layout.h"
#include "psola_lpc.h"
#include "sonora/pitch/contour_shifter.h"

namespace sonora::pitch {

namespace {

using psola::Curve;
using psola::Grain;
using psola::Layout;
using psola::Marks;
using psola::LpcConfig;
using psola::Predictor;
using psola::SincReader;
using psola::Zones;

// No sample of a render is this large: the input is within +-1 or near it.
constexpr double kRunaway = 64.0;

// What is left of the input in the stretches a changed grain touches: beside
// a plain mark the input fades as the neighbour's window rises, so the two
// always sum to one signal's worth; between two changed grains nothing.
struct PlainShare {
    std::vector<std::pair<std::size_t, std::size_t>> ranges;
    std::vector<float> weight;  // indexed by sample; meaningful inside ranges

    PlainShare(const std::vector<Grain>& grains, std::size_t length) : weight(length, 1.0f) {
        for (std::size_t i = 0; i + 1 < grains.size(); ++i) {
            const Grain& a = grains[i];
            const Grain& b = grains[i + 1];
            if (a.plain && b.plain) continue;
            const std::size_t t0 = std::min(length, std::size_t(std::ceil(a.centre)));
            const std::size_t t1 = std::min(length, std::size_t(std::ceil(b.centre)));
            for (std::size_t t = t0; t < t1; ++t) {
                double w = 0.0;
                if (a.plain) w = 1.0 - b.window(double(t));
                if (b.plain) w = 1.0 - a.window(double(t));
                weight[t] = float(w);
            }
            if (t1 > t0) ranges.emplace_back(t0, t1);
        }
    }
};

// The envelope models of one channel, one a mark, made when first needed.
class Models {
public:
    Models(const std::vector<float>& x, const Marks& marks, const RenderCurves& curves, uint32_t rate)
        : x_(x), m_(marks), formant_(curves.formant_ratio, curves.hop), rate_(double(rate)),
          analysis_(marks.at.size()), synthesis_(marks.at.size()), made_(marks.at.size(), 0) {}

    // The mark whose model covers `sample`: the nearest. `hint` walks along.
    std::size_t mark_at(double sample, std::size_t& hint) const {
        while (hint + 1 < m_.at.size() && m_.at[hint + 1] - sample <= sample - m_.at[hint]) ++hint;
        return hint;
    }
    const Predictor& analysis(std::size_t k) { return make(k), analysis_[k]; }
    const Predictor& synthesis(std::size_t k) { return make(k), synthesis_[k]; }

private:
    void make(std::size_t k) {
        if (made_[k]) return;
        made_[k] = 1;
        const double period = m_.voiced[k] ? std::max(m_.left_width(k), m_.right_width(k)) : 0.005 * rate_;
        const double half = std::min(std::max(config_.window_periods * period, config_.window_min_seconds * rate_),
                                     config_.window_max_seconds * rate_);
        analysis_[k] = psola::analyse(x_, m_.at[k], half, config_.bandwidth_per_f0 / period, config_.order);
        const double formant = m_.voiced[k] ? formant_.at(m_.at[k]) : 1.0;
        synthesis_[k] = formant == 1.0 ? analysis_[k] : psola::warp(analysis_[k], formant, config_.order);
    }

    const std::vector<float>& x_;
    const Marks& m_;
    Curve formant_;
    double rate_;
    LpcConfig config_;
    std::vector<Predictor> analysis_, synthesis_;
    std::vector<uint8_t> made_;
};

// A stretch of samples and its values: `data[i]` is sample `first + i`.
struct Span {
    long first = 0;
    std::vector<float> data;

    float at(long sample) const {
        const long i = sample - first;
        return i >= 0 && i < long(data.size()) ? data[std::size_t(i)] : 0.0f;
    }
};

// One grain of `source` added into `acc`, read at the input's speed with one
// fractional delay for the whole grain.
void add_grain(const Grain& g, const SincReader& reader, const Span& source, Span& acc) {
    const long t0 = std::max(acc.first, long(std::ceil(g.centre - g.left)));
    const long t1 = std::min(acc.first + long(acc.data.size()) - 1, long(std::floor(g.centre + g.right)));
    const double shift = g.source - g.centre;
    const double whole = std::floor(shift);
    const double fraction = shift - whole;
    float taps[SincReader::kTaps];
    if (fraction != 0.0) reader.taps(fraction, taps);
    for (long t = t0; t <= t1; ++t) {
        const long base = t + long(whole);
        double v = 0.0;
        if (fraction == 0.0) {
            v = double(source.at(base));
        } else {
            for (int i = 0; i < SincReader::kTaps; ++i) {
                v += double(taps[i]) * double(source.at(base - SincReader::kZeros + 1 + i));
            }
        }
        acc.data[std::size_t(t - acc.first)] += float(g.amp * g.window(double(t)) * v);
    }
}

// The samples [from, to) of one channel, between two plain marks: residual,
// overlap-add, filter back, and the fade to the input beside the plain marks.
void render_stretch(std::size_t from, std::size_t to, const std::vector<float>& x, const std::vector<Grain>& grains,
                    std::size_t& next_grain, const PlainShare& share, const Marks& marks, Models& models,
                    const SincReader& reader, std::vector<float>& out) {
    // A grain reads within a period of its place, and the reader 12 samples more.
    const long margin = long(std::ceil(marks.max_period)) + SincReader::kZeros + 2;
    Span residual;
    residual.first = std::max(0L, long(from) - margin);
    residual.data.resize(std::size_t(std::min(long(x.size()), long(to) + margin) - residual.first));
    std::size_t hint = 0;
    for (std::size_t i = 0; i < residual.data.size(); ++i) {
        const long t = residual.first + long(i);
        const Predictor& p = models.analysis(models.mark_at(double(t), hint));
        double r = double(x[std::size_t(t)]);
        for (int k = 0; k < psola::kLpcOrder && t - 1 - k >= 0; ++k) r += p.a[k] * double(x[std::size_t(t - 1 - k)]);
        residual.data[i] = float(r);
    }

    Span acc;
    acc.first = long(from);
    acc.data.assign(to - from, 0.0f);
    while (next_grain < grains.size() && grains[next_grain].centre < double(from)) ++next_grain;
    for (; next_grain < grains.size() && grains[next_grain].centre < double(to); ++next_grain) {
        if (!grains[next_grain].plain) add_grain(grains[next_grain], reader, residual, acc);
    }

    // The filter runs on from the input before the stretch: with the
    // residual untouched it would go on making the input.
    std::vector<double> y(psola::kLpcOrder + (to - from), 0.0);
    for (int k = 0; k < psola::kLpcOrder; ++k) {
        const long t = long(from) - psola::kLpcOrder + k;
        y[std::size_t(k)] = t >= 0 ? double(x[std::size_t(t)]) : 0.0;
    }
    hint = 0;
    for (std::size_t t = from; t < to; ++t) {
        const Predictor& p = models.synthesis(models.mark_at(double(t), hint));
        const double kept = double(share.weight[t]);
        const std::size_t i = psola::kLpcOrder + (t - from);
        double v = p.gain * (kept * double(residual.at(long(t))) + double(acc.data[t - from]));
        for (int k = 0; k < psola::kLpcOrder; ++k) v -= p.a[k] * y[i - 1 - std::size_t(k)];
        // Each model is stable; a run of changing ones is not proven to be.
        // Should it ever run away, the input takes the filter's memory back.
        if (!(std::fabs(v) < kRunaway)) v = double(x[t]);
        y[i] = v;
        out[t] = float(kept * double(x[t]) + (1.0 - kept) * v);
    }
}

void apply_gain(const RenderCurves& curves, Planar& out) {
    const std::size_t hop = curves.hop;
    const std::size_t frames = out[0].size();
    for (std::size_t i = 0; i < frames; ++i) {
        const std::size_t f = i / hop;
        const float a = curves.gain[f];
        const float b = f + 1 < curves.gain.size() ? curves.gain[f + 1] : a;
        const float g = a + (b - a) * (float(i % hop) / float(hop));
        // Multiplying by exactly 1 is skipped so unit curves stay bit-exact.
        if (g == 1.0f) continue;
        for (std::vector<float>& ch : out) ch[i] *= g;
    }
}

}  // namespace

bool PsolaContourShifter::render(const Planar& input, uint32_t rate, const PitchMarks& marks,
                                 const RenderCurves& curves, Planar& output, std::string& why) {
    if (input.empty() || input[0].empty()) {
        why = "tune: no audio to render";
        return false;
    }
    const std::size_t length = input[0].size();
    for (const std::vector<float>& ch : input) {
        if (ch.size() != length) {
            why = "tune: the channels differ in length";
            return false;
        }
    }
    if (rate == 0) {
        why = "tune: the audio has no sample rate";
        return false;
    }
    for (const std::vector<float>& ch : input) {
        for (const float v : ch) {
            // One such sample would spread through the filter's memory.
            if (!std::isfinite(v)) {
                why = "tune: the audio holds a value that is not a number";
                return false;
            }
        }
    }
    if (!validate_pitch_marks(marks, why) || !validate_render_curves(curves, length, why)) {
        return false;
    }

    Planar out = input;
    const Zones zones(curves, length);
    if (!zones.spans.empty()) {
        const Marks render = psola::render_marks(input, marks, rate);
        const std::vector<Grain> grains = Layout(render, curves, zones).lay();
        const PlainShare share(grains, length);
        const SincReader reader;
        for (std::size_t c = 0; c < input.size(); ++c) {
            Models models(input[c], render, curves, rate);
            std::size_t next_grain = 0;
            for (std::size_t i = 0; i < share.ranges.size();) {
                // Ranges that touch are one stretch between plain marks.
                std::size_t j = i;
                while (j + 1 < share.ranges.size() && share.ranges[j + 1].first == share.ranges[j].second) ++j;
                render_stretch(share.ranges[i].first, share.ranges[j].second, input[c], grains, next_grain, share,
                               render, models, reader, out[c]);
                i = j + 1;
            }
        }
    }
    apply_gain(curves, out);
    output = std::move(out);
    return true;
}

}  // namespace sonora::pitch
