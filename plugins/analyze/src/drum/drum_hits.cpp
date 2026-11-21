// SPDX-License-Identifier: GPL-3.0-or-later
#include "drum_hits.h"

#include <algorithm>
#include <cmath>

#include "drum_dsp.h"
#include "drum_flux.h"

namespace sonora::analyze::drum {
namespace {

constexpr std::size_t kRefractory = 1920;  // 40 ms

double rms(const std::vector<float>& x, std::size_t a, std::size_t b) {
    b = std::min(b, x.size());
    if (a >= b) return 0.0;
    double s = 0.0;
    for (std::size_t i = a; i < b; ++i) s += double(x[i]) * double(x[i]);
    return std::sqrt(s / double(b - a));
}

// The sample where the hit leaves the background: the first of the high-passed
// copy reaching 40 % of that copy's peak over the 25 ms before to 40 ms after
// the flux frame. The flux frame only says roughly where (its window is 21 ms); averaging hits needs them
// lined up to a sample or two. The copy is causal, so there is no pre-ringing
// to start the hit early, and the 250 Hz corner keeps a sustained bass line
// under the threshold.
std::size_t refine_onset(const std::vector<float>& hp, std::size_t approx) {
    const std::size_t a = approx > 1200 ? approx - 1200 : 0, b = std::min(hp.size(), approx + 1920);
    double pk = 0.0, bg = 0.0;
    for (std::size_t i = a; i < b; ++i) pk = std::max(pk, double(std::fabs(hp[i])));
    // The hats and crash tail of a mix sit at a third of a kick's click: the
    // threshold also clears the loudest sample of the 25 ms before the search.
    for (std::size_t i = a > 1200 ? a - 1200 : 0; i < a; ++i) bg = std::max(bg, double(std::fabs(hp[i])));
    const double thr = std::max(0.4 * pk, std::min(1.5 * bg, 0.8 * pk));
    for (std::size_t i = a; i < b; ++i)
        if (std::fabs(hp[i]) >= thr) return i;
    return approx;
}

struct Raised {
    double lo = 0.0, mid = 0.0, hi = 0.0;  // power the hit adds over what was sounding, per band
    double total_hit = 0.0;                 // power of the hit's own segment over the three bands
};

// Band power of the hit with the power of the 4096 samples before it taken
// off: a sustained bass line (or a ringing hat) is in both and cancels, so a
// hat over a bass note reads as the hat it is.
Raised raised_bands(const std::vector<float>& x, std::size_t o) {
    // 30 ms of flat window, 1.6 cycles of a 55 Hz note: a sustained sine puts
    // within a dB or so of the same power in the hit's window and the one
    // before it, whatever its phase (10 ms swung it by a factor of three).
    constexpr std::size_t kLen = 4096, kFft = 8192;
    const auto p = hit_power_spectrum(x, o, kLen, 30.0, kFft, kRate, 3.0);
    const auto before = hit_power_spectrum(x, o > kLen ? o - kLen : 0, kLen, 30.0, kFft, kRate, 3.0);
    // 4-16 kHz for the top band: a stationary bass line leaks into 150-600 Hz
    // through the abrupt start of the window by as much as a closed hat adds
    // there, but nowhere near 4 kHz.
    const double edges[4] = {30.0, 150.0, 1000.0, 16000.0};
    double r[3];
    Raised out;
    for (int k = 0; k < 3; ++k) {
        const double lo_hz = k == 2 ? 4000.0 : edges[k], hi_hz = edges[k + 1];
        const double h = band_power(p, kFft, kRate, lo_hz, hi_hz), b = band_power(before, kFft, kRate, lo_hz, hi_hz);
        // A band counts as raised only when it at least doubled: a sustained
        // sine seen through two window positions differs by a dB or so, and
        // that must not read as a hit.
        r[k] = h > 2.0 * b ? h - b : 0.0;
        out.total_hit += h;
    }
    out.lo = r[0];
    out.mid = r[1];
    out.hi = r[2];
    return out;
}

// How much of the hit is still sounding 150-200 ms on, once what was sounding
// before it is taken off both: a bass note holds (about 0 dB), a kick does not.
double sustain_db(const std::vector<float>& x, std::size_t o) {
    const double pre = rms(x, o > 2400 ? o - 2400 : 0, o);
    const double early = rms(x, o, o + 2400), late = rms(x, o + 7200, o + 9600);
    const double e = std::max(early * early - pre * pre, 1e-12), l = std::max(late * late - pre * pre, 1e-12);
    return 10.0 * std::log10(l / e);
}

// Share of the first 25 ms (above 250 Hz) that lies above 4 kHz. A hat or a
// cymbal is nearly all there (0.9 on the synthetic hat); a snare's body and
// partials hold most of its energy lower, a kick's click is a small part of a
// body that the 250 Hz corner leaves mostly intact. Read on high-passed copies
// so a bass line, which spoils every band-power comparison below 1 kHz, is
// not in it.
double top_share(const std::vector<float>& hp, const std::vector<float>& top, std::size_t o) {
    const double all = rms(hp, o, o + 1200), hi = rms(top, o, o + 1200);
    return all > 1e-9 ? hi / all : 0.0;
}

// Hat or crash: how much of the top end is still there 50-75 ms on against
// the first 25 ms, with what was sounding in the 25 ms before taken off (the
// tail of an earlier crash is under every later hat). A closed hat is 30 dB
// down by then, a crash is within a few.
double top_sustain_db(const std::vector<float>& top, std::size_t o) {
    const double pre = rms(top, o > 1200 ? o - 1200 : 0, o);
    // The onset can sit up to 25 ms before the hat's own start (it is the first
    // sample over a threshold in a noisy mix), so the loudest 25 ms of the first
    // 50 ms is "the hit", and the decay is read 50 ms after that.
    std::size_t at = o;
    double early = 0.0;
    for (std::size_t k = o; k <= o + 1200; k += 400) {
        const double r = rms(top, k, k + 1200);
        if (r > early) early = r, at = k;
    }
    const double late = rms(top, at + 2400, at + 3600);
    const double e = std::max(early * early - pre * pre, 1e-12), l = std::max(late * late - pre * pre, 1e-12);
    return 10.0 * std::log10(l / e);
}

// The loudest 25 ms of the first 50 ms is at least 1.6 times the power of the
// 25 ms before: a hat or a crash starts, an old crash's tail does not.
bool top_rises(const std::vector<float>& top, std::size_t o) {
    const double pre = rms(top, o > 1200 ? o - 1200 : 0, o);
    double early = 0.0;
    for (std::size_t k = o; k <= o + 1200; k += 400) early = std::max(early, rms(top, k, k + 1200));
    return early * early >= 1.6 * pre * pre;
}

struct Filtered {
    std::vector<float> hp;   // 250 Hz high-pass, causal
    std::vector<float> top;  // 4 kHz high-pass, causal
};

// `next`: the sample of the following onset (or the end). A hat with a hit 50 ms
// behind it would read as a crash from that hit's top end, so a decay that
// cannot be read before the next onset is taken as the closed hat's.
OnsetKind classify(const std::vector<float>& x, const Filtered& f, std::size_t o, std::size_t next) {
    const Raised r = raised_bands(x, o);
    // A segment that added nothing over what was already sounding (a note
    // change that stays in its band, a ripple of the tail) is not a drum hit.
    if (r.lo + r.mid + r.hi <= 0.0) return OnsetKind::Other;
    const double floor_p = 1e-9 * r.total_hit;
    const double lo = db10(std::max(r.lo, floor_p)), mid = db10(std::max(r.mid, floor_p)), hi = db10(std::max(r.hi, floor_p));
    // A hat or a cymbal: nearly all its energy above 4 kHz, and nothing the
    // snare's body or partials would put in 150-1000 Hz (a snare with its wires
    // turned up is as bright as a hat, and has that body under it).
    if (top_share(f.hp, f.top, o) >= 0.7 && hi > mid + 15.0 && hi > lo + 10.0) {
        // The top end must have risen over what was already there; a flat
        // wash (a cymbal's tail) is not a hit.
        if (!top_rises(f.top, o)) return OnsetKind::Other;
        return next >= o + 4800 && top_sustain_db(f.top, o) > -10.0 ? OnsetKind::Crash : OnsetKind::Hat;
    }
    if (lo > mid + 4.0 && lo > hi + 4.0) return sustain_db(x, o) > -4.0 ? OnsetKind::Bass : OnsetKind::Kick;
    if (mid > lo || hi > lo) return OnsetKind::Snare;
    return OnsetKind::Other;
}

float peak_db_of(const std::vector<float>& x, std::size_t o) {
    double pk = 0.0;
    for (std::size_t i = o; i < std::min(x.size(), o + 1440); ++i) pk = std::max(pk, double(std::fabs(x[i])));
    return static_cast<float>(20.0 * std::log10(std::max(pk, 1e-9)));
}

bool is_class(OnsetKind k, InstrumentClass c) {
    return k == (c == InstrumentClass::Snare ? OnsetKind::Snare : OnsetKind::Kick);
}

struct Candidate {
    std::size_t index;  // into the onsets
    std::string reason;
    double gap = 0.0;   // samples to the next onset that is not a hat, capped at the window
};

}  // namespace

std::vector<Onset> detect_onsets(const std::vector<float>& x) {
    std::vector<Onset> out;
    const std::vector<std::size_t> at = flux_onsets(x);
    const std::vector<float> hp = causal_highpass(x, 250.0, kRate);
    for (const std::size_t approx : at) {
        Onset on;
        on.sample = refine_onset(hp, approx);
        if (!out.empty() && on.sample < out.back().sample + kRefractory) continue;
        on.peak_db = peak_db_of(x, on.sample);
        out.push_back(on);
    }
    const Filtered f{hp, causal_highpass(x, 4000.0, kRate)};
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i].kind = classify(x, f, out[i].sample, i + 1 < out.size() ? out[i + 1].sample : x.size());
    // A "kick" 75 ms behind a kick is the first one's tail seen through the
    // window (a hat on its heels reads that way), not a second hit: a kick
    // drum is not struck twice in 75 ms.
    for (std::size_t i = 1; i < out.size(); ++i)
        if (out[i].kind == OnsetKind::Kick && out[i - 1].kind == OnsetKind::Kick && out[i].sample < out[i - 1].sample + 3600)
            out[i].kind = OnsetKind::Other;
    return out;
}

