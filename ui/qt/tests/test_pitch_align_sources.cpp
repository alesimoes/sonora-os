// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Pitch editor can align to (ADR-0398 section 4): grid lines counted
// from the region's start, across a tempo change, and another track's onsets.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "pitch_align_sources.h"
#include "sonora/wav_writer.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

AlignSpan span(model::Frames position, model::Frames length) {
    AlignSpan s;
    s.region = 7;
    s.position = position;
    s.length = length;
    return s;
}

int grid_from_the_regions_start() {
    model::SessionSettings settings;  // 120 bpm at 48 kHz: a beat is 24000 frames
    CHECK((grid_places(settings, span(12000, 72000), model::kTicksPerQuarter) ==
           std::vector<uint64_t>{12000, 36000, 60000}));
    CHECK((grid_places(settings, span(24000, 24000), model::kTicksPerQuarter / 2) ==
           std::vector<uint64_t>{0, 12000}));
    CHECK((grid_places(settings, span(0, 24000), model::kTicksPerQuarter / 3) ==
           std::vector<uint64_t>{0, 8000, 16000}));
    CHECK(grid_places(settings, span(0, 24000), 0).empty());
    return 0;
}

int grid_across_a_tempo_change() {
    model::SessionSettings settings;
    model::TempoEntry slower;
    slower.at = 96000;  // bar 2
    slower.bpm = 60.0f;
    settings.tempo.push_back(slower);
    CHECK((grid_places(settings, span(48000, 144000), model::kTicksPerQuarter) ==
           std::vector<uint64_t>{0, 24000, 48000, 96000}));
    return 0;
}

model::Snapshot with_a_drum_track() {
    model::Snapshot s;
    model::Source src;
    src.id = 3;
    src.path = "Audio Files/Kick_01.wav";
    auto pool = std::make_shared<model::SourcePool>();
    pool->sources.push_back(src);
    s.sources = pool;

    model::Region r;
    r.id = 11;
    r.position = 24000;
    r.length = 48000;
    r.channels = {{3, 0}};
    auto playlist = std::make_shared<model::Playlist>();
    playlist->id = 5;
    playlist->regions = {r};
    auto track = std::make_shared<model::TrackEdit>();
    track->id = 4;
    track->name = "Kick";
    track->active_playlist = 5;
    track->playlists = {playlist};
    auto edit = std::make_shared<model::EditState>();
    edit->tracks = {track};
    s.edit = edit;
    return s;
}

int another_tracks_onsets(const std::filesystem::path& dir) {
    // Two hits, 12000 and 36000 frames into the file, over silence.
    std::vector<float> hits(48000, 0.0f);
    for (const std::size_t at : {std::size_t(12000), std::size_t(36000)}) {
        for (std::size_t i = 0; i < 4800; ++i) {
            hits[at + i] = float(0.8 * std::exp(-double(i) / 1200.0) *
                                 std::sin(6.283185307179586 * 200.0 * double(i) / 48000.0));
        }
    }
    WavWriter w;
    CHECK(w.open((dir / "Audio Files/Kick_01.wav").string(), 48000, 1, WavWriter::Format::Float32, 0));
    CHECK(w.write(hits.data(), hits.size()) && w.close());

    const model::Snapshot session = with_a_drum_track();
    const std::vector<AlignChoice> choices = align_choices(session, dir.string(), span(24000, 96000));
    CHECK(!choices.empty() && choices.back().name == "Kick");
    std::vector<uint64_t> places;
    std::string why;
    CHECK(choices.back().find(places, why) && places.size() == 2);
    CHECK(std::llabs(int64_t(places[0]) - 12000) <= 480);
    CHECK(std::llabs(int64_t(places[1]) - 36000) <= 480);

    // The span starts 12000 frames before the region: its hits come later.
    CHECK(align_choices(session, dir.string(), span(12000, 96000)).back().find(places, why));
    CHECK(places.size() == 2 && std::llabs(int64_t(places[0]) - 24000) <= 480);

    // A track with nothing under the vocal is not offered.
    CHECK(align_choices(session, dir.string(), span(200000, 1000)).back().name != "Kick");
    // One whose file went says so when asked.
    std::filesystem::remove(dir / "Audio Files/Kick_01.wav");
    CHECK(!choices.back().find(places, why) && !why.empty());
    return 0;
}

}  // namespace

int main() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "sonora_ui_pitch_align_sources";
    fs::remove_all(dir);
    fs::create_directories(dir / "Audio Files");
    int failed = grid_from_the_regions_start();
    failed += grid_across_a_tempo_change();
    failed += another_tracks_onsets(dir);
    fs::remove_all(dir);
    return failed == 0 ? 0 : 1;
}
