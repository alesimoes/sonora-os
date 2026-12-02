// SPDX-License-Identifier: GPL-3.0-or-later
//
// A track's input interface (ADR-0289, session format 32): TrackMix's
// input_unit through SetMix, refused on a MIDI track and for a key the wire
// cannot carry; through the operation codec and the undo window, written
// only when set; and the session file: a version 31 file opens unchanged
// and resaves byte for byte but the version, one that holds the key is
// refused as a version 31 reader would, and a file newer than this build is
// refused whole, naming both versions, before any track is read.
#include "model_test.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/session_file.h"

using namespace model_test;

namespace {

// Alsa_card_unit()'s shape: serial, \x01, bus path.
const std::string kUnit2 = std::string("SER2\x01" "1-4:1.0");

AddTrack midi_track(Ids& ids, const std::string& name) {
    AddTrack op;
    op.track = ids();
    op.playlist = ids();
    op.name = name;
    op.playlist_name = name + ".01";
    op.kind = TrackKind::Midi;
    op.channels = 0;
    return op;
}

struct Rig {
    History h{new_session(settings())};
    AddTrack vox, gtr, keys;
};

int build(Rig& r) {
    Ids ids(r.h.current());
    r.vox = add_track(ids, "Vox");
    CHECK_APPLY(r.h, r.vox);
    r.gtr = add_track(ids, "Gtr");
    CHECK_APPLY(r.h, r.gtr);
    r.keys = midi_track(ids, "Keys");
    CHECK_APPLY(r.h, r.keys);
    return 0;
}

TrackMix mix_of(const History& h, Id track) { return *h.current().mix.find(track); }

int on_interface_2(Rig& r, Id track) {
    TrackMix m = mix_of(r.h, track);
    m.input_unit = kUnit2;
    CHECK_APPLY(r.h, SetMix{m});
    return 0;
}

bool refused_mix(Rig& r, Id track, const std::string& unit, const char* why) {
    TrackMix m = mix_of(r.h, track);
    m.input_unit = unit;
    const Snapshot before = r.h.current();
    std::string error;
    const bool no = !r.h.apply(SetMix{m}, error);
    if (!no || !mentions(error, why)) std::fprintf(stderr, "  said: %s\n", error.c_str());
    return no && mentions(error, why) && r.h.current() == before;
}

int test_set_mix() {
    Rig r;
    if (build(r) != 0) return 1;
    CHECK(mix_of(r.h, r.vox.track).input_unit.empty());
    if (on_interface_2(r, r.vox.track) != 0) return 1;
    CHECK(mix_of(r.h, r.vox.track).input_unit == kUnit2);
    CHECK(mix_of(r.h, r.gtr.track).input_unit.empty());
    CHECK(refused_mix(r, r.keys.track, kUnit2, "only an audio track records from an interface"));
    CHECK(refused_mix(r, r.gtr.track, "a\tb", "no tab"));
    CHECK(refused_mix(r, r.gtr.track, std::string(257, 'k'), "at most 256 bytes"));
    CHECK(refused_mix(r, r.gtr.track, "\xff\xfe", "UTF-8"));
    return 0;
}

int test_codec_and_window() {
    TrackMix m;
    m.track = 7;
    m.input = {3};
    std::string plain, bytes, error;
    CHECK(encode_operation(SetMix{m}, plain, error));
    CHECK(!mentions(plain, "input_unit"));
    m.input_unit = kUnit2;
    CHECK(encode_operation(SetMix{m}, bytes, error));
    CHECK(mentions(bytes, "\"input_unit\""));
    Operation back;
    CHECK(decode_operation(bytes, back, error));
    const auto* s = back.get_if<SetMix>();
    CHECK(s != nullptr && s->mix == m);
    CHECK(decode_operation(plain, back, error));
    CHECK(back.get_if<SetMix>()->mix.input_unit.empty());
    // Empty is said by leaving the key out, never by "".
    std::string empty = bytes;
    const std::size_t at = empty.find("\"input_unit\": \"");
    CHECK(at != std::string::npos);
    const std::size_t close = empty.find('"', at + 15);
    empty.erase(at + 15, close - at - 15);
    CHECK(!decode_operation(empty, back, error));
    CHECK(mentions(error, "written only when it names a unit"));

    Rig r;
    if (build(r) != 0) return 1;
    if (on_interface_2(r, r.gtr.track) != 0) return 1;
    WindowParts parts;
    CHECK(encode_window(r.h, parts, error));
    std::optional<History> window;
    CHECK(decode_window(parts, window, error));
    CHECK(window && window->current() == r.h.current());
    CHECK(window->current().mix.find(r.gtr.track)->input_unit == kUnit2);
    return 0;
}

std::string with_version(std::string text, std::int64_t version) {
    const std::string now = "\"sonora_session\": " + std::to_string(kFormatVersion) + ",";
    const std::size_t at = text.find(now);
    if (at == std::string::npos) return {};
    text.replace(at, now.size(), "\"sonora_session\": " + std::to_string(version) + ",");
    return text;
}

int test_session_file() {
    CHECK(kFormatVersion == 33);
    Rig r;
    if (build(r) != 0) return 1;
    std::string plain, error;
    CHECK(serialize(r.h.current(), WriteInfo{"test", 1}, plain, error));
    CHECK(!mentions(plain, "input_unit"));
    if (on_interface_2(r, r.vox.track) != 0) return 1;
    std::string file;
    CHECK(serialize(r.h.current(), WriteInfo{"test", 1}, file, error));
    CHECK(mentions(file, "\"input_unit\": \"SER2\\u00011-4:1.0\""));
    CHECK(file.find("input_unit") == file.rfind("input_unit"));
    Loaded l;
    LoadError le;
    CHECK(deserialize(file, l, le));
    CHECK(l.file_version == kFormatVersion && l.repairs.empty());
    CHECK(same_document(l.snapshot, r.h.current()));
    CHECK(l.snapshot.mix.find(r.vox.track)->input_unit == kUnit2);
    std::string again;
    CHECK(serialize(l.snapshot, WriteInfo{"test", 1}, again, error) && again == file);

    Loaded nope;
    std::string empty = file;
    const std::string quoted = "\"SER2\\u00011-4:1.0\"";
    CHECK(empty.find(quoted) != std::string::npos);
    empty.replace(empty.find(quoted), quoted.size(), "\"\"");
    CHECK(!deserialize(empty, nope, le));
    CHECK(mentions(le.text(), "written only when it names a unit"));
    return 0;
}

// What a session saved before multi-interface support does on this build.
int test_v31_opens_unchanged() {
    Rig r;
    if (build(r) != 0) return 1;
    std::string current, error;
    CHECK(serialize(r.h.current(), WriteInfo{"test", 1}, current, error));
    const std::string v31 = with_version(current, 31);
    CHECK(!v31.empty());
    Loaded l;
    LoadError le;
    CHECK(deserialize(v31, l, le));
    CHECK(l.file_version == 31 && l.repairs.empty());
    for (const auto& t : l.snapshot.edit->tracks) {
        CHECK(l.snapshot.mix.find(t->id)->input_unit.empty());
    }
    CHECK(same_document(l.snapshot, r.h.current()));
    std::string resaved;
    CHECK(serialize(l.snapshot, WriteInfo{"test", 1}, resaved, error));
    CHECK(resaved == current);

    if (on_interface_2(r, r.vox.track) != 0) return 1;
    std::string file;
    CHECK(serialize(r.h.current(), WriteInfo{"test", 1}, file, error));
    Loaded nope;
    CHECK(!deserialize(with_version(file, 31), nope, le));
    CHECK(mentions(le.text(), "tracks[0] has \"input_unit\", which version 31 does not define"));
    return 0;
}

// A build reads up to its own kFormatVersion and refuses anything newer
// before it reads a track: this is what a version 31 build does with a
// version 32 file, one version on.
int test_newer_refused_loudly() {
    Rig r;
    if (build(r) != 0) return 1;
    if (on_interface_2(r, r.vox.track) != 0) return 1;
    std::string file, error;
    CHECK(serialize(r.h.current(), WriteInfo{"test", 1}, file, error));
    const std::string newer = with_version(file, kFormatVersion + 1);
    CHECK(!newer.empty());
    Loaded l;
    LoadError le;
    CHECK(!deserialize(newer, l, le));
    CHECK(mentions(le.text(), "format version 34, newer than this program, which reads up to "
                              "version 33"));
    CHECK(le.path == "sonora_session");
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
    t(test_set_mix);
    t(test_codec_and_window);
    t(test_session_file);
    t(test_v31_opens_unchanged);
    t(test_newer_refused_loudly);
    if (failed != 0) {
        std::fprintf(stderr, "model_input_unit: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("model_input_unit: %d passed\n", run);
    return 0;
}
