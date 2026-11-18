// SPDX-License-Identifier: GPL-3.0-or-later
//
// tuner_key_params (ADR-0294): the LV2 values pinned as ADR-0247 shipped
// them; the VST3 tuner classes, stereo and mono, get their ParamIDs and
// normalised values; another class, or an unset key, gets nothing; the key
// change merges into a VST3 tuner's other values; and the ParamID keys
// survive the session file. The constants themselves are checked against the
// built bundles by native_tuner_vst3_key_table (plugins/host).
#include "model_test.h"
#include "sonora/model/key_follow.h"
#include "sonora/model/session_file.h"
#include "tuner_vst3.h"

using namespace model_test;

namespace {

constexpr const char* kStereoCid = "2046504473616C6375744E5361726E53";
constexpr const char* kMonoCid = "2046504473616C6375744D5361726E53";

SessionKey key(const char* text) {
    SessionKey k;
    std::string why;
    if (!parse_session_key(text, k, why)) std::fprintf(stderr, "  %s\n", why.c_str());
    return k;
}

PluginRef vst3(const char* cid) { return PluginRef{PluginFormat::Vst3, cid, "Sonora Tuner", "1"}; }

bool is(const std::vector<ParamValue>& got, const std::vector<ParamValue>& want) {
    if (got.size() != want.size()) return false;
    for (std::size_t i = 0; i < got.size(); ++i) {
        if (got[i].key != want[i].key || got[i].value != want[i].value) return false;
    }
    return true;
}

int test_lv2_pinned() {
    // Exactly what session_key_operation wrote before ADR-0294: order, keys
    // and plain values.
    const PluginRef lv2{PluginFormat::Lv2, kTunerUri, "Sonora Tuner", "1"};
    const PluginRef mono{PluginFormat::Lv2, kTunerMonoUri, "Sonora Tuner", "1"};
    CHECK(is(tuner_key_params(lv2, key("A minor")), {{"key", 9.0f}, {"scale", 2.0f}}));
    CHECK(is(tuner_key_params(mono, key("D major")), {{"key", 2.0f}, {"scale", 1.0f}}));
    CHECK(tuner_key_params(lv2, SessionKey{}).empty());
    CHECK(tuner_key_params(PluginRef{PluginFormat::Lv2, "urn:sonora:native:eq", "", ""}, key("C major"))
              .empty());
    return 0;
}

int test_vst3_classes() {
    // The table is the measured one (tuner_vst3.h): ParamIDs 2 and 3.
    CHECK(tuner_vst3::kKeyParamId == 2 && tuner_vst3::kScaleParamId == 3);
    for (const char* cid : {kStereoCid, kMonoCid}) {
        CHECK(follows_session_key(vst3(cid)));
        CHECK(is(tuner_key_params(vst3(cid), key("A minor")), {{"2", 9.0f / 11.0f}, {"3", 2.0f / 5.0f}}));
        CHECK(is(tuner_key_params(vst3(cid), key("C major")), {{"2", 0.0f}, {"3", 1.0f / 5.0f}}));
        CHECK(is(tuner_key_params(vst3(cid), key("B major")), {{"2", 1.0f}, {"3", 1.0f / 5.0f}}));
        CHECK(tuner_key_params(vst3(cid), SessionKey{}).empty());
    }
    // Another class (one word off), a lower-case id, and the class id under
    // the LV2 format are not tuners.
    CHECK(!follows_session_key(vst3("2046504473616C6375744E5361726E54")));
    CHECK(tuner_key_params(vst3("2046504473616c6375744e5361726e53"), key("A minor")).empty());
    CHECK(tuner_key_params(PluginRef{PluginFormat::Lv2, kStereoCid, "", ""}, key("A minor")).empty());
    return 0;
}

float param(const Snapshot& s, Id insert, const char* name) {
    const InsertMix* m = s.mix.find_insert(insert);
    if (m == nullptr) return -1.0f;
    for (const ParamValue& p : m->params) {
        if (p.key == name) return p.value;
    }
    return -1.0f;
}

int test_vst3_follows_and_saves() {
    History h{new_session(settings())};
    Ids ids(h.current());
    const AddTrack vox = add_track(ids, "Vox");
    CHECK_APPLY(h, vox);
    AddInsert tuner;
    tuner.track = vox.track;
    tuner.insert = ids();
    tuner.slot = 0;
    tuner.plugin = vst3(kStereoCid);
    tuner.params = {{"4", 0.5f}, {"2", 0.25f}};
    CHECK_APPLY(h, tuner);
    AddInsert other = tuner;
    other.insert = ids();
    other.slot = 1;
    other.plugin = vst3("00000000000000000000000000000001");
    other.params = {{"2", 0.75f}};
    CHECK_APPLY(h, other);

    Operation op;
    std::string why;
    CHECK(session_key_operation(h.current(), key("A minor"), op, why));
    CHECK(op.get_if<Compound>() != nullptr && op.get_if<Compound>()->ops.size() == 2);
    CHECK_APPLY(h, op);
    CHECK(param(h.current(), tuner.insert, "2") == 9.0f / 11.0f);
    CHECK(param(h.current(), tuner.insert, "3") == 0.4f);
    CHECK(param(h.current(), tuner.insert, "4") == 0.5f);    // merged, not replaced
    CHECK(param(h.current(), other.insert, "2") == 0.75f);   // not a tuner

    std::string file, error;
    CHECK(serialize(h.current(), WriteInfo{"test", 1}, file, error));
    Loaded l;
    LoadError le;
    CHECK(deserialize(file, l, le));
    CHECK(same_document(l.snapshot, h.current()));
    CHECK(param(l.snapshot, tuner.insert, "2") == 9.0f / 11.0f);
    CHECK(param(l.snapshot, tuner.insert, "3") == 0.4f);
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
    t(test_lv2_pinned);
    t(test_vst3_classes);
    t(test_vst3_follows_and_saves);
    if (failed != 0) {
        std::fprintf(stderr, "model_key_follow_vst3: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("model_key_follow_vst3: %d passed\n", run);
    return 0;
}
