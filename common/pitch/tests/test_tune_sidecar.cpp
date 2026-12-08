// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tune sidecar (ADR-0360 section 6): the text round-trips, and every
// broken file is refused with the field named, because the "remove unused
// audio" scan refuses on a sidecar it cannot read.
#include <string>

#include "sonora/pitch/tune_sidecar.h"
#include "synth.h"

using namespace sonora::pitch;

namespace {

TuneSidecar sample() {
    TuneSidecar s;
    s.original_path = "Audio Files/Vox_01.wav";
    s.original_start = 4800;
    s.original_length = 480000;
    s.notes = "n=0:4800:-900:100:50:100:0;n=4800:9600:-800:100:50:100:0:0:-6:5.5:30:150:300";
    return s;
}

bool refused_with(const std::string& text, const std::string& fragment) {
    TuneSidecar out;
    out.original_path = "untouched";
    std::string why;
    if (read_tune_sidecar(text, out, why)) return false;
    return why.find(fragment) != std::string::npos && out.original_path == "untouched";
}

int test_round_trip() {
    std::string text;
    std::string why;
    CHECK(write_tune_sidecar(sample(), text, why));
    CHECK(text.find("\"schema\": 1") != std::string::npos);
    TuneSidecar back;
    CHECK(read_tune_sidecar(text, back, why));
    CHECK(back.schema == kTuneSidecarSchema);
    CHECK(back.original_path == "Audio Files/Vox_01.wav");
    CHECK(back.original_start == 4800 && back.original_length == 480000);
    CHECK(back.notes == sample().notes);
    CHECK(back.spec.notes.size() == 2);
    CHECK(back.spec.notes[1].vibrato_depth_cents == 30);
    std::string again;
    CHECK(write_tune_sidecar(back, again, why));
    CHECK(again == text);
    return 0;
}

int test_write_refuses_what_read_would() {
    std::string text;
    std::string why;
    TuneSidecar s = sample();
    s.original_path.clear();
    CHECK(!write_tune_sidecar(s, text, why));
    s = sample();
    s.original_length = 0;
    CHECK(!write_tune_sidecar(s, text, why));
    s = sample();
    s.notes = "n=10:5:0:100:50:100:0";
    CHECK(!write_tune_sidecar(s, text, why));
    CHECK(text.empty());
    return 0;
}

int test_read_refusals() {
    const std::string orig = R"("original": {"path": "a.wav", "start": 0, "length": 10})";
    const std::string notes = R"("notes": "n=0:5:0:100:50:100:0")";
    TuneSidecar good;
    std::string why;
    CHECK(read_tune_sidecar("{\"schema\": 1, " + orig + ", " + notes + "}", good, why));
    CHECK(refused_with("not json", "not JSON"));
    CHECK(refused_with("[]", "not a JSON object"));
    CHECK(refused_with("{\"schema\": 2, " + orig + ", " + notes + "}", "schema 2"));
    CHECK(refused_with("{" + orig + ", " + notes + "}", "'schema'"));
    CHECK(refused_with("{\"schema\": 1, " + notes + "}", "'original'"));
    CHECK(refused_with(R"({"schema": 1, "original": {"path": "", "start": 0, "length": 10}, )" +
                           notes + "}",
                       "'path'"));
    CHECK(refused_with(R"({"schema": 1, "original": {"path": "a.wav", "start": -1, "length": 10}, )" +
                           notes + "}",
                       "'start'"));
    CHECK(refused_with(R"({"schema": 1, "original": {"path": "a.wav", "start": 0, "length": 0}, )" +
                           notes + "}",
                       "no frames"));
    CHECK(refused_with("{\"schema\": 1, " + orig + "}", "'notes'"));
    CHECK(refused_with("{\"schema\": 1, " + orig + R"(, "notes": "n=5:1:0:100:50:100:0"})",
                       "empty"));
    return 0;
}

// A hand-edited sidecar must not point the editor, or the unused-audio
// scan, at a file outside the session folder.
int test_path_stays_in_the_session() {
    const std::string notes = R"(, "notes": "n=0:5:0:100:50:100:0"})";
    const auto with = [&](const std::string& path) {
        return R"({"schema": 1, "original": {"path": ")" + path +
               R"(", "start": 0, "length": 10})" + notes;
    };
    for (const char* bad : {"/home/x/take.wav", "../other/Audio Files/take.wav",
                            "Audio Files/../../take.wav", "Audio Files/..", "C:/take.wav",
                            "\\\\server\\take.wav", "Audio Files\\\\..\\\\take.wav"}) {
        CHECK(refused_with(with(bad), "not inside the session folder"));
        TuneSidecar s = sample();
        s.original_path = bad;
        std::string text, why;
        CHECK(!write_tune_sidecar(s, text, why) && text.empty());
    }
    TuneSidecar good;
    std::string why;
    CHECK(read_tune_sidecar(with("Audio Files/..take.wav"), good, why));
    CHECK(tune_sidecar_path_ok("Audio Files/take.wav") && !tune_sidecar_path_ok(""));
    return 0;
}

// Note frames count from `start`; one past `length` belongs to no copy.
int test_notes_inside_the_copy() {
    CHECK(refused_with(R"({"schema": 1, "original": {"path": "a.wav", "start": 100, "length": 10}, "notes": "n=0:11:0:100:50:100:0"})",
                       "past the original's 10 frames"));
    TuneSidecar s = sample();
    s.original_length = 9000;
    std::string text, why;
    CHECK(!write_tune_sidecar(s, text, why) && why.find("9600") != std::string::npos);
    return 0;
}

int test_name() {
    CHECK(tune_sidecar_name("Audio Files/Vox_pitch_03.wav") == "Audio Files/Vox_pitch_03.tune.json");
    CHECK(tune_sidecar_name("take.aif") == "take.aif.tune.json");
    return 0;
}

}  // namespace

int main() {
    if (int r = test_round_trip()) return r;
    if (int r = test_write_refuses_what_read_would()) return r;
    if (int r = test_read_refusals()) return r;
    if (int r = test_path_stays_in_the_session()) return r;
    if (int r = test_notes_inside_the_copy()) return r;
    if (int r = test_name()) return r;
    std::puts("pitch_tune_sidecar ok");
    return 0;
}
