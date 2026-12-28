// SPDX-License-Identifier: GPL-3.0-or-later
//
// The .askit file (ADR-0400 section 3): the audio comes back bit for bit, a
// kit with one hit per drum is a whole kit, and every cap and every damaged
// file is refused with a sentence, never clamped.
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <string>

#include "check.h"
#include "sonora/drumkit/fakes.h"
#include "sonora/drumkit/kit_file.h"

using namespace sonora::drumkit;

namespace {

bool same_bits(const std::vector<float>& a, const std::vector<float>& b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0;
}

void same_kit(const DrumKit& a, const DrumKit& b) {
    CHECK(a.name == b.name && a.source_note == b.source_note && a.channels == b.channels);
    CHECK(a.samples.size() == b.samples.size());
    for (std::size_t i = 0; i < a.samples.size(); ++i) {
        const Sample &x = a.samples[i], &y = b.samples[i];
        CHECK(x.drum == y.drum && x.layer == y.layer && x.round_robin == y.round_robin);
        CHECK(x.anchor_frame == y.anchor_frame && x.gain_db == y.gain_db && x.level_db == y.level_db);
        CHECK(x.composite == y.composite && x.hits_averaged == y.hits_averaged);
        CHECK(same_bits(x.audio, y.audio));
    }
}

std::string encoded(const DrumKit& kit) {
    std::string bytes, error;
    CHECK(encode_kit(kit, bytes, error));
    return bytes;
}

void round_trips() {
    DrumKit kit = fake_layered_kit();
    kit.samples[0].anchor_frame = 24.37f;
    kit.samples[0].gain_db = -1.5f;
    kit.samples[1].composite = true;
    kit.samples[1].hits_averaged = 14;
    // The values a float conversion would lose.
    kit.samples[0].audio[0] = -0.0f;
    kit.samples[0].audio[1] = std::numeric_limits<float>::denorm_min();
    kit.samples[0].audio[2] = 1.25f;
    for (const DrumKit& k : {kit, fake_kit(1), fake_kit(2), fake_full_kit()}) {
        DrumKit back;
        std::string error;
        CHECK(decode_kit(encoded(k), back, error));
        same_kit(k, back);
    }
    const KitInfo one = kit_info(fake_kit());
    CHECK(one.kick.samples == 1 && one.kick.layers == 1 && !one.kick.composite && one.snare.samples == 1);
    const KitInfo many = kit_info(kit);
    CHECK(many.kick.layers == 2 && many.kick.composite && many.snare.layers == 1 && many.snare.samples == 3);
    const KitInfo full = kit_info(fake_full_kit());
    for (const Drum d : kAllDrums) CHECK(full.piece(d).samples == 1 && one.piece(d).samples == (is_tom(d) ? 0u : 1u));
}

// Sessions and kit files hold these: a drum is only ever added at the end.
void the_drums_are_append_only() {
    CHECK(static_cast<int>(Drum::Kick) == 0 && static_cast<int>(Drum::Snare) == 1);
    CHECK(static_cast<int>(Drum::HighTom) == 2 && static_cast<int>(Drum::MidTom) == 3);
    CHECK(static_cast<int>(Drum::FloorTom) == 4);
    for (const char* word : {"kick", "snare", "high_tom", "mid_tom", "floor_tom"}) {
        Drum d = Drum::Kick;
        CHECK(drum_from_word(word, d) && std::string(drum_word(d)) == word);
    }
    Drum d = Drum::Snare;
    CHECK(!drum_from_word("cowbell", d) && d == Drum::Snare);
}

void files() {
    const std::string dir = test_folder("sonora_drumkit_contract");
    const std::string path = dir + "/deeper/one.askit";
    std::string error;
    CHECK(write_kit(path, fake_layered_kit(), error));
    CHECK(write_kit(path, fake_kit(2), error));  // replaces it whole
    DrumKit back;
    CHECK(read_kit(path, back, error));
    same_kit(fake_kit(2), back);
    KitInfo info;
    CHECK(read_kit_info(path, info, error));
    CHECK(info.name == "Test kit" && info.channels == 2 && info.snare.samples == 1);
    std::size_t count = 0;
    for (const auto& e : std::filesystem::directory_iterator(dir + "/deeper")) count += e.is_regular_file() ? 1 : 0;
    CHECK(count == 1);  // no temporary left

    // A refused kit leaves the file that was there.
    DrumKit bad = fake_kit();
    bad.name.clear();
    CHECK(!write_kit(path, bad, error) && !error.empty());
    CHECK(read_kit(path, back, error));
    error.clear();
    CHECK(!read_kit(dir + "/none.askit", back, error) && !error.empty());
    std::filesystem::remove_all(dir);
}

void refuses_kits() {
    const struct {
        const char* what;
        std::function<void(DrumKit&)> spoil;
    } cases[] = {
        {"no name", [](DrumKit& k) { k.name.clear(); }},
        {"long name", [](DrumKit& k) { k.name.assign(kMaxNameBytes + 1, 'a'); }},
        {"control character", [](DrumKit& k) { k.name = "a\nb"; }},
        {"broken utf-8", [](DrumKit& k) { k.source_note = "\xC3"; }},
        {"no samples", [](DrumKit& k) { k.samples.clear(); }},
        {"three channels", [](DrumKit& k) { k.channels = 3; }},
        {"no audio", [](DrumKit& k) { k.samples[0].audio.clear(); }},
        {"too long", [](DrumKit& k) { k.samples[0].audio.resize(kMaxSampleFrames + 1); }},
        {"NaN", [](DrumKit& k) { k.samples[0].audio[5] = std::numeric_limits<float>::quiet_NaN(); }},
        {"infinite", [](DrumKit& k) { k.samples[0].audio[5] = std::numeric_limits<float>::infinity(); }},
        {"lead over the look-ahead", [](DrumKit& k) { k.samples[0].anchor_frame = kMaxLeadFrames + 1.0f; }},
        {"NaN anchor", [](DrumKit& k) { k.samples[0].anchor_frame = std::nanf(""); }},
        {"anchor after the end", [](DrumKit& k) { k.samples[0].audio.resize(10); }},
        {"same place twice", [](DrumKit& k) { k.samples.push_back(k.samples[0]); }},
        {"gap in the takes", [](DrumKit& k) { k.samples[0].round_robin = 1; }},
        {"gap in the layers", [](DrumKit& k) { k.samples[0].layer = 1; }},
        {"layer out of range", [](DrumKit& k) { k.samples[0].layer = kMaxLayers; }},
        {"composite of one hit", [](DrumKit& k) { k.samples[0].composite = true; }},
        {"average not called composite", [](DrumKit& k) { k.samples[0].hits_averaged = 3; }},
    };
    for (const auto& c : cases) {
        DrumKit k = fake_kit();
        c.spoil(k);
        std::string bytes, error;
        if (encode_kit(k, bytes, error) || error.empty()) {
            std::printf("FAIL accepted: %s\n", c.what);
            std::exit(1);
        }
    }
}

void refused(const std::string& bytes, const char* what) {
    DrumKit kit;
    kit.name = "untouched";
    std::string error;
    if (decode_kit(bytes, kit, error) || error.empty() || kit.name != "untouched") {
        std::printf("FAIL accepted: %s\n", what);
        std::exit(1);
    }
}

// Same length, so the sizes stay right and only the text is wrong.
std::string swapped(std::string bytes, const std::string& from, const std::string& to) {
    const std::size_t at = bytes.find(from);
    CHECK(at != std::string::npos && from.size() == to.size());
    return bytes.replace(at, from.size(), to);
}

void refuses_files() {
    const std::string good = encoded(fake_kit());
    refused("", "empty");
    refused("RIFF", "four bytes");
    refused(std::string(4096, '\0'), "zeros");
    for (std::size_t cut : {std::size_t{1}, std::size_t{4}, std::size_t{1000}, good.size() / 2, good.size() - 13}) {
        refused(good.substr(0, good.size() - cut), "cut short");
    }
    refused(good + "x", "bytes after the end");
    refused(swapped(good, "sonora.drum_kit/1", "sonora.drum_kit/9"), "another schema");
    refused(swapped(good, "\"gain_db\"", "\"gain_xx\""), "a field of another name");
    refused(swapped(good, "\"frames\": 9600", "\"frames\": 9601"), "audio and description disagree");
    refused(swapped(good, "\"frames\": 9600", "\"frames\": 9e99"), "a length that is not an integer");
    refused(swapped(good, "\"drum\": \"kick\"", "\"drum\": \"tomm\""), "another drum");
    refused(swapped(good, "askt", "junk"), "a plain audio file");

    // A chunk that claims more than the file holds, up to the largest claim.
    std::string huge = good;
    const std::size_t at = huge.find("data");
    for (int i = 0; i < 4; ++i) huge[at + 4 + static_cast<std::size_t>(i)] = '\xFF';
    refused(huge, "a chunk larger than the file");

    std::string rate = good;
    rate[24] = 0x44;  // 44100 Hz, little endian AC44
    rate[25] = '\xAC';
    refused(rate, "another sample rate");

    // Any one byte wrong: refused or read, but never a crash or a bad kit.
    const std::size_t head = good.find("data") + 8;
    for (std::size_t i = 0; i < head; ++i) {
        std::string b = good;
        b[i] = static_cast<char>(b[i] ^ 0x15);
        DrumKit kit;
        std::string error, sentence;
        if (decode_kit(b, kit, error)) CHECK(check_kit(kit, sentence));
        else CHECK(!error.empty());
    }
}

}  // namespace

int main() {
    the_drums_are_append_only();
    round_trips();
    files();
    refuses_kits();
    refuses_files();
    std::printf("dsp_drumkit_contract: ok\n");
    return 0;
}
