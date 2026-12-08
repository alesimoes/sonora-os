// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the note files of ADR-0360 share and no caller outside common/pitch
// needs (the tests include it to analyse a contour without the pitch marks).
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "sonora/pitch/analysis.h"

namespace sonora::pitch::detail {

std::size_t frames_for(double ms, const Contour& contour);
double median_of(std::vector<double> v);

// A voiced stretch, short dropouts bridged by straight lines and tracking
// faults replaced, so the smoothing never sees either.
struct Run {
    std::size_t first = 0;  // contour frame of cents[0]
    std::vector<double> cents;
};
std::vector<Run> voiced_runs(const Contour& contour, const NoteConfig& config);

struct Vibrato {
    double rate_hz = 0.0;  // 0: none found
    double depth_cents = 0.0;
    double level_cents = 0.0;  // the trend at the middle of the span
    double slope_first = 0.0;  // cents a frame of the trend, at each end
    double slope_last = 0.0;
};
// Least-squares fit of a quadratic trend plus one sinusoid, 3.5 to 8.5 Hz.
Vibrato fit_vibrato(const double* cents, std::size_t n, double frame_s);

// How a track is continued past an end before a filter reads there.
enum class End { Reflect, Hold, Periodic };
struct Extension {
    End mode = End::Reflect;
    double period = 0.0;  // frames, End::Periodic
    double slope = 0.0;   // cents a frame, End::Periodic
};
// The extension for one end of `x`: periodic when the 450 ms next to it carry
// a vibrato (so a box still removes it right up to the end), else `otherwise`.
Extension end_extension(const std::vector<double>& x, bool last_end, double frame_s, End otherwise);
// `x` with `count` more values on each side.
std::vector<double> extend(const std::vector<double>& x, std::size_t count, const Extension& first,
                           const Extension& last);
// Two moving averages of 2 * half + 1 frames.
std::vector<double> two_boxes(const std::vector<double>& x, std::size_t half, const Extension& first,
                              const Extension& last);

// One note's figures and its own centre, smoothed inside the note so a step
// to the next note is not smeared into it.
struct NoteShape {
    std::size_t attack = 0;   // frames of glide in
    std::size_t release = 0;  // frames of glide out
    double median_cents = 0.0;
    double drift_cents = 0.0;
    Vibrato vibrato;
    std::vector<double> centre;  // one a frame of the note; the glides as sung
};
NoteShape describe_note(const std::vector<double>& cents, const NoteConfig& config, double frame_s);

// Replaces `centre` inside every note by that note's own centre.
void refine_centre(const Contour& contour, const NoteConfig& config,
                   const std::vector<VoiceNote>& notes, std::vector<float>& centre);

// Section 2 without the pYIN track and the marks: centre, notes, key.
bool analyse_contour(const std::vector<float>& mono, const Contour& contour,
                     const AnalysisConfig& config, VoiceAnalysis& out, std::string& why);

}  // namespace sonora::pitch::detail
