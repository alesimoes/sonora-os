// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Finisher as a native processor: the SDK wrapper around
// sonora::finisher::FinisherCore (sonora/finisher/core.h). The last insert
// of the master: it keeps the spectrum on a target, opens a muffled mix,
// corrects the Side against the Mid per band and the L/R balance, holds
// peaks that stand over the programme, and ends in a look-ahead ceiling so
// that what it lifts cannot leave the level the limiter before it set.
//
// Two processors share this code and its first eleven parameters:
// make_finisher() here, and make_finisher_track() (plugins/native/
// finisher_track), the per-instrument variant.
//
// Latency (PDC), exact: the core's hop + half the FIR (+ High's look-ahead)
// plus the ceiling's look-ahead and its true-peak detector's delay. The
// processor reports it (latency()); Live at 48 kHz is 736 samples (read
// through the LV2 bundle, audit 2026-12-27), High adds its look-ahead, the
// Track variant has no ceiling. `quality` reconfigures: it applies at the
// next prepare(), where the latency changes (ADR-0011 1.5).
//
// Level match (ADR-0356): `level_match` (default on; a state saved before it
// existed loads it off, so that session sounds as it did) is the running
// loudness compensation; `match` stays the A/B wet-to-dry level match.
//
// The ceiling: `guard` switches it and `ceiling_dbtp` (-3..0, default -1) is
// its level, in true peak, the chain's last stage (master_tail.h). It acts
// only on what reaches it: a programme that peaks under the ceiling leaves
// it idle, so the control moves nothing there. `ceiling` is RETIRED: it was
// the sample-peak ceiling `ceiling_dbtp` replaced (ADR-0356 decision 12).
// The id stays in the table, and in a saved state, because ids are append-
// only and an old state hands its value to `ceiling_dbtp`
// (ParamInfo::absent_from_id); nothing reads it while running, and no panel
// shows it.
//
// What answers only to its own kind of signal, by design (each is held by a
// test on that signal, tests/test_controls_answer.cpp):
//   `open`      lifts the top of a source that reads muffled (more than
//               1.5 dB under the mid range, re the target) and of no other;
//   `dynamics`  scales the ratio of a compressor whose threshold stands over
//               the programme's own 3 s level: steady noise is never reduced;
//   `target` = File with no file loaded steers to the profile.
// Both correctors have a 3 s memory: a 3 s test signal ends before they act.
//
// A/B: `bypass` is the base's latency-compensated crossfade; `match` moves
// the wet level to the dry one's so the louder side does not win.
//
// Target: `profile` picks a profile from the compiled-in data
// (sonora/finisher/profile.h). With `target` = File the spectral target is
// the shape in the "target" file slot instead (the same JSON Tonal Trim
// reads: the Master Assistant and a reference write it), and the rest of
// the profile stays. A change glides over 250 ms.
#pragma once

#include <cstdint>
#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_finisher();

