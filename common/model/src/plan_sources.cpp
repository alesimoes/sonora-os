// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/plan_sources.h"

#include <algorithm>

namespace sonora::model {

namespace {

bool in_audio_files(const std::string& path) {
    static const std::string kDir = "Audio Files/";
    if (path.size() <= kDir.size() || path.compare(0, kDir.size(), kDir) != 0) return false;
    // Any ".." segment could climb out of the folder.
    std::size_t at = 0;
    while (at <= path.size()) {
        const std::size_t end = std::min(path.find('/', at), path.size());
        if (path.compare(at, end - at, "..") == 0) return false;
        at = end + 1;
    }
    return path.find('\\') == std::string::npos;
}

bool in_pool(const Snapshot& at, Id id) {
    if (at.sources == nullptr) return false;
    const auto& s = at.sources->sources;
    const auto& m = at.sources->midi_sources;
    return std::any_of(s.begin(), s.end(), [id](const Source& x) { return x.id == id; }) ||
           std::any_of(m.begin(), m.end(), [id](const MidiSource& x) { return x.id == id; });
}

bool placed_after(const std::vector<Member>& ops, std::size_t from, Id source) {
    for (std::size_t i = from + 1; i < ops.size(); ++i) {
        const auto* p = get_if<PlaceRegion>(&ops[i]);
        if (p == nullptr) continue;
        for (const SourceRef& ref : p->region.channels)
            if (ref.source == source) return true;
    }
    return false;
}

}  // namespace

std::string plan_sources_problem(const Snapshot& at, const std::vector<Member>& ops) {
    for (std::size_t i = 0; i < ops.size(); ++i) {
        const auto* a = get_if<AddSource>(&ops[i]);
        if (a == nullptr) continue;
        const std::string step = "step " + std::to_string(i + 1) + ": ";
        if (!in_audio_files(a->source.path))
            return step + "a planned source must be under Audio Files/, not \"" + a->source.path + "\"";
        if (in_pool(at, a->source.id)) return step + "the source id is already in the pool";
        if (!placed_after(ops, i, a->source.id))
            return step + "a source must be placed by the same apply";
    }
    return {};
}

}  // namespace sonora::model
