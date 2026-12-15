// SPDX-License-Identifier: GPL-3.0-or-later
//
// Overlapping groups in the session file (ADR-0287, format 31): a version 30
// file with groups opens unchanged and saves the same bytes but for the
// version; a version 30 file claiming an overlap is refused, as that
// version's reader would; an overlap round-trips at 31; and a file newer
// than this build is refused whole, which is what a version 30 build does
// with a version 31 file.
#include <fstream>
#include <sstream>

#include "model_test.h"
#include "sonora/model/session_file.h"

#ifndef SONORA_MODEL_FIXTURES
#define SONORA_MODEL_FIXTURES "fixtures"
#endif

using namespace model_test;

namespace {

constexpr const char* kV30 = "v30-groups.sonora";

std::string read_fixture(const std::string& name) {
    std::ifstream in(std::string(SONORA_MODEL_FIXTURES) + "/" + name, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

// The fixtures folder as the session folder, for the MIDI regions' files.
struct FixtureFolder : SequenceSource {
    bool read(const std::string& file, std::string& bytes, std::string& why) override {
        bytes = read_fixture(file);
        if (!bytes.empty()) return true;
        why = "the file is not there";
        return false;
    }
};

FixtureFolder g_folder;

// `text` with its one `from` replaced by `to`; empty when `from` is absent.
std::string edit(const std::string& text, const std::string& from, const std::string& to) {
    const std::size_t at = text.find(from);
    if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) return {};
    std::string out = text;
    out.replace(at, from.size(), to);
    return out;
}

const std::string kVersion30 = "\"sonora_session\": 30,";
const std::string kVersion31 = "\"sonora_session\": 31,";
// What a save writes since format 37: the version, and the monitor bus's
// automation mode after its pan law (ADR-0027 §10).
const std::string kVersion37 = "\"sonora_session\": 37,";
const std::string kPanLaw = "\"pan_law_db\": -3.0,";
const std::string kPanLawMode = "\"pan_law_db\": -3.0,\n    \"automation_mode\": \"read\",";
// Vox (Lead Vox, Piano) takes in Keys, which Keys+Bass already holds.
const std::string kVox = "\"members\": [3, 49],";
const std::string kVoxOverlap = "\"members\": [3, 4, 49],";

int test_v30_opens_unchanged() {
    const std::string v30 = read_fixture(kV30);
    CHECK(!v30.empty());
    Loaded l;
    LoadError e;
    if (!deserialize(v30, l, e, &g_folder)) std::fprintf(stderr, "  %s\n", e.text().c_str());
    CHECK(deserialize(v30, l, e, &g_folder));
    CHECK(l.file_version == 30);
    CHECK(l.repairs.empty());
    const auto& groups = l.snapshot.edit->groups;
    CHECK(groups.size() == 2);
    CHECK(groups[0].id == 60 && groups[0].name == "Keys+Bass" && groups[0].relative);
    CHECK((groups[0].members == std::vector<Id>{4, 45}));
    CHECK(groups[1].id == 61 && !groups[1].relative && groups[1].attrs == 3);
    CHECK((groups[1].members == std::vector<Id>{3, 49}));
    // The writer did not change: only the version moves.
    std::string out, error;
    CHECK(serialize(l.snapshot, WriteInfo{l.written_by, l.save_generation}, out, error));
    CHECK(kFormatVersion == 37);
    CHECK(out == edit(edit(v30, kVersion30, kVersion37), kPanLaw, kPanLawMode));
    return 0;
}

int test_v30_overlap_refused() {
    const std::string overlap = edit(read_fixture(kV30), kVox, kVoxOverlap);
    CHECK(!overlap.empty());
    Loaded l;
    LoadError e;
    CHECK(!deserialize(overlap, l, e, &g_folder));
    CHECK(mentions(e.text(), "track 4 is in two groups, which version 30 does not allow"));
    return 0;
}

int test_v31_overlap_round_trip() {
    const std::string v31 = edit(edit(read_fixture(kV30), kVersion30, kVersion31), kVox, kVoxOverlap);
    CHECK(!v31.empty());
    Loaded l;
    LoadError e;
    if (!deserialize(v31, l, e, &g_folder)) std::fprintf(stderr, "  %s\n", e.text().c_str());
    CHECK(deserialize(v31, l, e, &g_folder));
    CHECK((l.snapshot.edit->groups[1].members == std::vector<Id>{3, 4, 49}));
    std::string out, error;
    CHECK(serialize(l.snapshot, WriteInfo{l.written_by, l.save_generation}, out, error));
    CHECK(out == edit(edit(v31, kVersion31, kVersion37), kPanLaw, kPanLawMode));
    // One group naming a track twice is still refused at 31.
    Loaded twice;
    CHECK(!deserialize(edit(v31, kVoxOverlap, "\"members\": [3, 4, 4],"), twice, e, &g_folder));
    CHECK(mentions(e.text(), "listed twice"));
    return 0;
}

// A build reads up to its own kFormatVersion and refuses anything newer
// before it reads a group: a version 30 build given this file says so
// instead of applying groups it would read as one per track.
int test_newer_refused_loudly() {
    const std::string v31 = edit(read_fixture(kV30), kVersion30, kVersion31);
    const std::string newer = edit(v31, kVersion31,
                                   "\"sonora_session\": " + std::to_string(kFormatVersion + 1) + ",");
    CHECK(!newer.empty());
    Loaded l;
    LoadError e;
    CHECK(!deserialize(newer, l, e, &g_folder));
    CHECK(mentions(e.text(), "newer than this program"));
    CHECK(e.path == "sonora_session");
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    int run = 0;
    const auto t = [&](int (*f)()) {
        ++run;
        failed += f();
    };
    t(test_v30_opens_unchanged);
    t(test_v30_overlap_refused);
    t(test_v31_overlap_round_trip);
    t(test_newer_refused_loudly);
    if (failed != 0) {
        std::fprintf(stderr, "model_groups_overlap_file: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("model_groups_overlap_file: %d passed\n", run);
    return 0;
}
