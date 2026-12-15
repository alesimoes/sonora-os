// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/agent_import.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

#include "sonora/agent_files.h"
#include "sonora/api/agent_control.h"
#include "sonora/audio_import.h"
#include "sonora/session_files/session_folder.h"

namespace sonora {

namespace fs = std::filesystem;

namespace {

struct Copied {
    std::string stem;      // the file's, or "Import"
    std::string name;      // the copy's file name in "Audio Files/"
    std::string written;   // the copy's absolute path
    ImportResult got;
};

bool refuse(const char* word, const std::string& text, std::string& why) {
    why = std::string(word) + ": " + text;
    return false;
}

// "<stem>.wav", or "<stem> (2).wav" and on: an existing source is never
// written over.
std::string free_name(const fs::path& dir, const std::string& stem) {
    std::error_code ec;
    std::string name = stem + ".wav";
    for (int n = 2; fs::exists(fs::symlink_status(dir / name, ec)); ++n)
        name = stem + " (" + std::to_string(n) + ").wav";
    return name;
}

// Probed, capped, converted into "Audio Files/" under a free name: the copy
// both imports start from. Refused, `why` kAgentPolicy, before a byte is
// written when the file is too big, does not probe, is not mono or stereo,
// or has not `want_channels` (0: any).
bool copy_into_session(const std::string& session_folder, const std::string& src, uint32_t rate,
                       bool takes_in_flight, uint16_t want_channels, Copied& out,
                       std::string& why) {
    if (session_folder.empty())
        return refuse(api::kAgentPolicy, "save the session before importing into it", why);
    if (!fs::path(src).is_absolute())
        return refuse(api::kAgentPolicy, "an import needs an absolute file", why);
    const fs::path audio = fs::path(session_folder) / session_files::kAudioDir;
    why = agent_take_source_refusal(session_folder, (audio / "x.wav").string(), takes_in_flight);
    if (!why.empty()) return false;
    // The cap is read from the file opened here, held open through the
    // probe and the copy, not from a separate stat of the path.
    std::ifstream held(src, std::ios::binary | std::ios::ate);
    if (!held) return refuse(api::kAgentPolicy, "cannot read " + src, why);
    const std::streamoff bytes = held.tellg();
    if (bytes < 0) return refuse(api::kAgentPolicy, "cannot read " + src, why);
    if (static_cast<std::uintmax_t>(bytes) > api::kAgentImportMaxBytes)
        return refuse(api::kAgentPolicy, "import takes files up to 4 GB", why);
    std::error_code ec;
    AudioInfo info;
    std::string probe_why;
    if (!probe_audio(src, info, probe_why)) return refuse(api::kAgentPolicy, probe_why, why);
    if (info.channels < 1 || info.channels > 2)
        return refuse(api::kAgentPolicy, "import takes mono or stereo files", why);
    if (want_channels != 0 && info.channels != want_channels)
        return refuse(api::kAgentPolicy,
                      "a " + std::string(info.channels == 1 ? "mono" : "stereo") +
                          " file does not go on a track of " + std::to_string(want_channels) +
                          " channels",
                      why);
    fs::create_directories(audio, ec);
    if (ec) return refuse(api::kAgentPolicy, "no Audio Files folder: " + ec.message(), why);
    const std::string stem = fs::path(src).stem().string();
    out.stem = stem.empty() ? "Import" : stem;
    out.name = free_name(audio, out.stem);
    const fs::path dest = audio / out.name;
    std::string copy_why;
    if (!import_audio(src, dest.string(), rate, nullptr, nullptr, out.got, copy_why))
        return refuse(api::kAgentPolicy, "import failed: " + copy_why, why);
    out.written = dest.string();
    return true;
}

model::AddSource source_of(const Copied& c, model::Id id) {
    model::AddSource add;
    add.source.id = id;
    add.source.path = std::string(session_files::kAudioDir) + "/" + c.name;
    add.source.channels = c.got.channels;
    add.source.length = c.got.frames;
    add.source.format =
        c.got.floating ? model::AudioFormat::Float32 : model::AudioFormat::Int24;
    add.source.time_reference = c.got.time_reference;
    add.source.kind = model::SourceKind::Imported;
    return add;
}

model::Region region_of(const Copied& c, model::Id id, model::Id source, const std::string& name,
                        uint64_t at) {
    model::Region r;
    r.id = id;
    r.name = name;
    r.position = static_cast<model::Frames>(at);
    r.length = c.got.frames;
    for (std::uint16_t ch = 0; ch < c.got.channels; ++ch)
        r.channels.push_back(model::SourceRef{source, ch});
    return r;
}

// An audio track needs one capture channel per track channel; the default
// mix has one, so a stereo import would be refused without this.
void capture_every_channel(model::AddTrack& t) {
    t.mix.input.clear();
    for (std::uint16_t c = 0; c < t.channels; ++c) t.mix.input.push_back(c);
}

const model::TrackEdit* track_of(const model::Snapshot& s, model::Id id) {
    for (const auto& t : s.edit->tracks)
        if (t->id == id) return t.get();
    return nullptr;
}

}  // namespace

bool agent_import_audio(const std::string& session_folder, const std::string& src,
                        const model::Snapshot& doc, bool takes_in_flight, AgentImport& out,
                        std::string& why) {
    out = AgentImport{};
    Copied c;
    if (!copy_into_session(session_folder, src, doc.settings.sample_rate, takes_in_flight, 0, c,
                           why))
        return false;
    out.written = c.written;
    const model::Id source_id = doc.next_id;
    model::AddTrack track;
    track.track = source_id + 1;
    track.playlist = source_id + 2;
    track.name = c.stem;
    track.channels = c.got.channels;
    capture_every_channel(track);
    model::PlaceRegion place;
    place.playlist = track.playlist;
    place.region = region_of(c, source_id + 3, source_id, track.name, 0);
    out.edit.label = "Import Audio";
    out.edit.ops.emplace_back(source_of(c, source_id));
    out.edit.ops.emplace_back(std::move(track));
    out.edit.ops.emplace_back(std::move(place));
    return true;
}

bool agent_import_file(const std::string& session_folder, const api::AgentImportFile& req,
                       const model::Snapshot& staged, bool takes_in_flight, AgentStagedOps& out,
                       std::string& written, std::string& why) {
    out = AgentStagedOps{};
    written.clear();
    const model::TrackEdit* onto = nullptr;
    if (req.track != 0) {
        onto = track_of(staged, req.track);
        if (onto == nullptr || onto->kind != model::TrackKind::Audio)
            return refuse(api::kAgentPolicy,
                          "track " + std::to_string(req.track) + " is not an audio track of this session",
                          why);
    }
    Copied c;
    // An existing track's width is checked on the probe, before the copy.
    const uint16_t want = onto != nullptr ? onto->channels : 0;
    if (!copy_into_session(session_folder, req.path, staged.settings.sample_rate, takes_in_flight,
                           want, c, why))
        return false;
    written = c.written;
    out.written = c.written;
    const std::string name = req.name.empty() ? c.stem : req.name;
    model::Id next = staged.next_id;
    const model::Id source_id = next++;
    out.ops.emplace_back(source_of(c, source_id));
    model::PlaceRegion place;
    if (onto == nullptr) {
        model::AddTrack track;
        track.track = next++;
        track.playlist = next++;
        track.name = name;
        track.playlist_name = name + ".01";
        track.channels = c.got.channels;
        capture_every_channel(track);
        place.playlist = track.playlist;
        out.ops.emplace_back(std::move(track));
    } else {
        place.playlist = onto->active_playlist;
        // An existing playlist may hold audio the region lands on.
        out.covers = true;
    }
    place.region = region_of(c, next++, source_id, name, req.at);
    place.split_right_id = next++;
    out.ops.emplace_back(std::move(place));
    return true;
}

}  // namespace sonora
