// SPDX-License-Identifier: GPL-3.0-or-later
//
// ampcab-tone-profile --check (ADR-0072 §3), against fixture cards in a
// scratch directory: the library function itself, no subprocess. Cases: an
// empty library (nothing installed is fresh), a fresh capture, a stale
// capture card, a stale cabinet-IR card, a profile made with another
// stimulus, and a missing profile. Each case also asserts --check never
// writes: the profile file's bytes are unchanged afterwards.
//
// usage: test_analyze_tone_check   (no arguments; uses a scratch directory)
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "sonora/ampcab/capture_card.h"
#include "sonora/ampcab/capture_card_fake.h"
#include "sonora/analyze/tone_profile.h"
#include "sonora/sha256.h"
#include "tone_check.h"

namespace {

namespace fs = std::filesystem;
using namespace sonora::analyze;

int failures = 0;
#define CHECK(cond)                                                                 \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                             \
        }                                                                           \
    } while (0)

struct Lib {
    fs::path root;
    fs::path captures;
    fs::path cards;
    fs::path profiles;

    ToneCheckPaths paths() const { return {captures.string(), cards.string(), profiles.string()}; }
};

std::string slurp(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

void spit(const fs::path& p, const std::string& s) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << s;
}

Lib fresh_lib(const char* name) {
    Lib l;
    l.root = fs::temp_directory_path() / name;
    fs::remove_all(l.root);
    l.captures = l.root / "captures";
    l.cards = l.root / "cards";
    l.profiles = l.captures / "profiles";
    fs::create_directories(l.captures);
    fs::create_directories(l.cards);
    return l;
}

// A complete profile: every band valid, so profile_to_json accepts it.
ToneProfile complete_profile() {
    ToneProfile p;
    p.bands_db.fill(0.0);
    p.valid.fill(true);
    p.crest_db = 12.0;
    p.flatness = 0.5;
    return p;
}

std::string capture_card(const std::string& id) {
    auto c = sonora::ampcab::valid_capture_card();
    c.id = id;
    c.name = "fixture " + id;
    c.file.name = id + ".nam";
    return sonora::ampcab::format_card(c);
}

std::string ir_card(const std::string& id) {
    auto c = sonora::ampcab::valid_ir_card();
    c.id = id;
    c.name = "fixture " + id;
    return sonora::ampcab::format_card(c);
}

// Writes a capture's card, its file and a profile stamped with the cards'
// digests and the given stimulus. Returns the profile's bytes.
std::string install(const Lib& l, const std::string& id, const std::string& card_md, const std::string& ir_id,
                    const std::string& ir_md, const std::string& stimulus) {
    spit(l.cards / (id + ".md"), card_md);
    spit(l.captures / (id + ".nam"), "nam fixture");
    CaptureProfile p;
    p.id = id;
    p.card_sha256 = sonora::sha256_hex(card_md);
    p.ir_id = ir_id;
    p.ir_card_sha256 = ir_id.empty() ? std::string() : sonora::sha256_hex(ir_md);
    p.stimulus = stimulus;
    p.profile = complete_profile();
    std::string text, err;
    CHECK(profile_to_json(p, text, err));
    spit(l.profiles / (id + ".json"), text);
    return text;
}

bool contains(const std::string& s, const std::string& needle) { return s.find(needle) != std::string::npos; }

// The profile's bytes must survive every --check: it never writes.
void check_no_writes(const Lib& l, const std::string& id, const std::string& before) {
    CHECK(slurp(l.profiles / (id + ".json")) == before);
}

void test_empty_dir() {
    const Lib l = fresh_lib("sonora_tone_check_empty");
    std::string err;
    CHECK(check_tone_profiles(l.paths(), {}, err) == 0);
    CHECK(err.empty());
    CHECK(!fs::exists(l.profiles));  // nothing installed, nothing written
}

void test_fresh() {
    const Lib l = fresh_lib("sonora_tone_check_fresh");
    const std::string md = capture_card("fixture-fresh");
    const std::string before = install(l, "fixture-fresh", md, "", "", kToneStimulusId);
    std::string err;
    CHECK(check_tone_profiles(l.paths(), {"fixture-fresh"}, err) == 0);
    CHECK(err.empty());
    check_no_writes(l, "fixture-fresh", before);
}

void test_stale_card() {
    const Lib l = fresh_lib("sonora_tone_check_stale_card");
    const std::string md = capture_card("fixture-chk");
    const std::string before = install(l, "fixture-chk", md, "", "", kToneStimulusId);
    spit(l.cards / "fixture-chk.md", md + "\nedited\n");  // the card changed after its profile
    std::string err;
    CHECK(check_tone_profiles(l.paths(), {"fixture-chk"}, err) == 1);
    CHECK(contains(err, "fixture-chk") && contains(err, "stale"));
    check_no_writes(l, "fixture-chk", before);
}

void test_stale_ir_card() {
    const Lib l = fresh_lib("sonora_tone_check_stale_ir");
    const std::string md = capture_card("fixture-ir-cab");
    const std::string ir = ir_card("fixture-ir");
    const std::string before = install(l, "fixture-ir-cab", md, "fixture-ir", ir, kToneStimulusId);
    spit(l.cards / "fixture-ir.md", ir + "\nedited\n");  // the cabinet IR's card changed
    std::string err;
    CHECK(check_tone_profiles(l.paths(), {"fixture-ir-cab"}, err) == 1);
    CHECK(contains(err, "fixture-ir-cab") && contains(err, "fixture-ir") && contains(err, "IR"));
    check_no_writes(l, "fixture-ir-cab", before);
}

void test_other_stimulus() {
    const Lib l = fresh_lib("sonora_tone_check_stimulus");
    const std::string md = capture_card("fixture-old-stim");
    const std::string before = install(l, "fixture-old-stim", md, "", "", "sonora-tone-stimulus-v0");
    std::string err;
    CHECK(check_tone_profiles(l.paths(), {"fixture-old-stim"}, err) == 1);
    CHECK(contains(err, "fixture-old-stim") && contains(err, "stimulus"));
    check_no_writes(l, "fixture-old-stim", before);
}

void test_missing_profile() {
    const Lib l = fresh_lib("sonora_tone_check_missing");
    spit(l.cards / "fixture-bare.md", capture_card("fixture-bare"));
    spit(l.captures / "fixture-bare.nam", "nam fixture");
    std::string err;
    CHECK(check_tone_profiles(l.paths(), {"fixture-bare"}, err) == 1);
    CHECK(contains(err, "fixture-bare") && contains(err, "missing"));
    CHECK(!fs::exists(l.profiles / "fixture-bare.json"));  // --check never writes
}

}  // namespace

int main() {
    test_empty_dir();
    test_fresh();
    test_stale_card();
    test_stale_ir_card();
    test_other_stimulus();
    test_missing_profile();
    if (failures) {
        std::fprintf(stderr, "analyze_tone_check: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("analyze_tone_check: all cases pass\n");
    return 0;
}
