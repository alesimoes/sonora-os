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
    CHECK(resolve_take(dir, "Audio Files/Vox_pitch_01.wav", 7, 4800, t, why));
    CHECK(t.tuned && t.path == s.original_path && t.start == 200 && t.length == 9600);
    CHECK(t.saved.size() == 1 && t.saved[0].target_cents == -900);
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
    failed += test_untrusted_lists_are_refused(dir.string());
    fs::remove_all(dir);
    if (failed == 0) std::printf("ui_pitch_take: ok\n");
    return failed == 0 ? 0 : 1;
}
