// SPDX-License-Identifier: GPL-3.0-or-later
// The raw take: which track is offered, and that a muted DI is read on the
// session's timeline, from the channel its region plays (ADR-0413 section 3).
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <thread>
#include <vector>

#include "root_test_support.h"
#include "sonora/ui_root_notes/root_finder.h"
#include "sonora/ui_root_notes/root_take.h"
#include "sonora/wav_writer.h"

using namespace sonora;
using namespace sonora::ui_root_notes;

namespace {

int the_di_is_offered() {
    const std::vector<TakeTrack> tracks = {{1, "Dirty"}, {2, "Guit L"}, {3, "Guit R DI"}, {4, "guit l di"}, {5, "Audio 1"}};
    CHECK(suggested_track(tracks, 2, "Guit L") == 3);        // its own DI
    CHECK(suggested_track(tracks, 5, "Solo") == 2);          // any DI
    CHECK(suggested_track({{1, "Dirty"}, {2, "Guit L"}}, 2, "Guit L") == 1);   // "Dirty" is no DI
    CHECK(suggested_track({}, 2, "Guit L") == -1);
    return 0;
}

struct Folder {
    std::filesystem::path path = std::filesystem::temp_directory_path() / "sonora-root-take-test";
    Folder() {
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path / "Audio Files");
    }
    ~Folder() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

bool write(const Folder& f, const std::string& name, std::uint32_t rate, std::uint16_t channels, const std::vector<float>& x) {
    WavWriter w;
    return w.open((f.path / name).string(), rate, channels, WavWriter::Format::Float32, 0) &&
           w.write(x.data(), x.size() / channels) && w.close();
}

int a_muted_di_is_read_in_place() {
    Folder folder;
    // Left counts up, right is wrong on purpose.
    std::vector<float> x;
    for (int i = 0; i < 4000; ++i) {
        x.push_back(-1.0f);
        x.push_back(float(i) / 8000.0f);
    }
    CHECK(write(folder, "Audio Files/di.wav", 48000, 2, x));
    test::Session s;
    const model::Id di = s.track("Guit L DI");
    const model::Id src = s.source("Audio Files/di.wav", 2, 4000);
    CHECK(s.region(di, {src, 1}, 1000, 500, 2000) != 0);
    model::SetMix mix;
    for (const model::TrackMix& m : s.now().mix.tracks)
        if (m.track == di) mix.mix = m;
    mix.mix.mute = true;
    CHECK(s.apply(mix));
    CHECK(take_tracks(s.now()).size() == 1);

    Take take;
    std::string why;
    CHECK(plan_take(s.now(), folder.path.string(), di, take, why));
    CHECK(take.length == 3000 && take.rate == 48000);
    std::vector<float> mono;
    CHECK(read_take(take, mono, why));
    CHECK(mono.size() == 3000 && mono[999] == 0.0f);
    CHECK(mono[1000] == 500.0f / 8000.0f && mono[2999] == 2499.0f / 8000.0f);
    CHECK(!plan_take(s.now(), folder.path.string(), 9999, take, why) && !why.empty());
    return 0;
}

int refusals_say_why() {
    Folder folder;
    CHECK(write(folder, "Audio Files/other.wav", 44100, 1, std::vector<float>(1000, 0.1f)));
    test::Session s;
    const model::Id di = s.track("DI");
    CHECK(s.region(di, {s.source("Audio Files/other.wav", 1, 1000), 0}, 0, 0, 1000) != 0);
    Take take;
    std::string why;
    std::vector<float> mono;
    CHECK(plan_take(s.now(), folder.path.string(), di, take, why));
    CHECK(!read_take(take, mono, why) && why.find("sample rate") != std::string::npos);
    take.clips[0].wav = (folder.path / "gone.wav").string();
    CHECK(!read_take(take, mono, why) && why.find("gone.wav") != std::string::npos);
    return 0;
}

// The real finder end to end: file to notes, on its thread.
int the_finder_hears_a_note() {
    Folder folder;
    std::vector<float> x(96000);
    for (std::size_t i = 0; i < x.size(); ++i)
        for (int k = 1; k <= 5; ++k) x[i] += float(0.2 / k * std::sin(2.0 * 3.14159265358979 * 82.407 * k * double(i) / 48000.0));
    CHECK(write(folder, "Audio Files/e.wav", 48000, 1, x));
    test::Session s;
    const model::Id di = s.track("DI");
    CHECK(s.region(di, {s.source("Audio Files/e.wav", 1, 96000), 0}, 48000, 0, 96000) != 0);
    Take take;
    std::string why;
    CHECK(plan_take(s.now(), folder.path.string(), di, take, why));
    const auto finder = make_root_finder();
    finder->start(take);
    int percent = 0;
    FindOutcome o;
    while (!finder->poll(percent, o)) std::this_thread::yield();   // ends when the thread does
    CHECK(o.kind == FindOutcome::Kind::Found && o.notes.size() == 1);
    CHECK(std::fabs(o.notes[0].hz - 82.407) < 0.8);
    CHECK(std::llabs(o.notes[0].start - 48000) < 2400);
    CHECK(!finder->poll(percent, o));   // told once
    return 0;
}

}  // namespace

int main() {
    return the_di_is_offered() + a_muted_di_is_read_in_place() + refusals_say_why() + the_finder_hears_a_note();
}
