// SPDX-License-Identifier: GPL-3.0-or-later
//
// Vocal Glue seams (ADR-0312 §4, ADR-0313 §4). Everything here runs in
// `sonora-analyze vocalglue`, a separate offline process: it allocates,
// reads files and may take seconds. Nothing is reachable from `process`.
//
// - BedRenderer: the vocal track and the sum of every other track over the
//   analysed region, rendered offline from the session files (no RT tap).
// - VocalSeatSearcher: measures, then searches the allowed natives' values
//   (CMA-ES, deterministic seed) toward the Seat tolerances.
// - NoteSegmenter: the lead's notes and unvoiced segments (pYIN in PR-B).
// - HarmonyRenderer: one mono buffer per voice from the lead itself, through
//   the injected pitch::PitchShifter (Rubber Band, formants preserved). It
//   never writes the lead.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/analyze/harmony_spec.h"
#include "sonora/analyze/tone_search.h"
#include "sonora/analyze/vocal_glue_proposal.h"
#include "sonora/analyze/vocal_seat_features.h"
#include "sonora/pitch/shifter.h"

namespace sonora::analyze {

// Seat search budget (ADR-0312 §4): at most 300 evaluations, 40 under
// SONORA_DSP_QUICK; fixed seed so a report is reproducible.
constexpr int kSeatSearchBudget = 300;
constexpr int kSeatSearchBudgetQuick = 40;
constexpr std::uint64_t kSeatSearchSeed = 0x5eed0312u;

struct SeatRegion {
    double start_s = 0.0;
    double end_s = 0.0;
};

struct BedRenderRequest {
    std::string session_path;
    std::string track_id;  // the vocal
    SeatRegion region;
};

class BedRenderer {
public:
    virtual ~BedRenderer() = default;
    // `vocal` and `bed` have the region's length and the same rate, aligned
    // sample for sample (latency compensated like a bounce).
    virtual bool render(const BedRenderRequest& request, MonoBuffer& vocal, MonoBuffer& bed, std::string& error) = 0;
};

struct SeatSearchRequest {
    MonoBuffer vocal;
    MonoBuffer bed;
    const MonoBuffer* reference = nullptr;  // optional vocal-in-a-mix region
    VocalSeatTolerances tolerances;
    std::vector<std::string> bed_track_ids;  // candidates for bed cuts, busiest first
    int budget = kSeatSearchBudget;
    std::uint64_t rng_seed = kSeatSearchSeed;
};

struct SeatSearchResult {
    VocalSeatFeatures before;  // the session as it is
    VocalSeatFeatures after;   // with the proposal applied
    VocalGlueProposal proposal;  // chain.residuals filled from `after`
    int evaluations = 0;
    bool stopped_at_budget = false;
    bool cancelled = false;
};

class VocalSeatSearcher {
public:
    virtual ~VocalSeatSearcher() = default;
    // false only on a failure; a search that ends red is a success with
    // honest residuals (ADR-0309 §2 convention).
    virtual bool search(const SeatSearchRequest& request, SearchProgress& progress, SeatSearchResult& out,
                        std::string& error) = 0;
};

class NoteSegmenter {
public:
    virtual ~NoteSegmenter() = default;
    virtual bool segment(const MonoBuffer& vocal, NoteSegmentation& out, std::string& error) = 0;
};

// Polled between notes; true stops the render with no output.
class RenderProgress {
public:
    virtual ~RenderProgress() = default;
    virtual void on_progress(double fraction) = 0;
    virtual bool cancelled() const = 0;
};

struct HarmonyRenderResult {
    std::vector<MonoBuffer> voices;  // one per spec voice, the lead's length
    std::size_t out_of_scale_notes = 0;  // followed in unison, -6 dB
    std::size_t vibrato_notes = 0;       // notes (all voices) whose vibrato was scaled
    bool cancelled = false;
};

class HarmonyRenderer {
public:
    virtual ~HarmonyRenderer() = default;
    // Refuses a spec harmony_render_allowed refuses. `lead` is read only.
    virtual bool render(const MonoBuffer& lead, const NoteSegmentation& notes, const HarmonySpec& spec,
                        pitch::PitchShifter& shifter, RenderProgress& progress, HarmonyRenderResult& out,
                        std::string& error) = 0;
};

}  // namespace sonora::analyze
