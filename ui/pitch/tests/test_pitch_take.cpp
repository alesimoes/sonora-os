// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reopening a tuned region: the original and the saved notes come back from
// the edit list beside the copy, and an unreadable one is refused instead of
// tuning the tuned audio.
#include <filesystem>
#include <fstream>

#include "sonora/pitch/tune_sidecar.h"
#include "sonora/ui_pitch/take_source.h"

#include "pitch_test_support.h"

using namespace sonora;
using namespace sonora::ui_pitch;

namespace fs = std::filesystem;

namespace {

void write(const fs::path& path, const std::string& text) {
    std::ofstream(path, std::ios::binary) << text;
}

int test_a_take_is_itself(const std::string& dir) {
    TakeSource t;
    std::string why;
    CHECK(resolve_take(dir, "Audio Files/Vox_01.wav", 100, 4800, t, why));
    CHECK(t.path == "Audio Files/Vox_01.wav" && t.start == 100 && t.length == 4800);
    CHECK(!t.tuned && t.saved.empty() && !is_tuned_source(dir, t.path));
    return 0;
}

int test_a_tuned_copy_opens_its_original(const std::string& dir) {
    pitch::TuneSidecar s;
    s.original_path = "Audio Files/Vox_01.wav";
    s.original_start = 200;
    s.original_length = 9600;
    s.notes = "n=0:4800:-900:100:50:100:0";
    std::string text, why;
    CHECK(pitch::write_tune_sidecar(s, text, why));
    write(fs::path(dir) / "Audio Files/Vox_pitch_01.tune.json", text);
    TakeSource t;
    CHECK(is_tuned_source(dir, "Audio Files/Vox_pitch_01.wav"));
    CHECK(resolve_take(dir, "Audio Files/Vox_pitch_01.wav", 0, 9600, t, why));
    CHECK(t.tuned && t.path == s.original_path && t.start == 200 && t.length == 9600);
    CHECK(t.saved.size() == 1 && t.saved[0].target_cents == -900);
    CHECK(t.saved[0].start == 0 && t.saved[0].end == 4800);
    return 0;
}

// After the Apply the region is trimmed or split: it plays copy frames from
// its source_offset, so the original is read from start + offset and the
// saved notes move back by the offset (ADR-0360 section 6).
int test_a_trimmed_tuned_region_reads_its_part(const std::string& dir) {
    pitch::TuneSidecar s;
    s.original_path = "Audio Files/Vox_01.wav";
    s.original_start = 200;
    s.original_length = 9600;
    s.notes = "n=1000:3000:-900:100:50:100:0;n=3000:6000:-700:100:50:100:0;"
              "n=7000:9000:-500:100:50:100:0";
    std::string text, why;
    CHECK(pitch::write_tune_sidecar(s, text, why));
    write(fs::path(dir) / "Audio Files/Vox_pitch_02.tune.json", text);
    TakeSource t;
    // The right half of a split at copy frame 2000, 5000 frames long.
    CHECK(resolve_take(dir, "Audio Files/Vox_pitch_02.wav", 2000, 5000, t, why));
    CHECK(t.start == 2200 && t.length == 5000);
    CHECK(t.saved.size() == 2);
    CHECK(t.saved[0].start == 0 && t.saved[0].end == 1000 && t.saved[0].target_cents == -900);
    CHECK(t.saved[1].start == 1000 && t.saved[1].end == 4000 && t.saved[1].target_cents == -700);
    // Past the copy's end the frames are not the original's any more.
    CHECK(!resolve_take(dir, "Audio Files/Vox_pitch_02.wav", 5000, 5000, t, why));
    CHECK(why.find("past the end") != std::string::npos);
    return 0;
}

// Moves in time (ADR-0398) survive a trim where they can; at the trim's edge
// and across it they are dropped, and the list stays one the engine accepts.
int test_a_trim_keeps_the_moves_it_can(const std::string& dir) {
    pitch::TuneSidecar s;
    s.original_path = "Audio Files/Vox_01.wav";
    s.original_length = 9600;
    const std::string plain = ":-900:100:50:100:0:0:0:0:0:0:0:";
    s.notes = "n=1000:3000" + plain + "100:200;n=3500:6000" + plain + "300:-100;n=7000:9000" + plain +
              "-500:0";
    std::string text, why;
    CHECK(pitch::write_tune_sidecar(s, text, why));
    write(fs::path(dir) / "Audio Files/Vox_pitch_03.tune.json", text);
    TakeSource t;
    CHECK(resolve_take(dir, "Audio Files/Vox_pitch_03.wav", 2000, 5500, t, why));
    CHECK(t.saved.size() == 3);
    CHECK(t.saved[0].move_start == 0 && t.saved[0].move_end == 200);
    CHECK(t.saved[1].move_start == 300 && t.saved[1].move_end == -100);
    api::TuneSpec spec;
    spec.notes = t.saved;
    CHECK(api::validate_tune_spec(spec, why) && api::tune_notes_fit(spec, 5500, why));
    return 0;
}

int test_untrusted_lists_are_refused(const std::string& dir) {
    TakeSource t;
    t.path = "untouched";
    std::string why;
    write(fs::path(dir) / "Audio Files/Bad_pitch_01.tune.json", "{ not json");
    CHECK(!resolve_take(dir, "Audio Files/Bad_pitch_01.wav", 0, 4800, t, why));
    CHECK(why.find("Bad_pitch_01.tune.json cannot be read") != std::string::npos);
    CHECK(t.path == "untouched");

    pitch::TuneSidecar s;
    s.original_path = "Audio Files/Gone_01.wav";
    s.original_length = 4800;
    s.notes = "n=0:4800:-900:100:50:100:0";
    std::string text;
    CHECK(pitch::write_tune_sidecar(s, text, why));
    write(fs::path(dir) / "Audio Files/Lost_pitch_01.tune.json", text);
    CHECK(!resolve_take(dir, "Audio Files/Lost_pitch_01.wav", 0, 4800, t, why));
    CHECK(why.find("Gone_01.wav") != std::string::npos);
    return 0;
}

}  // namespace

int main() {
    const fs::path dir = fs::temp_directory_path() / "sonora_ui_pitch_take";
    fs::remove_all(dir);
    fs::create_directories(dir / "Audio Files");
    write(dir / "Audio Files/Vox_01.wav", "audio");
    int failed = 0;
    failed += test_a_take_is_itself(dir.string());
    failed += test_a_tuned_copy_opens_its_original(dir.string());
    failed += test_a_trimmed_tuned_region_reads_its_part(dir.string());
    failed += test_a_trim_keeps_the_moves_it_can(dir.string());
    failed += test_untrusted_lists_are_refused(dir.string());
    fs::remove_all(dir);
    if (failed == 0) std::printf("ui_pitch_take: ok\n");
    return failed == 0 ? 0 : 1;
}
