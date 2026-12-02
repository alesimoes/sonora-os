// SPDX-License-Identifier: GPL-3.0-or-later
//
// The live band's drum scan (owner, lvl2; design 18.2 and 18.3 on the live
// path): it runs first whenever the kit exists and shows the BPM, global and
// by windows of constant tempo (the exact programme over bar lines of
// phase2/drum_windows.h, fed by the kit's beat heads), the kit list it
// proposes, and per drum piece how far its hits sit from the fitted line.
//
// Kit membership. The backbone (live_tempo.h) asks for a steady unit; the
// owner's tom mics (T2, T3: sparse hits, 47 % coverage) failed it, were moved
// alone as ordinary units and broke the kit's mic phase. A unit is a kit
// member when it is in the backbone, or percussive (transient share >= 0.6)
// and half its strong onsets coincide (15 ms) with the backbone's hits
// (the same source heard by another mic), or its name says drum (kick,
// snare, tom, hat, overhead, room...; the owner's BMB, CX, T1..T3, CH,
// OVERS) with a transient share >= 0.3. Members are left as played,
// together, and never moved alone.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "synctracks/matching.h"
#include "synctracks/song.h"

namespace sonora::analyze::synctracks {

enum class DrumPiece { kick, snare, tom, hat, overhead, room, other };
const char* drum_piece_name(DrumPiece p);

// The drum piece a track name says, false when the name says no drum.
bool drum_piece_from_name(const std::string& name, DrumPiece& out);

constexpr double kKitMemberPerc = 0.6;
constexpr double kKitHintPerc = 0.3;  // guitars <= 0.15 (measured); a tom mic rings and bleeds
constexpr double kKitCoincide = 0.5;
constexpr double kKitCoincideMs = 15.0;

// Share of a unit's strong own onsets within 15 ms of one of `kit` (time
// ordered); 0 with fewer than eight strong onsets.
double kit_coincidence(const std::vector<Onset>& onsets, const std::vector<Target>& kit, double rate);

// Every kit member, ascending; the backbone always among them.
std::vector<std::size_t> live_kit_members(const std::vector<UnitFeatures>& f, const std::vector<std::string>& names,
                                          const std::vector<std::size_t>& backbone, const std::vector<Target>& kit_hits,
                                          double rate);

// One drum piece against the fitted beat line, at eighth-note resolution:
// its strong own onsets within 60 ms of a line position, their signed
// distance (positive: late).
struct DrumPieceScan {
    std::size_t unit = 0;
    std::string name;
    DrumPiece piece = DrumPiece::other;
    std::size_t hits = 0;
    double median_ms = 0.0;
    double mad_ms = 0.0;  // 1.4826 MAD
    std::size_t beyond5 = 0, beyond15 = 0, beyond30 = 0;  // |distance| beyond 5, 15, 30 ms
};

struct DrumScanWindow {
    int bar_first = 1, bar_last = 1;
    double bpm = 0.0;
    double confidence = 0.0;
};

struct DrumScan {
    bool ran = false;
    double bpm = 0.0;                     // the global tempo
    std::vector<DrumScanWindow> windows;  // windowed tempo (18.3)
    std::vector<std::size_t> kit;         // the proposed kit list
    std::vector<DrumPieceScan> pieces;    // one per kit member
    std::vector<double> line;             // the fitted beat line, frames
};

DrumScan drum_scan(const std::vector<UnitFeatures>& f, const std::vector<std::string>& names,
                   const std::vector<std::size_t>& kit, const std::vector<Target>& heads, const std::vector<double>& beats,
                   double bpm, int beats_per_bar, double rate);

// The scan as text: a tempo line, a kit line and one line per piece.
std::vector<std::string> drum_scan_lines(const DrumScan& s);

// One line for the reference unit's reason: bpm, windows, kit size, and the
// piece furthest from the line.
std::string drum_scan_brief(const DrumScan& s);

}  // namespace sonora::analyze::synctracks
