// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/match_track.h"

namespace sonora::model {

MatchTrackOps match_track_ops(const MatchFile& file, const std::function<Id()>& next_id) {
    const std::string name = file.track_name.empty() ? kMatchTrackName : file.track_name;
    MatchTrackOps o;
    o.track.track = next_id();
    o.track.playlist = next_id();
    o.track.name = name;
    o.track.playlist_name = name + ".01";
    o.track.channels = file.channels;
    // The model wants an input per channel; the track plays a file, so which
    // ones is immaterial.
    for (std::uint16_t c = 0; c < file.channels; ++c) o.track.mix.input.push_back(c);

    o.source.source.id = next_id();
    o.source.source.path = file.path;
    o.source.source.channels = file.channels;
    o.source.source.length = file.length;
    // Apply probes the file and refuses another format (mix_assist_service).
    o.source.source.format = file.floating ? AudioFormat::Float32 : AudioFormat::Int24;
    o.source.source.kind = SourceKind::Imported;

    o.region.playlist = o.track.playlist;
    o.region.region.id = next_id();
    o.region.region.name = name;
    o.region.region.position = file.position;
    o.region.region.length = file.length;
    for (std::uint16_t c = 0; c < file.channels; ++c) o.region.region.channels.push_back({o.source.source.id, c});
    return o;
}

}  // namespace sonora::model
