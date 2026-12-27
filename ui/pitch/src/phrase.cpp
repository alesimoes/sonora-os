// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_pitch/phrase.h"

#include <algorithm>
#include <utility>

#include "sonora/pitch/onsets.h"
#include "sonora/pitch/phrase_render.h"

namespace sonora::ui_pitch {
namespace {

// The engine's preview voice holds 60 s; a phrase is judged in far less.
constexpr uint64_t kLongestSeconds = 30;

}  // namespace

Phrase phrase_to_play(const PitchEditorModel& model, const TimeWindow& shown, bool sung,
                      std::shared_ptr<const std::vector<float>> mono) {
    Phrase p;
    p.mono = std::move(mono);
    p.analysis = model.analysis();
    if (!sung) {
        const pitch::TargetContour* target = model.target();
        p.edited = target != nullptr;
        if (target != nullptr) p.target = *target;
        p.map = model.time_map();
    }
    p.from = shown.from();
    p.to = shown.to();
    if (model.selection().size() > 0) {
        const std::vector<int>& chosen = model.selection().indices();
        const api::TuneNote& a = model.note(std::size_t(chosen.front())).tune;
        const api::TuneNote& b = model.note(std::size_t(chosen.back())).tune;
        p.from = sung ? a.start : uint64_t(std::max<int64_t>(0, api::tune_heard_start(a)));
        p.to = sung ? b.end : uint64_t(std::max<int64_t>(0, api::tune_heard_end(b)));
    }
    const pitch::Contour& c = p.analysis.contour;
    p.to = std::min({p.to, p.from + kLongestSeconds * c.rate, uint64_t(c.length)});
    return p;
}

bool render(const Phrase& p, std::vector<float>& out, std::string& why) {
    if (!p.mono) {
        why = "pitch: there is nothing there to play";
        return false;
    }
    pitch::PsolaContourShifter shifter;
    return pitch::render_phrase(*p.mono, p.analysis, p.edited ? &p.target : nullptr, p.map, p.from,
                                p.to, shifter, out, why);
}

std::vector<uint64_t> onset_places(const std::vector<float>& mono, uint32_t rate) {
    return pitch::find_onsets(mono, rate);
}

}  // namespace sonora::ui_pitch
