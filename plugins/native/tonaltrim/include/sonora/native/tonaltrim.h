// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tonal Trim as a native processor (ADR-0333, plan dsp.master_adaptive_eq,
// slice B): the SDK wrapper around sonora::tonaltrim::TonalTrimCore. The
// core owns the fixed hop grid, the analysis, the decisions and the
// linear-phase FIR; this adds the parameter table, smoothing, the exact
// latency declaration (PDC) and an A/B that is level matched.
//
// Quality. Only Live (256 taps, 1024-point analysis, 256 samples of latency
// at 48 kHz) is offered. High (2048 / 512 taps, 1280 samples) measured over
// ADR-0011 3.5 class C (ADR-0333 section 6) and so is not selectable: a
// `quality` parameter is appended to the table, with High as its second
// choice, when a measured run meets the class. Ids are append-only, so
// nothing here changes for a saved session when that happens.
//
// A/B. `bypass` (every processor's, latency-compensated and crossfaded by
// the base) is the A/B switch. `match` moves the wet signal's level to the
// dry one's, by the ratio of their 3 s mean powers, so that the louder of
// the two does not win the comparison; it only ever acts on the wet path. On
// for a new insert. In Match mode the level is kept by the filter's own design
// instead (K-weighted, match_engine.h), so that it does not jump when the
// first filter comes in and nothing rides the programme; `match_level` 0, which
// a state saved before it holds, keeps the running gain.
//
// Role. `role` says what the track is and picks the band Match works on, from
// 80 Hz .. 6 kHz (None, Guitar) to 20 Hz .. 20 kHz (Mix); read at prepare(),
// same latency for every one. A measurement belongs to its role: another role
// learns again.
//
// Coverage. A reference that covers only part of that band is matched where it
// does, and nowhere under an octave of it; ref_low and ref_high tell the
// editor.
//
// Match mode (plan tonaltrim.match_mode). `mode` = Match swaps the adaptive
// correctors for a static timbre match: the long-term spectrum is steered to
// the File target point by point (about 600 points over 80 Hz .. 6 kHz at
// 1/96 octave, smoothing max(1/48 octave, 20 Hz)) at equal loudness, by one
// fixed linear-phase FIR of 8192 taps or more (sonora/tonaltrim/match_engine.h).
// The latency becomes taps / 2 (4096 samples at 44.1 and 48 kHz), declared
// exactly like the adaptive mode's, at the next prepare() (`mode` is a
// reconfiguring parameter). `match_depth` scales the correction (100 % by
// default; `depth` is the adaptive mode's and Match ignores it), `match_range`
// caps any point (0.5 .. 18 dB, 12 by default), `match_average` is how much
// signal is learned before the measurement counts as settled (never under
// 8 s; nothing is corrected before 8 s have been heard). Match goes on
// learning after that, from everything it hears, so the filter does not
// depend on where the listening started. The settled measurement is saved
// with the state (state_data.h); moving `match_average` learns again.
// `match_lock` holds the correction in use: nothing more is learned, a change of
// target, depth or range is designed from the measurement as it stands, and the
// state keeps it, so that a locked session opens with the same filter from its
// first sample. Locked before there is a correction, Match learns until the
// first one (8 s of signal) and holds that. Another `role` or `match_band` is
// another measurement: it learns until its first correction, then holds.
// Learn (amendment 5). The editor's button sets Match, the File target and
// `match_lock`, and raises `match_take`: while the lock waits for its first
// correction, trim_rms reads -1 .. -2 for how far the measuring is.
// `match_low` and `match_high` are the band Match may act in.
// The same "target" file slot feeds both modes; Match also reads the optional
// per-point "weight" array and files of up to 16384 points. Adaptive mode, its
// parameters and its output are untouched.
//
// `match_band` picks the Match grid. Guitar leaves the band to `role`; Mix is
// 5103 points over 20 Hz .. 20 kHz for a whole mix on the master bus, whatever
// `role` says, level matched by its mean difference in dB. A
// measurement learned on one grid is not used on the other.
//
// Target. `target` picks the shape the correctors steer to: Neutral (pink
// noise), two factory tilts, or File, the shape in the "target" file slot
// (JSON, sonora/tonaltrim/target.h; the Master Assistant and a reference
// write the same file). A file is parsed on the control thread that loads
// it; a bad file is refused with its reason and the previous shape and path
// stay. A change of choice or of file glides over 250 ms, never a
// step. Loading a file does not select it: the host sets `target` to File.
// A file of more than 128 points, or with a "weight" array, is a measured
// spectrum (Match's format): the adaptive mode averages it onto its 24 bands
// against pink noise (target.h, target_from_spectrum), so one file steers
// both modes to the same sound.
//
// A recording as the reference. With a reader installed
// (make_tonaltrim_with_reference; the bundles' is reference_file.h, which has
// the decoder) the slot also takes an audio file: the reader measures its
// long-term spectrum with the Match engine's own analysis, on the control
// thread that loads it, and both modes steer to it. Without a reader (the
// neutral build) a recording is refused, as before.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_tonaltrim();

