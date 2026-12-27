// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS EQ's band Listen is never in a session file (ADR-0396 section 4): on
// a track, as LV2 and as VST3, while the document it is
// saved from keeps it and every other value is written.
#include "model_test.h"
#include "sonora/model/audition_params.h"
#include "sonora/model/session_file.h"

using namespace model_test;

namespace {

constexpr const char* kEqUri = "urn:sonora:native:eq";
constexpr const char* kEqClass = "2046504473616C6371654E5361726E53";

const ParamValue* param(const Snapshot& s, Id insert, const char* key) {
    const InsertMix* m = s.mix.find_insert(insert);
    if (m == nullptr) return nullptr;
    for (const ParamValue& p : m->params) {
        if (p.key == key) return &p;
    }
    return nullptr;
}

int test_which_values() {
    const PluginRef lv2{PluginFormat::Lv2, kEqUri, "AS EQ", "1"};
    const PluginRef mono{PluginFormat::Lv2, "urn:sonora:native:eq-mono", "AS EQ", "1"};
    const PluginRef vst3{PluginFormat::Vst3, kEqClass, "AS EQ", "1"};
    for (const char* key : {"low_shelf_listen", "high_shelf_listen", "bell1_listen", "bell2_listen", "bell3_listen",
                            "bell4_listen", "hpf_listen", "lpf_listen"}) {
        CHECK(is_audition_param(lv2, key));
        CHECK(is_audition_param(mono, key));
        CHECK(!is_audition_param(vst3, key));
    }
    for (const char* key : {"40", "47", "54", "61", "68", "75", "77", "79"}) {
        CHECK(is_audition_param(vst3, key));
        CHECK(!is_audition_param(lv2, key));
    }
    CHECK(!is_audition_param(lv2, "bell1_gain"));
    CHECK(!is_audition_param(vst3, "41"));
    // Another plug-in's parameter of the same name is its own business.
    CHECK(!is_audition_param(PluginRef{PluginFormat::Lv2, "urn:x:other", "", ""}, "bell1_listen"));
    return 0;
}

int test_not_saved() {
    History h{new_session(settings())};
    Ids ids(h.current());
    const AddTrack vox = add_track(ids, "Vox");
    CHECK_APPLY(h, vox);
    AddInsert lv2;
    lv2.track = vox.track;
    lv2.insert = ids();
    lv2.slot = 0;
    lv2.plugin = PluginRef{PluginFormat::Lv2, kEqUri, "AS EQ", "1"};
    lv2.params = {{"bell1_gain", 6.0f}, {"bell1_listen", 1.0f}, {"hpf_listen", 1.0f}, {"bell2_gain", -3.0f}};
    CHECK_APPLY(h, lv2);
    AddInsert vst3 = lv2;
    vst3.insert = ids();
    vst3.slot = 1;
    vst3.plugin = PluginRef{PluginFormat::Vst3, kEqClass, "AS EQ", "1"};
    vst3.params = {{"54", 1.0f}, {"55", 0.5f}};
    CHECK_APPLY(h, vst3);

    std::string file, error;
    CHECK(serialize(h.current(), WriteInfo{"test", 1}, file, error));
    CHECK(file.find("_listen") == std::string::npos);
    Loaded l;
    LoadError le;
    CHECK(deserialize(file, l, le));
    CHECK(param(l.snapshot, lv2.insert, "bell1_listen") == nullptr);
    CHECK(param(l.snapshot, lv2.insert, "hpf_listen") == nullptr);
    CHECK(param(l.snapshot, vst3.insert, "54") == nullptr);
    const ParamValue* gain = param(l.snapshot, lv2.insert, "bell1_gain");
    CHECK(gain != nullptr && gain->value == 6.0f);
    gain = param(l.snapshot, lv2.insert, "bell2_gain");
    CHECK(gain != nullptr && gain->value == -3.0f);
    CHECK(param(l.snapshot, vst3.insert, "55") != nullptr);
    // Saving turns nothing off for whoever is listening.
    CHECK(param(h.current(), lv2.insert, "bell1_listen") != nullptr);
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
    t(test_which_values);
    t(test_not_saved);
    if (failed != 0) {
        std::fprintf(stderr, "model_audition_params: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("model_audition_params: %d passed\n", run);
    return 0;
}
