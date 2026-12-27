// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of the reasons (ADR-0389 section 4: the profile keeps codes and
// figures, never sentences). One table: a pattern where %N is figure N, whole,
// %N.1 with one decimal and %+N.1 with its sign.
#include <cmath>
#include <cstdio>

#include "sonora/analyze/master2.h"

namespace sonora::analyze::master2 {

namespace {

struct Words {
    const char* code;
    const char* text;
};
const Words kWords[] = {
    {"nothing_to_do", "Nothing to do: measured inside its limits; bypassed"},
    {"manual", "Set by hand: left as it is"},
    {"input_clipped", "The mix arrives already clipped (true peak %+0.1 dBTP): ask for one without a limiter"},
    {"input_limited", "The mix arrives already limited: peak %+0.1 dBTP, only %1.1 dB over its loudness"},
    {"input_trim", "The mix is at %0.1 LUFS; trimmed %+1.1 dB to the console's working level"},
    {"measured", "Measured %0 s: %1.1 LUFS, true peak %+2.1 dBTP"},
    {"rumble", "Rumble: below 25 Hz stands at %+0.1 dB against 40-80 Hz; high-pass at 25 Hz"},
    {"mud", "Mud: 250-500 Hz stands %0.1 dB over the target curve; cut by %1.1 dB"},
    {"resonance", "Resonance: %0 Hz stands %1.1 dB over its octave; cut by %2.1 dB"},
    {"harsh_peak", "Harshness: %0 Hz stands %1.1 dB over its octave; held by up to %2.1 dB when it plays"},
    {"low_end_uneven", "Low end: %0 Hz is %+1.1 dB off its neighbours' line; levelled by %2.1 dB"},
    {"hits_weak", "Kick and toms stand %0.1 dB over the low end; %+1.1 dB on the hits only"},
    {"low_end_small_speaker", "100-250 Hz is %0.1 dB against 40-100 Hz: lost on a small speaker; harmonics at %1 %"},
    {"low_end_wide", "Below 120 Hz the sides are at %0.1 dB of the middle; mono below %1 Hz"},
    {"dull_top", "Top: 8-16 kHz is %0.1 dB against the target curve; %+1.1 dB at 12 kHz"},
    {"glue", "Peaks stand %0.1 dB over the loudness: about %1.1 dB of slow compression"},
    {"band_uneven", "Band %0 moves %1.1 dB over the song, the others %2.1 dB; compressed 2:1"},
    {"thin_mids", "2-5 kHz is %0.1 dB against the target curve: %1 % of saturation"},
    {"flat_attacks", "Peaks stand only %0.1 dB over the loudness: attacks lifted %1.1 dB"},
    {"mono_unsafe", "Correlation %0.2, and %1.1 dB is lost in mono at %2 Hz; width down to %3 %"},
    {"narrow", "Nearly mono (correlation %0.2): width %1 % in the middle, %2 % on top"},
    {"tall_peaks", "The tallest peaks would be %0.1 dB over the ceiling; the first %1.1 dB rounded here"},
    {"reach_target", "From %0.1 to %1.1 LUFS: %2.1 dB of drive"},
    {"destination", "Destination: %0.1 LUFS, ceiling %1.1 dBTP"},
    {"mix_clipped", "The mix is clipped (%+0.1 dBTP): export it again without a limiter on the bus"},
    {"mix_limited", "The mix is already limited (peaks %0.1 dB over its loudness): export it before the limiter"},
    {"mix_low_band", "%0 Hz is %+1.1 dB off the low end's line: level it on the bass or the kick track"},
    {"mix_resonance", "%0 Hz stands %1.1 dB over its octave: find the track it comes from and cut it there"},
    {"mix_phase", "%0 Hz loses %1.1 dB in mono: check the phase of the wide tracks there"},
    {"target_costs_punch", "%0.1 LUFS asks %1.1 dB of the peaks: a quieter target keeps the attacks"},
    {"target_missed", "%0.1 LUFS was not reached: the master stands at %1.1 LUFS"},
};

void figure(std::string& out, double v, bool sign, int decimals) {
    char text[48];
    std::snprintf(text, sizeof text, sign ? "%+.*f" : "%.*f", decimals, std::isfinite(v) ? v : 0.0);
    out += text;
}

}  // namespace

std::string reason_text(const m2::Reason& r) {
    const char* p = nullptr;
    for (const Words& w : kWords)
        if (r.code == w.code) p = w.text;
    if (p == nullptr) return r.code;
    std::string out;
    while (*p != '\0') {
        const bool sign = p[0] == '%' && p[1] == '+';
        const char* digit = p + (sign ? 2 : 1);
        if (*p != '%' || *digit < '0' || *digit > '9') {
            out += *p++;
            continue;
        }
        const auto n = static_cast<std::size_t>(*digit - '0');
        p = digit + 1;
        int decimals = 0;
        if (p[0] == '.' && p[1] >= '1' && p[1] <= '9') {
            decimals = p[1] - '0';
            p += 2;
        }
        if (n < r.figures.size()) figure(out, r.figures[n], sign, decimals);
        else out += "?";
    }
    return out;
}

}  // namespace sonora::analyze::master2