bool looks_like_mix(const std::vector<float>& x, InstrumentClass cls) {
    const auto onsets = detect_onsets(x);
    if (onsets.empty()) return false;
    std::size_t foreign = 0;
    for (const Onset& o : onsets) foreign += is_class(o.kind, cls) ? 0 : 1;
    return foreign * 10 >= onsets.size() * 3;
}

bool ClassHitExtractor::extract(const float* mono, std::size_t frames, double region_start_s, InstrumentClass cls,
                                HitMap& out, std::string& error) {
    if (!mono || frames == 0 || cls == InstrumentClass::Guitar) {
        error = "hits: no drum region to analyse";
        return false;
    }
    const std::vector<float> x(mono, mono + frames);
    const auto onsets = detect_onsets(x);
    const std::size_t window = static_cast<std::size_t>(hit_window_ms(cls) * 1e-3 * kRate);

    std::size_t own = 0, other = 0;
    for (const Onset& o : onsets) {
        if (is_class(o.kind, cls)) ++own;
        else if (o.kind == OnsetKind::Kick || o.kind == OnsetKind::Snare) ++other;
    }
    if (!mix_ && other > own) {
        error = std::string("hits: class mismatch: most hits sound like a ") +
                (cls == InstrumentClass::Kick ? "snare" : "kick") + ", not a " + instrument_class_name(cls);
        return false;
    }

    std::vector<Candidate> cands;
    for (std::size_t i = 0; i < onsets.size(); ++i) {
        const OnsetKind k = onsets[i].kind;
        const bool mine = is_class(k, cls);
        const bool accepted = mine || (!mix_ && (k == OnsetKind::Other || k == OnsetKind::Bass));
        if (!accepted && (mix_ || (k != OnsetKind::Kick && k != OnsetKind::Snare))) continue;
        Candidate c{i, "", 0.0};
        const std::size_t o = onsets[i].sample;
        if (!accepted) {
            c.reason = std::string("looks like a ") + (cls == InstrumentClass::Kick ? "snare" : "kick");
        } else if (o + window / 2 > x.size()) {
            c.reason = "cut by the end of the region";
        } else {
            c.gap = double(window);
            for (std::size_t j = 0; j < onsets.size(); ++j) {
                // Hats do not spoil a window (a hat is on every beat), and an onset the
                // classifier found nothing drum-like in is a ripple, not a hit.
                if (j == i || onsets[j].kind == OnsetKind::Hat || onsets[j].kind == OnsetKind::Other) continue;
                const std::size_t p = onsets[j].sample;
                if (p > o && p < o + window) {
                    c.reason = onsets[j].kind == OnsetKind::Crash ? "cymbal crash in the window"
                                                                   : "another onset in the window";
                    break;
                }
                if (p < o && o - p < 2880) c.reason = "another onset in the window";
                if (p < o && o - p < 24000 && onsets[j].kind == OnsetKind::Crash) c.reason = "cymbal crash in the window";
            }
            if (c.reason.empty())
                for (std::size_t j = i + 1; j < onsets.size(); ++j)
                    if (onsets[j].kind != OnsetKind::Hat && onsets[j].kind != OnsetKind::Other) {
                        c.gap = std::min(double(window), double(onsets[j].sample - o));
                        break;
                    }
        }
        cands.push_back(std::move(c));
    }

    std::vector<std::size_t> clean;
    for (std::size_t c = 0; c < cands.size(); ++c)
        if (cands[c].reason.empty()) clean.push_back(c);
    // Cleanest first, ties (every hit with a full window to itself) in time
    // order. Not by loudness: the same performance before and after a chain
    // must keep the same hits, or a matched pair is compared on different notes.
    std::stable_sort(clean.begin(), clean.end(),
                     [&](std::size_t a, std::size_t b) { return cands[a].gap > cands[b].gap; });
    const std::size_t keep = static_cast<std::size_t>(std::max(wanted_, 1));
    for (std::size_t r = keep; r < clean.size(); ++r)
        cands[clean[r]].reason = "not among the " + std::to_string(keep) + " cleanest";

    out = HitMap{};
    out.cls = cls;
    out.window_ms = hit_window_ms(cls);
    for (const Candidate& c : cands) {
        Hit h;
        h.onset_s = static_cast<float>(region_start_s + double(onsets[c.index].sample) / kRate);
        h.peak_db = onsets[c.index].peak_db;
        h.used = c.reason.empty();
        h.reason = c.reason;
        out.hits.push_back(std::move(h));
    }
    return true;
}

std::vector<std::size_t> used_onset_samples(const HitMap& m, double region_start_s) {
    std::vector<std::size_t> out;
    for (const Hit& h : m.hits)
        if (h.used) out.push_back(static_cast<std::size_t>(std::llround((double(h.onset_s) - region_start_s) * kRate)));
    return out;
}

}  // namespace sonora::analyze::drum
