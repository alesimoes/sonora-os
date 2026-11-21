// SPDX-License-Identifier: GPL-3.0-or-later
#include "harmony_render.h"

#include <algorithm>
#include <cmath>

#include "harmony_dsp.h"
#include "note_segmenter.h"
#include "vibrato.h"

namespace sonora::analyze::vocalglue {

namespace {

// What one voice does with one segment.
struct Plan {
    std::size_t seg = 0;
    std::int64_t place = 0;  // where the segment's first frame lands in the voice
    double gain = 1.0;
    bool shifted = false;
    int cents = 0;
    int formant_cents = 0;
    bool warp = false;  // the lead's vibrato is scaled before the shift
    double vibrato = 1.0;
};

double db_gain(double db) { return std::pow(10.0, db / 20.0); }

// Everything random is drawn for every segment, in segment order, whether or
// not the segment uses it, so a change in the key cannot move another note's
// jitter: the seed alone decides the humanise.
std::vector<Plan> plan_voice(const NoteSegmentation& notes, const HarmonySpec& spec, const HarmonyVoice& voice,
                             std::size_t voice_index, std::size_t frames, std::size_t& out_of_scale) {
    Rng rng(std::uint64_t(spec.seed) * 0x9e3779b97f4a7c15ull + 0x1234567ull * (voice_index + 1));
    const double tuning = lead_tuning_semitones(notes);
    const double rate = notes.sample_rate;
    const double level = db_gain(voice.level_db);
    const double follow = db_gain(voice.level_db + kUnisonFollowDb);
    const int formant_cents = static_cast<int>(std::lround(voice.formant_st * 100.0));
    std::vector<Plan> plans;
    plans.reserve(notes.notes.size());
    out_of_scale = 0;
    for (std::size_t i = 0; i < notes.notes.size(); ++i) {
        const VocalNote& n = notes.notes[i];
        const double u_time = rng.uniform();
        const double u_cents = rng.uniform();
        Plan p;
        p.seg = i;
        std::int64_t off = static_cast<std::int64_t>(std::lround(u_time * voice.humanise.timing_ms * rate / 1000.0));
        const std::int64_t lo = -static_cast<std::int64_t>(n.start);
        const std::int64_t hi = static_cast<std::int64_t>(frames) - static_cast<std::int64_t>(n.end);
        off = std::max(lo, std::min(hi, off));
        p.place = static_cast<std::int64_t>(n.start) + off;
        p.gain = follow;
        if (n.voiced) {
            bool in_scale = false;
            const int note = static_cast<int>(std::floor(n.midi - tuning + 0.5));
            const int st = degree_shift_semitones(spec.key, note, voice.degree_offset, in_scale);
            if (!in_scale) {
                ++out_of_scale;
            } else {
                p.gain = level;
                const long c = std::lround(st * 100.0 + u_cents * voice.humanise.cents);
                p.cents = static_cast<int>(std::max(-2400L, std::min(2400L, c)));
                p.formant_cents = formant_cents;
                const double vs = voice.humanise.vibrato_scale;
                VibratoSplit unused;
                p.warp = std::fabs(vs - 1.0) >= kVibratoNeutral && split_vibrato(notes, n, unused);
                p.vibrato = vs;
                p.shifted = p.cents != 0 || p.formant_cents != 0 || p.warp;
            }
        }
        plans.push_back(p);
    }
    return plans;
}

// Adds lead-length audio `src` (already at its source position) into `voice`
// at `place`, with the placement fade and the gain.
void place_segment(const float* src, std::size_t len, std::int64_t place, double gain, std::size_t fade,
                   std::vector<float>& voice) {
    for (std::size_t i = 0; i < len; ++i) {
        const std::int64_t at = place + static_cast<std::int64_t>(i);
        if (at < 0 || at >= static_cast<std::int64_t>(voice.size())) continue;
        voice[static_cast<std::size_t>(at)] += static_cast<float>(double(src[i]) * gain * edge_weight(i, len, fade));
    }
}

bool shift_chunk(const MonoBuffer& lead, const NoteSegmentation& notes, const std::vector<Plan>& plans,
                 const std::vector<std::size_t>& jobs, std::size_t first, std::size_t last,
                 pitch::PitchShifter& shifter, std::size_t fade, std::vector<float>& voice, std::string& error) {
    const VocalNote& n0 = notes.notes[plans[jobs[first]].seg];
    const VocalNote& n1 = notes.notes[plans[jobs[last - 1]].seg];
    const std::size_t a = n0.start > kChunkPad ? static_cast<std::size_t>(n0.start) - kChunkPad : 0;
    const std::size_t b = std::min<std::size_t>(lead.samples.size(), static_cast<std::size_t>(n1.end) + kChunkPad);
    pitch::Planar in(1);
    in[0].assign(lead.samples.begin() + static_cast<std::ptrdiff_t>(a),
                 lead.samples.begin() + static_cast<std::ptrdiff_t>(b));
    std::vector<float> warped;
    for (std::size_t k = first; k < last; ++k) {
        const Plan& p = plans[jobs[k]];
        const VocalNote& n = notes.notes[p.seg];
        if (p.warp && warp_vibrato(lead.samples, notes, n, p.vibrato, warped))
            std::copy(warped.begin(), warped.end(), in[0].begin() + static_cast<std::ptrdiff_t>(n.start - a));
    }
    api::PitchEditSpec spec;
    for (std::size_t k = first; k < last; ++k) {
        const Plan& p = plans[jobs[k]];
        const VocalNote& n = notes.notes[p.seg];
        api::PitchNote pn;
        pn.start = n.start - a;
        pn.end = n.end - a;
        pn.cents = p.cents;
        pn.formant_cents = p.formant_cents;
        spec.notes.push_back(pn);
    }
    pitch::Planar shifted;
    if (!shifter.shift(in, static_cast<std::uint32_t>(lead.sample_rate + 0.5), spec, shifted, error)) {
        error = "harmony: the pitch shifter refused: " + error;
        return false;
    }
    if (shifted.size() != 1 || shifted[0].size() != in[0].size()) {
        error = "harmony: the pitch shifter returned the wrong length";
        return false;
    }
    for (std::size_t k = first; k < last; ++k) {
        const Plan& p = plans[jobs[k]];
        const VocalNote& n = notes.notes[p.seg];
        const std::size_t len = static_cast<std::size_t>(n.end - n.start);
        place_segment(shifted[0].data() + (n.start - a), len, p.place, p.gain, fade, voice);
    }
    return true;
}

}  // namespace

bool OfflineHarmonyRenderer::render(const MonoBuffer& lead, const NoteSegmentation& notes, const HarmonySpec& spec,
                                    pitch::PitchShifter& shifter, RenderProgress& progress, HarmonyRenderResult& out,
                                    std::string& error) {
    out = HarmonyRenderResult{};
    if (!harmony_render_allowed(spec, error) || !segmentation_valid(notes, error)) return false;
    if (lead.samples.empty() || !(lead.sample_rate > 0.0) || notes.sample_rate != lead.sample_rate) {
        error = "harmony: the lead and its segmentation disagree on rate or length";
        return false;
    }
    if (!notes.notes.empty() && notes.notes.back().end > lead.samples.size()) {
        error = "harmony: a segment ends past the lead";
        return false;
    }
    const std::size_t frames = lead.samples.size();
    const std::size_t fade = static_cast<std::size_t>(kPlaceFadeMs * lead.sample_rate / 1000.0);
    const std::size_t nvoices = spec.voices.size();

    std::vector<std::vector<Plan>> all_plans;
    std::size_t total_jobs = 0;
    for (std::size_t v = 0; v < nvoices; ++v) {
        std::size_t oos = 0;
        all_plans.push_back(plan_voice(notes, spec, spec.voices[v], v, frames, oos));
        if (v == 0) out.out_of_scale_notes = oos;
        for (const Plan& p : all_plans.back()) {
            total_jobs += p.shifted ? 1 : 0;
            out.vibrato_notes += p.warp ? 1 : 0;
        }
    }
    std::size_t done = 0;
    const auto report = [&]() { progress.on_progress(total_jobs ? double(done) / double(total_jobs) : 1.0); };

    for (std::size_t v = 0; v < nvoices; ++v) {
        const std::vector<Plan>& plans = all_plans[v];
        std::vector<float> voice(frames, 0.0f);
        std::vector<std::size_t> jobs;
        for (std::size_t i = 0; i < plans.size(); ++i) {
            const Plan& p = plans[i];
            const VocalNote& n = notes.notes[p.seg];
            if (p.shifted) {
                jobs.push_back(i);
            } else {
                place_segment(lead.samples.data() + n.start, static_cast<std::size_t>(n.end - n.start), p.place,
                              p.gain, fade, voice);
            }
        }
        for (std::size_t first = 0; first < jobs.size(); first += kNotesPerShift) {
            if (progress.cancelled()) {
                out = HarmonyRenderResult{};
                out.cancelled = true;
                return true;
            }
            const std::size_t last = std::min(jobs.size(), first + kNotesPerShift);
            if (!shift_chunk(lead, notes, plans, jobs, first, last, shifter, fade, voice, error)) return false;
            done += last - first;
            report();
        }
        highpass4(voice, lead.sample_rate, spec.voices[v].low_cut_hz);
        for (float& s : voice)
            if (!std::isfinite(s)) s = 0.0f;
        MonoBuffer b;
        b.sample_rate = lead.sample_rate;
        b.samples = std::move(voice);
        out.voices.push_back(std::move(b));
    }
    progress.on_progress(1.0);
    return true;
}

}  // namespace sonora::analyze::vocalglue
