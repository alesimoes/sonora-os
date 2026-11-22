// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/agent_import.h"

#include <filesystem>
#include <system_error>

#include "sonora/agent_files.h"
#include "sonora/api/agent_control.h"
#include "sonora/audio_import.h"
#include "sonora/session_files/session_folder.h"

namespace sonora {

namespace fs = std::filesystem;

namespace {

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

}  // namespace

bool agent_import_audio(const std::string& session_folder, const std::string& src,
                        const model::Snapshot& doc, bool takes_in_flight, AgentImport& out,
                        std::string& why) {
    out = AgentImport{};
    if (session_folder.empty())
        return refuse(api::kAgentPolicy, "save the session before importing into it", why);
    if (!fs::path(src).is_absolute())
        return refuse(api::kAgentPolicy, "session.import_audio needs an absolute file", why);
    const fs::path audio = fs::path(session_folder) / session_files::kAudioDir;
    why = agent_take_source_refusal(session_folder, (audio / "x.wav").string(), takes_in_flight);
    if (!why.empty()) return false;
    AudioInfo info;
    std::string probe_why;
    if (!probe_audio(src, info, probe_why)) return refuse(api::kAgentPolicy, probe_why, why);
    if (info.channels < 1 || info.channels > 2)
        return refuse(api::kAgentPolicy, "import takes mono or stereo files", why);
    std::error_code ec;
    fs::create_directories(audio, ec);
    if (ec) return refuse(api::kAgentPolicy, "no Audio Files folder: " + ec.message(), why);
    const std::string stem = fs::path(src).stem().string();
    const std::string name = free_name(audio, stem.empty() ? "Import" : stem);
    const fs::path dest = audio / name;
    ImportResult got;
    std::string copy_why;
    if (!import_audio(src, dest.string(), doc.settings.sample_rate, nullptr, nullptr, got, copy_why))
        return refuse(api::kAgentPolicy, "import failed: " + copy_why, why);
    out.written = dest.string();

    const model::Id source_id = doc.next_id;
    model::AddSource add_source;
    add_source.source.id = source_id;
    add_source.source.path = std::string(session_files::kAudioDir) + "/" + name;
    add_source.source.channels = got.channels;
    add_source.source.length = got.frames;
    add_source.source.format = got.floating ? model::AudioFormat::Float32 : model::AudioFormat::Int24;
    add_source.source.time_reference = got.time_reference;
    add_source.source.kind = model::SourceKind::Imported;

    model::AddTrack track;
    track.track = source_id + 1;
    track.playlist = source_id + 2;
    track.name = stem.empty() ? "Import" : stem;
    track.channels = got.channels;

    model::PlaceRegion place;
    place.playlist = track.playlist;
    place.region.id = source_id + 3;
    place.region.name = track.name;
    place.region.length = got.frames;
    for (std::uint16_t c = 0; c < got.channels; ++c)
        place.region.channels.push_back(model::SourceRef{source_id, c});

    out.edit.label = "Import Audio";
    out.edit.ops.emplace_back(std::move(add_source));
    out.edit.ops.emplace_back(std::move(track));
    out.edit.ops.emplace_back(std::move(place));
    return true;
}

}  // namespace sonora