namespace finisher_params {
enum : std::uint32_t {
    kBypass = 0,
    kDepth,     // percent: how much of the spectral correction is applied
    kRange,     // dB: the ceiling of a band's spectral correction (<= 6 dB)
    kSpeed,     // x: divides the per-band attack and release times
    kLow,       // Hz: bands centred below stay at 0 dB
    kHigh,      // Hz: bands centred above stay at 0 dB
    kOpen,      // percent: the air shelf when the source is muffled
    kDynamics,  // percent: scales the profile's compression ratio
    kMatch,     // toggle: level-matched A/B
    kTarget,    // choice: Profile, File (the "target" file slot)
    kProfile,   // choice: the profile, from the variant's data file
    kCommonCount,
    // Master only, appended.
    kWidth = kCommonCount,  // percent: per-band Side-over-Mid correction
    kAmbience,              // percent: lifts the Side above 300 Hz
    kBalance,               // percent: L/R balance correction
    kGuard,                 // toggle: the output ceiling
    kCeiling,               // dB: RETIRED (see above); `ceiling_dbtp` is the ceiling's level
    kQuality,               // choice: Live, High (reconfigures)
    // Appended by ADR-0356 (state version 2). The Track variant's table has
    // its own `level_match` at kTrackLevelMatch: ids are append-only and
    // the Master's indices must not move.
    kLevelMatch,            // toggle: the output follows the input's loudness (default on)
    kCeilingDbtp,           // dBTP: the true-peak ceiling, the chain's last stage
    // Appended by ADR-0356 section 10 (owner 2026-12-08): the input's
    // high-pass. Absent from a saved state, they take their defaults (on,
    // 30 Hz): the owner wants the cut in every mix, old ones included.
    kLowCut,                // toggle: the Low Cut (default on)
    kLowCutHz,              // Hz: its corner, 20-120 (default 30)
    // Appended by ADR-0356 section 11 (state version 3): which engine runs.
    // Default Classic, so a session or state without it keeps its sound;
    // Modern is set explicitly (new inserts: slice S1).
    kMasterEngine,          // choice: Classic, Modern
    // Appended by plan finisher.role_rack S8 (still state version 3), the
    // Modern Master only: the `dense` mix-bus profile and its glue stage.
    kMasterRole,            // choice: None, Dense
    kMasterGlue,            // percent: the glue stage (default 100, absent 0)
    // Appended by ADR-0356 section 16 (still state version 3), Master only,
    // Modern's: the Loudness stage (clip + make-up, after the level match).
    // Default 0 and absent 0: the stage is not run, nothing changes.
    kMasterLoud,            // percent 0-200: the Loudness macro
    // Appended by ADR-0356 section 17 (still state version 3), Master only,
    // Modern's: a level trim and a broad tone tilt after the matches, before
    // Loudness. Default 0 and absent 0: neither stage runs, nothing changes.
    kMasterTrim,            // dB -12..+6: the Level trim
    kMasterTilt,            // percent -100..+100: the Tone tilt (negative = darker)
    // Appended by ADR-0356 section 19 (still state version 3), Master only,
    // Modern's: the Air shelf and high cut after Tone, then four bells
    // (Notes). Absent = default = neutral: no stage runs, nothing changes.
    kMasterAir,             // dB -12..+6: the air shelf's gain
    kMasterAirHz,           // Hz 4k-16k: its corner
    kMasterHicutHz,         // Hz 4k-22k: the high cut (22k = off)
    kMasterHicutSlope,      // choice: 12, 24, 48 dB/oct
    kMasterNote1Hz,         // Hz 40-16k, then gain (dB -12..+9) and Q (0.5-12), per note
    kMasterNote1Db,
    kMasterNote1Q,
    kMasterNote2Hz,
    kMasterNote2Db,
    kMasterNote2Q,
    kMasterNote3Hz,
    kMasterNote3Db,
    kMasterNote3Q,
    kMasterNote4Hz,
    kMasterNote4Db,
    kMasterNote4Q,
    // Appended (ADR-0356 section 20): Analyze. 0 follows the programme as
    // always; a higher value holds a static correction, and each step up
    // analyses again (finisher/hold.h).
    kMasterHold,
    kMasterCount,
    kTrackLevelMatch = kCommonCount,  // Track only: the same `level_match`
    kTrackLowCut,                     // Track only: the same `low_cut`
    kTrackLowCutHz,                   // Track only: the same `low_cut_hz`
    kTrackEngine,                     // Track only: the same `engine`
    // Appended by plan finisher.role_rack S1 (still state version 3): the
    // Modern path macros, 0-200 %, 100 = the profile's paths as mixed. A
    // state without them reads 0 (paths silent: as it sounded when saved).
    // Classic ignores them. Track only: the Master has no paths.
    // A macro moves only a role that has a path for it (the seed's data,
    // data/profiles_track.json; held by tests/test_controls_answer.cpp):
    // Body: Bass; Bite: Bass, Snare; Smash: Vocal lead, Vocal backs, Drum
    // bus, Vocal bus; Space: Snare. Guitar base has paths for Body and Bite
    // that are gated off (over the CPU class, ADR-0011 3.5). On any other
    // role, and with no role, the macro does nothing and the panel greys it.
    kTrackBody,                       // percent: the low paths (sub, body)
    kTrackBite,                       // percent: punch, grit, presence
    kTrackSmash,                      // percent: the crushed parallel paths
    kTrackSpace,                      // percent: the internal short spaces
    // Appended by plan finisher.role_rack S2 (still state version 3), Track
    // only, both Modern's: `role` picks a role profile (0 = none: the
    // `profile` choice alone, as before), `paths_on` switches the parallel
    // paths. A state without them reads role None and paths off.
    kTrackRole,                       // choice: None, then the roles in the seed's order
    kTrackPathsOn,                    // toggle: the parallel paths (default on)
    // Appended by plan finisher.role_rack S3 (still state version 3): Learn's
    // bias, dB added to the Modern profile's target in one tone band
    // (sub, bass, low mid, mid, presence, air). 0 is no bias; a state without
    // them reads 0. Classic ignores them. Track only.
    kTrackLearnSub,
    kTrackLearnBass,
    kTrackLearnLowMid,
    kTrackLearnMid,
    kTrackLearnPresence,
    kTrackLearnAir,
    // Appended by plan finisher.role_rack S2b (still state version 3), Track
    // only, Modern's: the role's `recording` taste entries (C3). Off for a
    // new instance and absent from a state; Learn, or a session saved with
    // it on, turns it on. A switch crossfades over 20 ms.
    kTrackLearnTaste,                 // toggle: the recording taste entries
    // Appended by ADR-0356 section 19 (still state version 3), Track only,
    // Modern's: the band Width stage, then a high cut. Absent = default =
    // neutral: no stage runs, nothing changes.
    kTrackHicutHz,                    // Hz 4k-22k: the high cut (22k = off)
    kTrackHicutSlope,                 // choice: 12, 24, 48 dB/oct (default 48)
    kTrackMonoHz,                     // Hz 20-250: the side is mono below (20 = off)
    kTrackWidthHz,                    // Hz 100-2000: the width split
    kTrackWidthLow,                   // percent 0-300: side gain, mono_hz..width_hz
    kTrackWidthHigh,                  // percent 0-300: side gain above width_hz
    kTrackHold,                       // as kMasterHold
    kTrackCount,
};

// The `engine` choice's values (ADR-0356 section 11).
enum class Engine : std::uint32_t { Classic = 0, Modern = 1 };
}  // namespace finisher_params

}  // namespace sonora::native
