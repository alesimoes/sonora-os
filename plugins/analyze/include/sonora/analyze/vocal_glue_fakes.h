// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fakes for the Vocal Glue seams (ADR-0312 §4, ADR-0313 §4), so the command,
// the window's view model and PR-B's own tests run without a session, the
// native processors or pYIN:
// - FakeBedRenderer: a fixed vocal and bed it was given.
// - FakeSeatSearcher: measures only vocal_to_bed_lu (RMS ratio in dB) and
//   crest_db, proposes the seed chain unchanged, one evaluation.
// - FakeNoteSegmenter: the segments it was given.
// - FakeHarmonyRenderer: per voice, one PitchEditSpec from the segmentation
//   (degree shift in cents, voice level, -6 dB on unvoiced or out-of-scale
//   segments) through the injected shifter; mono, the lead's length.
// Offline only; allocates.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "sonora/analyze/vocal_glue.h"

namespace sonora::analyze {

class FakeBedRenderer final : public BedRenderer {
public:
    FakeBedRenderer(MonoBuffer vocal, MonoBuffer bed) : vocal_(std::move(vocal)), bed_(std::move(bed)) {}

    bool render(const BedRenderRequest& request, MonoBuffer& vocal, MonoBuffer& bed, std::string& error) override {
        ++renders;
        if (request.track_id.empty() || !(request.region.end_s > request.region.start_s)) {
            error = "fake bed renderer: no track or empty region";
            return false;
        }
        vocal = vocal_;
        bed = bed_;
        return true;
    }

    int renders = 0;

private:
    MonoBuffer vocal_, bed_;
};

namespace vg_fake_detail {

inline double rms(const MonoBuffer& b) {
    double s = 0.0;
    for (float x : b.samples) s += double(x) * double(x);
    return b.samples.empty() ? 0.0 : std::sqrt(s / double(b.samples.size()));
}

inline double peak(const MonoBuffer& b) {
    double p = 0.0;
    for (float x : b.samples) p = std::max(p, std::fabs(double(x)));
    return p;
}

}  // namespace vg_fake_detail

class FakeSeatSearcher final : public VocalSeatSearcher {
public:
    explicit FakeSeatSearcher(ChainProposal seed = {}) : seed_(std::move(seed)) {}

    bool search(const SeatSearchRequest& request, SearchProgress& progress, SeatSearchResult& out,
                std::string& error) override {
        using namespace vg_fake_detail;
        if (request.vocal.samples.empty() || request.bed.samples.empty()) {
            error = "fake seat searcher: empty vocal or bed";
            return false;
        }
        SeatSearchResult r;
        r.proposal.chain = seed_;
        if (progress.cancelled()) {
            r.cancelled = true;
            out = std::move(r);
            return true;
        }
        const double v = rms(request.vocal), b = rms(request.bed);
        if (v > 0.0 && b > 0.0) r.before.vocal_to_bed_lu = {20.0 * std::log10(v / b), true};
        if (v > 0.0) r.before.crest_db = {20.0 * std::log10(peak(request.vocal) / v), true};
        r.after = r.before;
        r.proposal.chain.residuals = seat_residuals(r.after, request.tolerances);
        r.evaluations = 1;
        r.stopped_at_budget = request.budget <= 1;
        progress.on_evaluation(1, request.budget, 0.0, r.proposal.chain.residuals);
        out = std::move(r);
        return true;
    }

private:
    ChainProposal seed_;
};

class FakeNoteSegmenter final : public NoteSegmenter {
public:
    explicit FakeNoteSegmenter(NoteSegmentation s) : s_(std::move(s)) {}

    bool segment(const MonoBuffer&, NoteSegmentation& out, std::string& error) override {
        if (!segmentation_valid(s_, error)) return false;
        out = s_;
        return true;
    }

private:
    NoteSegmentation s_;
};

class FakeRenderProgress final : public RenderProgress {
public:
    void on_progress(double fraction) override {
        last = fraction;
        ++calls;
    }
    bool cancelled() const override { return cancel_now; }

    int calls = 0;
    double last = 0.0;
    bool cancel_now = false;
};

class FakeHarmonyRenderer final : public HarmonyRenderer {
public:
    bool render(const MonoBuffer& lead, const NoteSegmentation& notes, const HarmonySpec& spec,
                pitch::PitchShifter& shifter, RenderProgress& progress, HarmonyRenderResult& out,
                std::string& error) override {
        if (!harmony_render_allowed(spec, error) || !segmentation_valid(notes, error)) return false;
        if (lead.samples.empty() || notes.notes.empty() || notes.notes.size() > api::kMaxPitchNotes ||
            notes.notes.back().end > lead.samples.size()) {
            error = "fake harmony renderer: empty lead, or notes past it (at most 64)";
            return false;
        }
        HarmonyRenderResult r;
        const pitch::Planar in{lead.samples};
        for (std::size_t vi = 0; vi < spec.voices.size(); ++vi) {
            if (progress.cancelled()) {
                out = HarmonyRenderResult{};
                out.cancelled = true;
                return true;
            }
            const HarmonyVoice& v = spec.voices[vi];
            api::PitchEditSpec ps;
            for (const VocalNote& n : notes.notes) {
                bool in_scale = false;
                const int semis = n.voiced ? degree_shift_semitones(spec.key, int(std::lround(n.midi)),
                                                                    v.degree_offset, in_scale)
                                           : 0;
                const bool follow = !n.voiced || !in_scale;
                if (vi == 0 && n.voiced && !in_scale) ++r.out_of_scale_notes;
                api::PitchNote pn;
                pn.start = n.start;
                pn.end = n.end;
                pn.cents = semis * 100;
                pn.formant_cents = int(std::lround(v.formant_st * 100.0));
                pn.gain_db = std::max(api::kPitchGainDbMin, v.level_db - (follow ? 6.0 : 0.0));
                ps.notes.push_back(pn);
            }
            pitch::Planar shifted;
            if (!shifter.shift(in, std::uint32_t(lead.sample_rate), ps, shifted, error)) return false;
            r.voices.push_back(MonoBuffer{std::move(shifted[0]), lead.sample_rate});
            progress.on_progress(double(vi + 1) / double(spec.voices.size()));
        }
        out = std::move(r);
        return true;
    }
};

}  // namespace sonora::analyze
