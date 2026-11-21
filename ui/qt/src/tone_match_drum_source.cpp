// SPDX-License-Identifier: GPL-3.0-or-later
#include "tone_match_drum_source.h"

#include <QObject>
#include <algorithm>

#include "edit_controller.h"
#include "model_access.h"
#include "session_model.h"
#include "sonora/wav_reader.h"

namespace sonora::ui {

namespace {

constexpr double kMinSeconds = 5.0;

const model::Region* region_for(const EditController& ctl, int track, model::Frames& offset) {
    const auto& tracks = ctl.snapshot().edit->tracks;
    if (track < 0 || track >= static_cast<int>(tracks.size())) return nullptr;
    const model::Playlist* p = active_playlist(tracks[static_cast<std::size_t>(track)].get());
    if (p == nullptr) return nullptr;
    const Selection& sel = ctl.selection();
    offset = 0;
    for (const model::Region& r : p->regions) {
        if (sel.track == track && sel.region != kNoId && r.id == sel.region) return &r;
    }
    // Else the region under the edit cursor, from the cursor on.
    for (const model::Region& r : p->regions) {
        if (sel.insertion >= r.position && sel.insertion < r.end()) {
            offset = sel.insertion - r.position;
            return &r;
        }
    }
    return nullptr;
}

}  // namespace

DrumSourceProvider make_session_source(EditController& ctl, std::function<std::string()> folder, double seconds) {
    return [&ctl, folder = std::move(folder), seconds](int track, DrumSource& out, std::string& why) {
        model::Frames offset = 0;
        const model::Region* r = region_for(ctl, track, offset);
        const std::string dir = folder ? folder() : std::string();
        if (r == nullptr || r->channels.empty() || dir.empty()) {
            why = "no audio";
            return false;
        }
        const model::Source* src = ctl.snapshot().sources->find(r->channels[0].source);
        if (src == nullptr) {
            why = "no audio";
            return false;
        }
        const std::string path = dir + "/" + src->path;
        WavReader wav;
        if (!wav.open(path, why)) return false;
        const double rate = double(wav.sample_rate());
        if (rate <= 0.0) {
            why = "no audio";
            return false;
        }
        const double available = double(r->length - offset) / rate;
        if (available < kMinSeconds) {
            why = "shorter than 5 s";
            return false;
        }
        out.path = path;
        out.start_s = double(r->source_offset + offset) / rate;
        out.length_s = std::min(seconds, available);
        return true;
    };
}

DrumSourceProvider session_source_of(QObject* root) {
    if (root == nullptr) return {};
    auto* session = qobject_cast<SessionModel*>(root->property("session").value<QObject*>());
    if (session == nullptr) return {};
    return make_session_source(session->controller(), [session] { return session->engineFolder().toStdString(); });
}

}  // namespace sonora::ui
