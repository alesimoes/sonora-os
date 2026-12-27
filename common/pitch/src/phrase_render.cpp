// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/pitch/phrase_render.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "sonora/pitch/time_warp.h"

namespace sonora::pitch {
namespace {

// Rendered either side of what is asked for, so the cut is not heard in it.
constexpr double kMarginSeconds = 0.25;
constexpr double kFadeSeconds = 0.005;

std::vector<float> cut(const std::vector<float>& v, std::size_t first, std::size_t count) {
    return {v.begin() + std::ptrdiff_t(first), v.begin() + std::ptrdiff_t(first + count)};
}

PitchMarks cut_marks(const PitchMarks& marks, std::size_t from, std::size_t length) {
    PitchMarks out;
    out.rate = marks.rate;
    out.length = length;
    for (std::size_t k = 0; k < marks.size(); ++k) {
        if (marks.positions[k] < from || marks.positions[k] >= from + length) continue;
        out.positions.push_back(marks.positions[k] - from);
        out.voiced.push_back(marks.voiced[k]);
    }
    return out;
}

void fade_ends(std::vector<float>& x, uint32_t rate) {
    const std::size_t n = std::min(x.size() / 2, std::size_t(kFadeSeconds * rate));
    for (std::size_t i = 0; i < n; ++i) {
        const float g = float(i) / float(n);
        x[i] *= g;
        x[x.size() - 1 - i] *= g;
    }
}

}  // namespace

bool render_phrase(const std::vector<float>& mono, const VoiceAnalysis& analysis,
                   const TargetContour* target, const TimeMap& map, uint64_t from, uint64_t to,
                   ContourShifter& shifter, std::vector<float>& out, std::string& why) {
    const uint32_t rate = analysis.contour.rate;
    const std::size_t hop = analysis.contour.hop;
    if (rate == 0 || hop == 0 || mono.size() != analysis.contour.length || from >= to ||
        to > mono.size()) {
        why = "pitch: there is nothing there to play";
        return false;
    }
    const auto margin = int64_t(kMarginSeconds * rate);
    const int64_t wanted_from = std::max<int64_t>(0, int64_t(from) - margin);
    // The curves have a value a hop, so the slice starts on one.
    TimeMap::Anchor begin, end;
    begin.sung = int64_t(std::max(0.0, map.sung_at(double(wanted_from)))) / int64_t(hop) * int64_t(hop);
    begin.heard =
        std::clamp<int64_t>(std::llround(map.heard_at(double(begin.sung))), 0, int64_t(from));
    end.heard = std::min<int64_t>(int64_t(mono.size()), int64_t(to) + margin);
    end.sung = std::clamp<int64_t>(std::llround(map.sung_at(double(end.heard))), begin.sung + 1,
                                   int64_t(mono.size()));
    const TimeMap part = map.slice(begin, end);
    const auto first = std::size_t(begin.sung);
    const auto length = std::size_t(end.sung - begin.sung);

    Planar audio{cut(mono, first, length)};
    if (target != nullptr) {
        const RenderCurves all = curves_from_target(*target);
        const std::size_t frame = first / hop, frames = length / hop + 1;
        if (frame + frames > all.frames()) {
            why = "pitch: the edit does not cover the take";
            return false;
        }
        RenderCurves curves;
        curves.rate = all.rate;
        curves.hop = all.hop;
        curves.pitch_ratio = cut(all.pitch_ratio, frame, frames);
        curves.formant_ratio = cut(all.formant_ratio, frame, frames);
        curves.gain = cut(all.gain, frame, frames);
        Planar tuned;
        if (!shifter.render(audio, rate, cut_marks(analysis.marks, first, length), curves, tuned, why)) {
            return false;
        }
        audio = std::move(tuned);
    }
    Planar timed;
    if (!warp_time(audio, rate, part, timed, why)) return false;
    const auto skip = std::size_t(int64_t(from) - begin.heard);
    std::vector<float> phrase = cut(timed[0], skip, std::size_t(to - from));
    fade_ends(phrase, rate);
    out = std::move(phrase);
    return true;
}

}  // namespace sonora::pitch
