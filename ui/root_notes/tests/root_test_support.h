// SPDX-License-Identifier: GPL-3.0-or-later
//
// A session with a guitar and its DI, built through the model's own operations,
// so what a test hands over is what the engine would accept.
#pragma once

#include <cstdio>
#include <string>

#include "sonora/model/history.h"
#include "sonora/model/model.h"
#include "sonora/model/operations.h"

#define CHECK(c)                                                             \
    do {                                                                     \
        if (!(c)) {                                                          \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            return 1;                                                        \
        }                                                                    \
    } while (0)

namespace sonora::ui_root_notes::test {

struct Session {
    model::History history{model::new_session(model::SessionSettings{})};
    std::string why;

    const model::Snapshot& now() const { return history.current(); }
    bool apply(const model::Operation& op) {
        const bool ok = history.apply(op, why);
        if (!ok) std::fprintf(stderr, "refused: %s\n", why.c_str());
        return ok;
    }
    model::Id track(const std::string& name) {
        model::AddTrack t;
        t.track = now().next_id;
        t.name = name;
        t.playlist = t.track + 1;
        t.playlist_name = name;
        t.mix.input = {0};
        return apply(t) ? t.track : 0;
    }
    model::Id insert(model::Id track, model::PluginFormat format, const std::string& id, const std::string& name) {
        model::AddInsert i;
        i.track = track;
        i.insert = now().next_id;
        i.plugin.format = format;
        i.plugin.id = id;
        i.plugin.name = name;
        return apply(i) ? i.insert : 0;
    }
    model::Id source(const std::string& path, std::uint16_t channels, model::Frames length) {
        model::AddSource s;
        s.source.id = now().next_id;
        s.source.path = path;
        s.source.channels = channels;
        s.source.length = length;
        s.source.format = model::AudioFormat::Float32;
        s.source.kind = model::SourceKind::Imported;
        return apply(s) ? s.source.id : 0;
    }
    model::Id region(model::Id track, model::SourceRef from, model::Frames at, model::Frames offset, model::Frames length) {
        model::PlaceRegion p;
        for (const auto& t : now().edit->tracks)
            if (t->id == track) p.playlist = t->active_playlist;
        p.region.id = now().next_id;
        p.region.name = "take";
        p.region.position = at;
        p.region.source_offset = offset;
        p.region.length = length;
        p.region.channels = {from};
        p.split_right_id = p.region.id + 1;
        return apply(p) ? p.region.id : 0;
    }
};

}  // namespace sonora::ui_root_notes::test