// Measures the recording at `path`: on success `hz` (ascending) and `db` hold
// its long-term spectrum, the level per frequency bin as Match measures it.
// Control thread: it opens a file and allocates. False with the reason in
// `error` for a file it cannot use.
using TonalTrimReferenceReader = bool (*)(const std::string& path, std::vector<double>& hz, std::vector<double>& db,
                                          std::string& error);
// make_tonaltrim() whose "target" slot also takes the recordings `reader`
// reads (`extensions`: lower-case, comma separated, no dots, a static string).
std::unique_ptr<Processor> make_tonaltrim_with_reference(TonalTrimReferenceReader reader, const char* extensions);
// The bundles' factory: defined in reference_file.cpp (sonora_native_tonaltrim_file),
// which reads WAV and MP3 through common/audiofile. Linux only, like the
// cabinet's file reader.
std::unique_ptr<Processor> make_tonaltrim_plugin();

namespace tonaltrim_params {
enum : std::uint32_t {
    kBypass = 0,
    kDepth,   // percent: how much of the combined correction is applied
    kRange,   // dB: the ceiling of any band's correction (<= 3 dB)
    kSpeed,   // x: divides the per-band attack and release times
    kTonal,   // percent: 100 = the tonal (slow) corrector only, 0 = peaks only
    kLow,     // Hz: bands centred below stay at 0 dB
    kHigh,    // Hz: bands centred above stay at 0 dB
    kStereo,  // choice: linked, mid/side
    kMatch,   // toggle: level-matched A/B
    kTarget,  // choice: Neutral, Warm, Open, File (the "target" file slot)
    // Appended for the Match mode (plan tonaltrim.match_mode); ids never move.
    kMode,          // choice: Adaptive (all of the above), Match; read at prepare()
    kMatchRange,    // dB: Match mode, the ceiling of any point's correction
    kMatchAverage,  // seconds: Match mode, the signal learned before the hold
    kMatchDepth,    // percent: Match mode, how much of the match is applied
    kRole,          // choice: Match mode, the band to match (match_roles.h); read at prepare()
    kMatchLevel,    // toggle: Match mode, `match` acts in the filter's design (0: old sessions)
    kMatchBand,     // choice: Guitar (the band of `role`), Mix (5103 points, 20 Hz .. 20 kHz); read at prepare()
    kMatchLock,     // toggle: Match mode, holds the correction in use
    // Appended for the Learn button (ADR-0385, amendment 5).
    kMatchTake,     // count: each step up forgets the measurement and learns again
    kMatchLow,      // Hz: Match mode, nothing is corrected below (20: no cut)
    kMatchHigh,     // Hz: Match mode, nothing is corrected above (20000: no cut)
    kParamCount,
};
}  // namespace tonaltrim_params

}  // namespace sonora::native
