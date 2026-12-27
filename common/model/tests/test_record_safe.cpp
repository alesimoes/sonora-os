// SPDX-License-Identifier: GPL-3.0-or-later
//
// Record Safe (ADR-0245): TrackMix::record_safe through SetMix, refused on a
// MIDI track; the flag through the operation codec, the undo window and the
// session file (format 28, written only on a safe track; an older file opens
// with no track safe and one that claims the key is refused); and the arming
// rule the engine and the fake engine share (may_record_arm).
#include "model_test.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/record_arm.h"
#include "sonora/model/session_file.h"

using namespace model_test;

namespace {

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

// Vox and Gtr (audio), Keys (MIDI).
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

int make_safe(Rig& r, Id track) {
    TrackMix m = mix_of(r.h, track);
    m.record_safe = true;
    CHECK_APPLY(r.h, SetMix{m});
    return 0;
}

int test_default_and_set_mix() {
    Rig r;
    if (build(r) != 0) return 1;
    CHECK(!mix_of(r.h, r.vox.track).record_safe);
    if (make_safe(r, r.vox.track) != 0) return 1;
    CHECK(mix_of(r.h, r.vox.track).record_safe && !mix_of(r.h, r.gtr.track).record_safe);
    // A MIDI track records no audio, so it has nothing to keep safe.
    TrackMix k = mix_of(r.h, r.keys.track);
    k.record_safe = true;
    const Snapshot before = r.h.current();
    std::string error;
    CHECK(!r.h.apply(SetMix{k}, error));
    CHECK(mentions(error, "only an audio track records"));
    CHECK(r.h.current() == before);
    return 0;
}

int test_codec_and_window() {
    TrackMix m;
    m.track = 7;
    m.input = {0};
    m.record_safe = true;
    std::string bytes, error;
    CHECK(encode_operation(SetMix{m}, bytes, error));
    CHECK(mentions(bytes, "\"record_safe\": true"));
    Operation back;
    CHECK(decode_operation(bytes, back, error));
    const auto* s = back.get_if<SetMix>();
    CHECK(s != nullptr && s->mix == m);
    // The key is required on the wire: an older peer's SetMix is not this one.
    std::string old = bytes;
    old.replace(old.find(",\n    \"record_safe\": true"), 25, "");
    CHECK(!decode_operation(old, back, error));

    Rig r;
    if (build(r) != 0) return 1;
    if (make_safe(r, r.gtr.track) != 0) return 1;
    WindowParts parts;
    CHECK(encode_window(r.h, parts, error));
    std::optional<History> window;
    CHECK(decode_window(parts, window, error));
    CHECK(window && window->current() == r.h.current());
    CHECK(window->current().mix.find(r.gtr.track)->record_safe);
    return 0;
}

int test_session_file() {
    Rig r;
    if (build(r) != 0) return 1;
    std::string plain, error;
    CHECK(serialize(r.h.current(), WriteInfo{"test", 1}, plain, error));
    // Off is not written: a file says safe in one way only.
    CHECK(plain.find("record_safe") == std::string::npos);
    if (make_safe(r, r.vox.track) != 0) return 1;
    std::string file;
    CHECK(serialize(r.h.current(), WriteInfo{"test", 1}, file, error));
    CHECK(file.find("\"record_safe\": true") != std::string::npos &&
          file.find("record_safe") == file.rfind("record_safe"));
    Loaded l;
    LoadError le;
    CHECK(deserialize(file, l, le));
    CHECK(l.file_version == kFormatVersion && kFormatVersion >= 28);
    CHECK(same_document(l.snapshot, r.h.current()));
    CHECK(l.snapshot.mix.find(r.vox.track)->record_safe);
    std::string again;
    CHECK(serialize(l.snapshot, WriteInfo{"test", 1}, again, error) && again == file);

    Loaded nope;
    std::string off = file;
    off.replace(off.find("\"record_safe\": true"), 19, "\"record_safe\": false");
    CHECK(!deserialize(off, nope, le));
    CHECK(mentions(le.text(), "written only when the track is record-safe"));

    // A version 27 file has no Record Safe: it opens with no track safe, and
    // one that claims the key is not a version 27 file.
    std::string old = plain;
    old.replace(old.find("\"sonora_session\": 39"), 20, "\"sonora_session\": 27");
    Loaded v27;
    CHECK(deserialize(old, v27, le));
    CHECK(v27.repairs.empty());
    for (const auto& t : v27.snapshot.edit->tracks) {
        CHECK(!v27.snapshot.mix.find(t->id)->record_safe);
    }
    std::string claims = file;
    claims.replace(claims.find("\"sonora_session\": 39"), 20, "\"sonora_session\": 27");
    CHECK(!deserialize(claims, nope, le));
    CHECK(mentions(le.text(), "version 27 does not define"));
    return 0;
}

int test_may_record_arm() {
    Rig r;
    if (build(r) != 0) return 1;
    std::string why;
    CHECK(may_record_arm(r.h.current(), 0, why) && may_record_arm(r.h.current(), 1, why));
    CHECK(!may_record_arm(r.h.current(), 2, why) && mentions(why, "\"Keys\" is a MIDI track"));
    // Past the document's tracks the engine's own tracks record as before.
    CHECK(may_record_arm(r.h.current(), 9, why));
    if (make_safe(r, r.vox.track) != 0) return 1;
    why.clear();
    CHECK(!may_record_arm(r.h.current(), 0, why) && mentions(why, "\"Vox\" is record-safe"));
    CHECK(may_record_arm(r.h.current(), 1, why));
    return 0;
}

// An engine track captures one input: a stereo take lost a side and never
// reached the timeline (2026-12-27 mixer review, item 1).
int test_a_stereo_track_is_refused() {
    Rig r;
    if (build(r) != 0) return 1;
    Ids ids(r.h.current());
    AddTrack a = add_track(ids, "Overheads");
    a.channels = 2;
    a.mix.input = {0, 1};
    CHECK_APPLY(r.h, a);
    std::string why;
    CHECK(!may_record_arm(r.h.current(), 3, why));
    CHECK(mentions(why, "\"Overheads\" is a stereo track") && mentions(why, "mono track"));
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
    t(test_default_and_set_mix);
    t(test_codec_and_window);
    t(test_session_file);
    t(test_may_record_arm);
    t(test_a_stereo_track_is_refused);
    if (failed != 0) {
        std::fprintf(stderr, "model_record_safe: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("model_record_safe: %d passed\n", run);
    return 0;
}
