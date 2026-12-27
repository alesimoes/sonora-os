// SPDX-License-Identifier: GPL-3.0-or-later
#include "pitch_align_sources.h"

#include <algorithm>
#include <utility>

#include "model_access.h"
#include "pitch_take_audio.h"
#include "sonora/model/musical_map.h"
#include "sonora/ui_pitch/phrase.h"

namespace sonora::ui {
namespace {

struct Grid {
    const char* name;
    model::Ticks step;
};

constexpr Grid kGrids[] = {
    {"Grid 1/4", model::kTicksPerQuarter},
    {"Grid 1/8", model::kTicksPerQuarter / 2},
    {"Grid 1/16", model::kTicksPerQuarter / 4},
    {"Grid 1/8 triplet", model::kTicksPerQuarter / 3},
    {"Grid 1/16 triplet", model::kTicksPerQuarter / 6},
};

// Audio under the span: `at` is where its first frame falls, from the span's.
struct Clip {
    std::string wav;
    uint64_t start = 0;
    uint64_t length = 0;
    std::size_t channels = 1;
    int64_t at = 0;
};

model::Ticks floor_to(model::Ticks value, model::Ticks from, model::Ticks step) {
    model::Ticks n = (value - from) / step;
    if ((value - from) % step < 0) --n;
    return from + n * step;
}

std::vector<Clip> clips_under(const model::Snapshot& session, const std::string& folder,
                              const model::TrackEdit& track, const AlignSpan& span) {
    std::vector<Clip> out;
    const model::Playlist* p = active_playlist(&track);
    if (p == nullptr) return out;
    for (const model::Region& r : p->regions) {
        const model::Frames from = std::max(r.position, span.position);
        const model::Frames to = std::min(r.end(), span.position + span.length);
        if (from >= to || r.mute || r.channels.empty() || r.id == span.region) continue;
        const model::Source* src = session.sources->find(r.channels[0].source);
        if (src == nullptr) continue;
        Clip c;
        c.wav = folder + "/" + src->path;
        c.start = static_cast<uint64_t>(r.source_offset + (from - r.position));
        c.length = static_cast<uint64_t>(to - from);
        c.channels = std::size_t(r.channels[0].channel) + 1;
        c.at = static_cast<int64_t>(from - span.position);
        out.push_back(std::move(c));
    }
    return out;
}

bool onsets_of(const std::vector<Clip>& clips, std::vector<uint64_t>& places, std::string& why) {
    std::vector<uint64_t> out;
    for (const Clip& c : clips) {
        std::vector<float> mono;
        uint32_t rate = 0;
        if (!read_take_mono(c.wav, c.start, c.length, c.channels, mono, rate, why)) return false;
        for (const uint64_t onset : ui_pitch::onset_places(mono, rate)) {
            out.push_back(uint64_t(c.at) + onset);
        }
    }
    std::sort(out.begin(), out.end());
    places = std::move(out);
    return true;
}

}  // namespace

std::vector<uint64_t> grid_places(const model::SessionSettings& settings, const AlignSpan& span,
                                  model::Ticks step) {
    std::vector<uint64_t> out;
    model::MusicalMap map;
    std::string why;
    if (step <= 0 || !map.build(settings, why)) return out;
    const model::Frames end = span.position + span.length;
    for (std::size_t k = map.entry_at_frame(span.position); k < map.reachable(); ++k) {
        const model::MusicalMap::Entry& e = map.entries()[k];
        const bool last = k + 1 == map.reachable();
        // Before its own `at` only the first entry is in force.
        const model::Frames from = k == 0 ? span.position : std::max(span.position, e.at);
        const model::Frames to = last ? end : std::min(end, map.entries()[k + 1].at);
        if (from >= end) break;
        // The grid starts again at every bar, as the bar lines do.
        const model::Ticks bar_ticks = model::Ticks(e.beats) * e.beat_ticks;
        model::Ticks tick = 0;
        if (bar_ticks <= 0 || !map.tick_at(from, tick)) return out;
        for (model::Ticks bar = floor_to(tick, e.bar_tick, bar_ticks);; bar += bar_ticks) {
            bool past = false;
            for (model::Ticks t = bar; t < bar + bar_ticks && !past; t += step) {
                model::Frames f = 0;
                past = !map.frame_at(t, f) || f >= to;
                if (!past && f >= from) out.push_back(static_cast<uint64_t>(f - span.position));
            }
            if (past) break;
        }
    }
    return out;
}

std::vector<AlignChoice> align_choices(const model::Snapshot& session, const std::string& folder,
                                       const AlignSpan& span) {
    std::vector<AlignChoice> out;
    for (const Grid& g : kGrids) {
        AlignChoice c;
        c.name = g.name;
        c.find = [places = grid_places(session.settings, span, g.step)](std::vector<uint64_t>& to,
                                                                        std::string&) {
            to = places;
            return true;
        };
        out.push_back(std::move(c));
    }
    for (const auto& track : session.edit->tracks) {
        if (track->kind != model::TrackKind::Audio) continue;
        std::vector<Clip> clips = clips_under(session, folder, *track, span);
        if (clips.empty()) continue;
        AlignChoice c;
        c.name = track->name;
        c.find = [clips = std::move(clips)](std::vector<uint64_t>& to, std::string& why) {
            return onsets_of(clips, to, why);
        };
        out.push_back(std::move(c));
    }
    return out;
}

}  // namespace sonora::ui
