// SPDX-License-Identifier: GPL-3.0-or-later
//
// A new AS Tuner insert starts at the session key (ADR-0294): add and
// replace seed the new insert's values from tuner_key_params; other plugins
// and the no-key case carry none. A native processor with a start of its own
// (insert_start.h) carries that.
#include <cstdio>
#include <string>
#include <vector>

#include "insert_controller.h"
#include "sonora/api/fake_engine.h"
#include "sonora/model/insert_start.h"
#include "sonora/model/key_follow.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            return 1;                                                              \
        }                                                                          \
    } while (0)

namespace {

constexpr int kGain = 0;

struct Rig {
    ModelDocument doc{make_empty_session(2, 48000)};
    InsertController inserts{doc};
    int tuner = 0;
    int fet = 0;

    Rig() {
        api::PluginCatalog c;
        c.plugins = api::testing::fake_catalog();
        api::PluginInfo t;
        t.format = api::PluginFormat::Lv2;
        t.id = model::kTunerMonoUri;
        t.name = "AS Tuner (mono)";
        t.inputs = t.outputs = 1;
        c.plugins.push_back(t);
        tuner = static_cast<int>(c.plugins.size()) - 1;
        t.id = "urn:sonora:native:fet-mono";
        t.name = "AS-1176 (mono)";
        c.plugins.push_back(t);
        fet = static_cast<int>(c.plugins.size()) - 1;
        inserts.set_catalog(c);
    }

    void set_key(int tonic, bool minor) {
        model::SetSettings s{doc.snapshot().settings};
        s.settings.key = model::key_from_analysis(tonic, minor);
        std::string why;
        doc.submit(s, why);
    }

    std::vector<model::ParamValue> params(int slot) {
        const model::InsertMix* m = doc.snapshot().mix.find_insert(inserts.slot(0, slot).insert);
        return m == nullptr ? std::vector<model::ParamValue>{} : m->params;
    }
};

int tuner_starts_on_the_key() {
    Rig r;
    r.set_key(7, true);
    std::string why;
    CHECK(r.inserts.add(0, 0, r.tuner, why));
    model::PluginRef ref;
    ref.id = model::kTunerMonoUri;
    const auto want = model::tuner_key_params(ref, r.doc.snapshot().settings.key);
    CHECK(!want.empty());
    CHECK(r.params(0) == want);
    return 0;
}

int replace_seeds_too() {
    Rig r;
    r.set_key(2, false);
    std::string why;
    CHECK(r.inserts.add(0, 0, kGain, why));
    CHECK(r.inserts.replace(0, 0, r.tuner, why));
    CHECK(!r.params(0).empty());
    return 0;
}

int other_plugins_and_no_key_are_untouched() {
    Rig r;
    std::string why;
    CHECK(r.inserts.add(0, 0, r.tuner, why));
    CHECK(r.params(0).empty());
    r.set_key(7, true);
    CHECK(r.inserts.add(0, 1, kGain, why));
    CHECK(r.params(1).empty());
    return 0;
}

int a_start_of_its_own() {
    Rig r;
    std::string why;
    CHECK(r.inserts.add(0, 0, r.fet, why));
    model::PluginRef ref;
    ref.id = "urn:sonora:native:fet-mono";
    CHECK(!r.params(0).empty() && r.params(0) == model::insert_start_params(ref));
    CHECK(r.inserts.replace(0, 0, kGain, why) && r.params(0).empty());
    CHECK(r.inserts.replace(0, 0, r.fet, why) && r.params(0) == model::insert_start_params(ref));
    return 0;
}

}  // namespace

int main() {
    if (int rc = tuner_starts_on_the_key()) return rc;
    if (int rc = replace_seeds_too()) return rc;
    if (int rc = other_plugins_and_no_key_are_untouched()) return rc;
    if (int rc = a_start_of_its_own()) return rc;
    std::printf("ok\n");
    return 0;
}
