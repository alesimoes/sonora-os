// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session key (ADR-0247): its text, typed and canonical; the field
// through SetSettings; the operation codec and the undo window; the
// session file (format 29, written only when set; a version 28 file opens with
// no key and one that claims it is refused); and the operation that moves
// every Sonora Tuner's Key and Scale with it.
#include "model_test.h"
#include "sonora/model/key_follow.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/session_file.h"

using namespace model_test;

namespace {

SessionKey key(const char* text) {
    SessionKey k;
    std::string why;
    if (!parse_session_key(text, k, why)) std::fprintf(stderr, "  %s\n", why.c_str());
    return k;
}

int test_text() {
    CHECK(session_key_text(key("A minor")) == "A minor");
    CHECK(session_key_text(key("  a MIN ")) == "A minor");
    CHECK(session_key_text(key("Bb major")) == "A# major");
    CHECK(session_key_text(key("F#m")) == "F# minor");
    CHECK(session_key_text(key("B")) == "B major");
    CHECK(session_key_text(key("Cb")) == "B major");
    CHECK(session_key_text(key("E# minor")) == "F minor");
    CHECK(!key("none").set && !key("").set);
    SessionKey k = key("D minor");
    std::string why;
    CHECK(!parse_session_key("H major", k, why) && mentions(why, "is not a key"));
    CHECK(!parse_session_key("C dorian", k, why));
    CHECK(session_key_text(k) == "D minor");   // a refusal leaves it alone
    // The analysis' figures (ADR-0066 §4): tonic 0..11 and the mode.
    CHECK(session_key_text(key_from_analysis(9, true)) == "A minor");
    CHECK(!key_from_analysis(12, false).set && !key_from_analysis(-1, true).set);
    // Only the canonical spelling is read from a file or the wire.
    CHECK(read_canonical_key("C# major", k) && k == key("Db"));
    CHECK(!read_canonical_key("Db major", k) && !read_canonical_key("a minor", k) &&
          !read_canonical_key("", k));
    return 0;
}

int test_settings() {
    History h{new_session(settings())};
    CHECK(!h.current().settings.key.set);
    SetSettings set{h.current().settings};
    set.settings.key = key("G major");
    CHECK_APPLY(h, set);
    CHECK(h.current().settings.key == key("G major"));
    // A setting, as the tempo map is: outside edit undo (History::undo).
    CHECK(!h.can_undo());
    // An unset key has no tonic: two spellings of "none" would differ.
    SetSettings bad{h.current().settings};
    bad.settings.key = SessionKey{false, 4, KeyMode::Minor};
    std::string error;
    CHECK(!h.apply(bad, error) && mentions(error, "key"));
    bad.settings.key = SessionKey{true, 12, KeyMode::Major};
    CHECK(!h.apply(bad, error) && mentions(error, "tonic"));
    return 0;
}

int test_codec_and_window() {
    SessionSettings s = settings();
    s.key = key("C# minor");
    std::string bytes, error;
    CHECK(encode_operation(SetSettings{s}, bytes, error));
    CHECK(mentions(bytes, "\"key\": \"C# minor\""));
    Operation back;
    CHECK(decode_operation(bytes, back, error));
    const auto* got = back.get_if<SetSettings>();
    CHECK(got != nullptr && got->settings == s);
    // No key is no "key" at all, and a key spelled another way is refused.
    std::string plain;
    CHECK(encode_operation(SetSettings{settings()}, plain, error) && !mentions(plain, "\"key\""));
    CHECK(decode_operation(plain, back, error) && !back.get_if<SetSettings>()->settings.key.set);
    std::string flat = bytes;
    flat.replace(flat.find("C# minor"), 8, "Db minor");
    CHECK(!decode_operation(flat, back, error) && mentions(error, "settings.key"));

    History h{new_session(settings())};
    CHECK_APPLY(h, SetSettings{s});
    WindowParts parts;
    CHECK(encode_window(h, parts, error));
    std::optional<History> window;
    CHECK(decode_window(parts, window, error));
    CHECK(window && window->current() == h.current());
    CHECK(window->current().settings.key == s.key);
    return 0;
}

int test_session_file() {
    History h{new_session(settings())};
    std::string plain, error;
    CHECK(serialize(h.current(), WriteInfo{"test", 1}, plain, error));
    CHECK(plain.find("\"key\"") == std::string::npos);
    SetSettings set{h.current().settings};
    set.settings.key = key("E minor");
    CHECK_APPLY(h, set);
    std::string file;
    CHECK(serialize(h.current(), WriteInfo{"test", 1}, file, error));
    CHECK(mentions(file, "\"key\": \"E minor\""));
    Loaded l;
    LoadError le;
    CHECK(deserialize(file, l, le));
    CHECK(l.file_version == kFormatVersion && kFormatVersion >= 29);
    CHECK(same_document(l.snapshot, h.current()));
    CHECK(l.snapshot.settings.key == key("E minor"));
    std::string again;
    CHECK(serialize(l.snapshot, WriteInfo{"test", 1}, again, error) && again == file);

    Loaded nope;
    std::string lower = file;
    lower.replace(lower.find("\"E minor\""), 9, "\"e minor\"");
    CHECK(!deserialize(lower, nope, le) && mentions(le.text(), "key"));

    // Migration: a version 28 file has no key and opens with none; one that
    // claims a key is not a version 28 file.
    std::string old = plain;
    old.replace(old.find("\"sonora_session\": 32"), 20, "\"sonora_session\": 28");
    Loaded v28;
    CHECK(deserialize(old, v28, le));
    CHECK(v28.file_version == 28 && v28.repairs.empty() && !v28.snapshot.settings.key.set);
    std::string claims = file;
    claims.replace(claims.find("\"sonora_session\": 32"), 20, "\"sonora_session\": 28");
    CHECK(!deserialize(claims, nope, le));
    CHECK(mentions(le.text(), "version 28 does not define"));
    return 0;
}

AddInsert insert_of(Ids& ids, Id track, std::uint8_t slot, const char* uri,
                    std::vector<ParamValue> params = {}) {
    AddInsert op;
    op.track = track;
    op.insert = ids();
    op.slot = slot;
    op.plugin = PluginRef{PluginFormat::Lv2, uri, "Plugin", "1"};
    op.params = std::move(params);
    return op;
}

float param(const Snapshot& s, Id insert, const char* name) {
    const InsertMix* m = s.mix.find_insert(insert);
    if (m == nullptr) return -1.0f;
    for (const ParamValue& p : m->params) {
        if (p.key == name) return p.value;
    }
    return -1.0f;
}

int test_tuners_follow() {
    History h{new_session(settings())};
    Ids ids(h.current());
    const AddTrack vox = add_track(ids, "Vox");
    CHECK_APPLY(h, vox);
    const AddTrack bvs = add_track(ids, "BVs", 2);
    CHECK_APPLY(h, bvs);
    // A tuner with its own values, a mono one with none yet, and an EQ.
    const AddInsert tuner = insert_of(ids, vox.track, 0, kTunerUri,
                                      {{"key", 3.0f}, {"scale", 0.0f}, {"speed", 20.0f}});
    CHECK_APPLY(h, tuner);
    const AddInsert eq = insert_of(ids, vox.track, 1, "urn:sonora:native:eq", {{"key", 5.0f}});
    CHECK_APPLY(h, eq);
    const AddInsert mono = insert_of(ids, bvs.track, 0, kTunerMonoUri);
    CHECK_APPLY(h, mono);

    Operation op;
    std::string why;
    CHECK(session_key_operation(h.current(), key("A minor"), op, why));
    const auto* c = op.get_if<Compound>();
    CHECK(c != nullptr && c->label == "Session Key" && c->ops.size() == 3);
    CHECK(c->ops[0].get_if<SetSettings>() != nullptr);
    CHECK_APPLY(h, op);
    const Snapshot& s = h.current();
    CHECK(s.settings.key == key("A minor"));
    CHECK(param(s, tuner.insert, "key") == 9.0f && param(s, tuner.insert, "scale") == kTunerScaleMinor);
    CHECK(param(s, tuner.insert, "speed") == 20.0f);   // the rest is left alone
    CHECK(param(s, mono.insert, "key") == 9.0f && param(s, mono.insert, "scale") == kTunerScaleMinor);
    CHECK(param(s, eq.insert, "key") == 5.0f);         // not a tuner: untouched
    // Settings and parameter values are both outside edit undo: no step.
    CHECK(!h.can_undo() || h.undo_label() != "Session Key");

    // A major key; then no key, which leaves the tuners where they are.
    CHECK(session_key_operation(h.current(), key("D major"), op, why));
    CHECK_APPLY(h, op);
    CHECK(param(h.current(), tuner.insert, "key") == 2.0f &&
          param(h.current(), tuner.insert, "scale") == kTunerScaleMajor);
    CHECK(session_key_operation(h.current(), SessionKey{}, op, why));
    CHECK(op.get_if<Compound>()->ops.size() == 1);
    CHECK_APPLY(h, op);
    CHECK(!h.current().settings.key.set && param(h.current(), tuner.insert, "key") == 2.0f);
    // The same key again changes nothing and is refused as such.
    CHECK(!session_key_operation(h.current(), SessionKey{}, op, why) && mentions(why, "no key"));

    // An LV2 URI under the VST3 format is not a tuner (ADR-0294 matches the
    // VST3 class id; test_key_follow_vst3.cpp covers those).
    CHECK(!follows_session_key(PluginRef{PluginFormat::Vst3, kTunerUri, "", ""}));
    CHECK(follows_session_key(PluginRef{PluginFormat::Lv2, kTunerMonoUri, "", ""}));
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
    t(test_text);
    t(test_settings);
    t(test_codec_and_window);
    t(test_session_file);
    t(test_tuners_follow);
    if (failed != 0) {
        std::fprintf(stderr, "model_session_key: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("model_session_key: %d passed\n", run);
    return 0;
}
