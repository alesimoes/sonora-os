// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sync Tracks report (ADR-0353 Decision 3): what `sonora-analyze
// sync-tracks` measured and proposes, for the window's preview and for the
// planner that turns it into one undo step. The schema is the contract, so
// the writer and the strict reader are here, as beat_detector.h does it.
//
// Positions and offsets are session frames, written as integers so they
// round-trip exactly. An offset is the shift to apply: positive moves the
// audio later.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "sonora/analyze/sync_tracks_phase2.h"

namespace sonora::analyze {

constexpr int kSyncReportSchema = 1;

// Below this a unit is listed and left alone, never guessed.
constexpr double kSyncMinConfidence = 0.5;

// One stretch of a unit that takes one offset. `start` is where it begins,
// in the original timeline; the first segment starts at 0.
struct SyncSegment {
    std::int64_t start = 0;
    std::int64_t offset = 0;
    double confidence = 0.0;  // 0..1
    int matches = 0;          // onsets matched to the reference inside it
};

// Every join the analysis writes is an S-curve, the raised cosine
// g_in = 0.5 - 0.5 * cos(pi * x) (design 7.3, ruling of 2026-12-01);
// linear and equal_power are still read from older reports.
enum class SyncFade { linear, equal_power, s_curve };

// The join between segment k-1 (offset `left_offset`) and segment k
// (`right_offset`), at `at` on the final timeline, with a crossfade centred
// on it. `level_db` and `jump` are measured on the join as it will play:
// the largest level change across it (dB, either sign) and the largest
// sample-to-sample step relative to the material around it.
struct SyncJoin {
    std::int64_t at = 0;
    std::int64_t left_offset = 0;
    std::int64_t right_offset = 0;
    std::int64_t crossfade = 0;  // frames
    SyncFade shape = SyncFade::s_curve;
    bool transient = false;      // a strong attack follows: the short crossfade
    double level_db = 0.0;
    double jump = 0.0;
};

struct SyncUnit {
    std::string name;
    std::vector<std::uint64_t> track_ids;  // model ids; members move together
    bool reference = false;
    bool applied = false;  // false: left alone (`reason` says why)
    std::string reason;
    double confidence = 0.0;
    int onsets = 0;
    std::vector<SyncSegment> segments;  // at least one when applied
    std::vector<SyncJoin> joins;        // segments.size() - 1 when applied
};

struct SyncReport {
    std::uint32_t sample_rate = 0;
    std::int64_t frames = 0;           // the analysed span, from frame 0
    std::string reference_mode;        // "auto", "grid" or "track"
    bool tempo_found = false;
    double bpm = 0.0;
    double bpm_confidence = 0.0;
    double session_bpm = 0.0;
    std::string key;                   // "A minor", empty when not found
    double key_confidence = 0.0;
    std::vector<std::int64_t> beats;   // the reference's beats, session frames
    std::vector<SyncUnit> units;
    // Phase 2 ("Align drums") ran: the block below is written and the
    // schema is kSyncReportSchemaPhase2. False: schema 1, as before.
    bool has_phase2 = false;
    SyncPhase2 phase2;
};

// Sorted segments starting at 0, joins between them in order, finite
// figures in range.
bool sync_report_valid(const SyncReport& r, std::string& why);

bool sync_report_to_json(const SyncReport& r, std::string& out, std::string& error);

// Strict: pass "sync-tracks", every key typed, no unknown key, and the
// report valid. Schema kSyncReportSchema has no "phase2" key; schema
// kSyncReportSchemaPhase2 must carry it. Any other schema is refused.
bool parse_sync_report(std::string_view text, SyncReport& out, std::string& error);

// The Phase 2 block alone: windows contiguous and in order, beats sorted,
// figures finite and in range, outcomes known.
bool sync_phase2_valid(const SyncPhase2& p, std::string& why);

// The median and the largest |offset| over a unit's segments, in ms, for
// the preview.
void sync_unit_offsets_ms(const SyncUnit& u, std::uint32_t rate, double& median_ms, double& max_ms);

}  // namespace sonora::analyze
