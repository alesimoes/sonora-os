// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0011 Amendment 5 and session format 34: a session saved before the
// colour processors opened at 4x keeps them at off. A file holds only the
// values the operator moved, so the migration writes "off" where Quality is
// not mentioned: on a track, an aux return and the Master, LV2 and VST3. An
// explicit Quality is kept, other plugins are untouched, and a version 34
// file is read as it is.
#include <string>
#include <vector>

#include "model_test.h"
#include "sonora/model/session_file.h"

using namespace model_test;

namespace {

struct Slot {
    PluginFormat format;
    const char* id;
    std::vector<ParamValue> params;
    std::vector<ParamValue> opened;  // what a version 33 file must open with
};

// The VST3 ids are the stereo tape's and the mono saturator's.
std::vector<Slot> slots() {
    return {
        {PluginFormat::Lv2, "urn:sonora:native:tube", {}, {{"quality", 3.0f}}},
        {PluginFormat::Lv2, "urn:sonora:native:saturator-mono", {{"drive", 12.0f}},
         {{"drive", 12.0f}, {"quality", 3.0f}}},
        {PluginFormat::Lv2, "urn:sonora:native:tape", {{"quality", 0.0f}}, {{"quality", 0.0f}}},
        {PluginFormat::Lv2, "urn:sonora:native:mixbus", {{"quality", 1.0f}}, {{"quality", 1.0f}}},
        {PluginFormat::Vst3, "2046504473616C6370744E5361726E53", {}, {{"10", 1.0f}}},
        {PluginFormat::Vst3, "2046504473616C6361734D5361726E53", {{"9", 0.0f}}, {{"9", 0.0f}}},
        // Not a colour processor: nothing is added.
        {PluginFormat::Lv2, "urn:sonora:native:fet", {}, {}},
        {PluginFormat::Lv2, "urn:sonora:native:tubeneural", {}, {}},
    };
}

struct Rig {
    History h{new_session(settings())};
    std::vector<Slot> want = slots();
    std::vector<Id> inserts;
};

AddInsert add_insert(Ids& ids, Id strip, std::uint8_t at, const Slot& s) {
    AddInsert op;
    op.track = strip;
    op.insert = ids();
    op.slot = at;
    op.plugin = PluginRef{s.format, s.id, "Colour", "1"};
    op.params = s.params;
    return op;
}

// The slots spread over a track, an aux return and the Master.
int build(Rig& r) {
    Ids ids(r.h.current());
    const AddTrack track = add_track(ids, "Drums", 2);
    CHECK_APPLY(r.h, track);
    AddBus bus;
    bus.bus = ids();
    bus.name = "Glue";
    CHECK_APPLY(r.h, bus);
    const Id strips[] = {track.track, bus.bus, kMasterOutput};
    for (std::size_t i = 0; i < r.want.size(); ++i) {
        const AddInsert op = add_insert(ids, strips[i % 3], static_cast<std::uint8_t>(i), r.want[i]);
        CHECK_APPLY(r.h, op);
        r.inserts.push_back(op.insert);
    }
    return 0;
}

bool as_version(const std::string& file, int version, Loaded& out) {
    const std::string now = "\"sonora_session\": " + std::to_string(kFormatVersion);
    std::string text = file;
    const std::size_t at = text.find(now);
    if (at == std::string::npos) return false;
    text.replace(at, now.size(), "\"sonora_session\": " + std::to_string(version));
    LoadError e;
    if (deserialize(text, out, e)) return true;
    std::fprintf(stderr, "  %s\n", e.text().c_str());
    return false;
}

int test_older_file_keeps_off() {
    Rig r;
    if (build(r) != 0) return 1;
    std::string file, error;
    CHECK(serialize(r.h.current(), WriteInfo{"test", 1}, file, error));
    Loaded l;
    CHECK(as_version(file, 33, l));
    CHECK(l.file_version == 33 && l.repairs.empty());
    for (std::size_t i = 0; i < r.inserts.size(); ++i) {
        const InsertMix* m = l.snapshot.mix.find_insert(r.inserts[i]);
        CHECK(m != nullptr);
        CHECK(m->params == r.want[i].opened);
    }
    // Saved again it is version 34 and says the same, so it stays at off.
    std::string saved;
    CHECK(serialize(l.snapshot, WriteInfo{"test", 2}, saved, error));
    Loaded again;
    LoadError le;
    CHECK(deserialize(saved, again, le));
    CHECK(again.file_version == kFormatVersion && kFormatVersion >= 34);
    CHECK(same_document(again.snapshot, l.snapshot));
    return 0;
}

int test_current_file_takes_the_new_default() {
    Rig r;
    if (build(r) != 0) return 1;
    std::string file, error;
    CHECK(serialize(r.h.current(), WriteInfo{"test", 1}, file, error));
    Loaded l;
    LoadError le;
    CHECK(deserialize(file, l, le));
    for (std::size_t i = 0; i < r.inserts.size(); ++i) {
        const InsertMix* m = l.snapshot.mix.find_insert(r.inserts[i]);
        CHECK(m != nullptr);
        CHECK(m->params == r.want[i].params);
    }
    return 0;
}

}  // namespace

int main() {
    int failed = test_older_file_keeps_off() + test_current_file_takes_the_new_default();
    if (failed != 0) {
        std::fprintf(stderr, "model_colour_quality: %d of 2 failed\n", failed);
        return 1;
    }
    std::printf("model_colour_quality: ok\n");
    return 0;
}
