// SPDX-License-Identifier: GPL-3.0-or-later
//
// The path with no separator: browse to hit files, add them as kick and
// snare, save the kit, find it in the list, load its sample as a preview and
// delete it. Synthetic audio only.
#include <filesystem>
#include <string>

#include "check.h"
#include "sonora/audio_file_reader.h"
#include "sonora/drumkit/fakes.h"
#include "sonora/drumkit/kit_file.h"
#include "sonora/drumkit/kit_library.h"
#include "sonora/ui_drum_kit/audio_browser.h"
#include "sonora/ui_drum_kit/clips.h"
#include "sonora/ui_drum_kit/hit_set.h"

using namespace sonora;
namespace dk = sonora::ui_drum_kit;
namespace fs = std::filesystem;
using drumkit::Drum;

int main() {
    const fs::path root = fs::temp_directory_path() / "sonora-ui-drum-kit-files";
    fs::remove_all(root);
    const std::string hits = (root / "hits").string();
    fs::create_directories(hits);
    const std::string kick = (fs::path(hits) / "kick.wav").string();
    const std::string snare = (fs::path(hits) / "snare.wav").string();
    std::string why;
    CHECK(dk::write_sample_clip(drumkit::fake_kit(), Drum::Kick, kick, why));
    CHECK(dk::write_sample_clip(drumkit::fake_kit(), Drum::Snare, snare, why));

    dk::AudioBrowser browser;
    browser.go(hits + "/not-there");
    CHECK(browser.folder() == hits);
    CHECK(browser.entries().size() == 2 && browser.entries()[0].name == "kick.wav");
    browser.up();
    CHECK(browser.folder() == root.string());
    CHECK(browser.entries().size() == 1 && browser.entries()[0].folder);

    dk::HitSet set;
    CHECK(set.add(Drum::Kick, kick, why));
    CHECK(!set.add(Drum::Kick, kick, why) && !why.empty());
    CHECK(!set.add(Drum::Snare, hits + "/missing.wav", why));
    CHECK(set.add(Drum::Snare, snare, why) && set.add(Drum::MidTom, snare, why));
    drumkit::DrumKit kit;
    std::string changes;
    CHECK(set.build("Room kit", kit, changes, why));
    CHECK(drumkit::kit_info(kit).kick.samples == 1);
    CHECK(drumkit::kit_info(kit).snare.samples == 1 && drumkit::kit_info(kit).mid_tom.samples == 1);

    const drumkit::KitFolders folders{(root / "kits").string(), {}};
    std::string path;
    bool taken = false;
    CHECK(drumkit::save_kit(folders, kit, false, path, taken, why));
    CHECK(!drumkit::save_kit(folders, kit, false, path, taken, why) && taken);
    const auto list = drumkit::list_kits(folders);
    CHECK(list.size() == 1 && list[0].info.name == "Room kit" && list[0].problem.empty());

    drumkit::DrumKit back;
    CHECK(drumkit::read_kit(list[0].path, back, why));
    const std::string clip = dk::new_clip_path((root / "work").string());
    CHECK(dk::write_sample_clip(back, Drum::Snare, clip, why));
    const std::string song_clip = dk::new_clip_path((root / "work").string());
    CHECK(dk::write_song_clip(clip, 0, 2.0, song_clip, why));
    AudioFileReader r;
    CHECK(r.open(song_clip, why) && r.frames() > 0);
    CHECK(drumkit::remove_kit(folders, list[0].path, why));
    CHECK(drumkit::list_kits(folders).empty());

    set.remove(Drum::Kick, 0);
    set.remove(Drum::Snare, 0);
    set.remove(Drum::MidTom, 0);
    CHECK(set.empty() && !set.build("Empty", kit, changes, why));
    fs::remove_all(root);
    return failures == 0 ? 0 : 1;
}
