// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0388: a new AS Stereo Lock or AS Bass Mono starts on the current law,
// by values written into its insert; a copy keeps its source's values, so an
// insert of an old session (none stored) stays without them; an installed
// version that lacks the parameter gets nothing.
#include <cstdio>
#include <string>
#include <vector>

#include "insert_controller.h"
#include "sonora/api/fake_engine.h"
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

using Values = std::vector<model::ParamValue>;

struct Rig {
    ModelDocument doc{make_empty_session(2, 48000)};
    InsertController inserts{doc};
    api::PluginCatalog catalog;

    int offer(const char* id, const std::vector<const char*>& keys) {
        api::PluginInfo p;
        p.format = api::PluginFormat::Lv2;
        p.id = id;
        p.name = id;
        p.inputs = p.outputs = 1;
        for (const char* k : keys) {
            api::PluginParam q;
            q.key = k;
            q.name = k;
            q.max = 4.0f;
            p.params.push_back(q);
        }
        catalog.plugins.push_back(p);
        inserts.set_catalog(catalog);
        return static_cast<int>(catalog.plugins.size()) - 1;
    }
    Values params(int slot) {
        const model::InsertMix* m = doc.snapshot().mix.find_insert(inserts.slot(0, slot).insert);
        return m == nullptr ? Values{} : m->params;
    }
};

int seeded() {
    Rig r;
    const int lock = r.offer("urn:sonora:native:stereo_lock-mono", {"mix", "law"});
    const int mono = r.offer("urn:sonora:native:bass_mono-mono", {"freq", "slope", "clean_law"});
    std::string why;
    CHECK(r.inserts.add(0, 0, lock, why));
    CHECK((r.params(0) == Values{{"law", 1.0f}}));
    CHECK(r.inserts.replace(0, 0, mono, why));
    CHECK((r.params(0) == Values{{"slope", 4.0f}, {"clean_law", 1.0f}}));
    const int reverb = r.offer("urn:sonora:native:reverb-mono", {"mix", "early_pattern"});
    CHECK(r.inserts.add(0, 1, reverb, why));
    CHECK((r.params(1) == Values{{"early_pattern", 1.0f}}));
    return 0;
}

int older_builds_and_others_are_not() {
    Rig r;
    const int old_lock = r.offer("urn:sonora:native:stereo_lock-mono", {"mix"});
    const int old_mono = r.offer("urn:sonora:native:bass_mono-mono", {"freq", "slope"});
    const int other = r.offer("urn:sonora:native:eq-mono", {"law", "slope"});
    std::string why;
    CHECK(r.inserts.add(0, 0, old_lock, why) && r.params(0).empty());
    CHECK(r.inserts.add(0, 1, old_mono, why) && r.params(1).empty());
    CHECK(r.inserts.add(0, 2, other, why) && r.params(2).empty());
    return 0;
}

// An insert as an old session has it (no value stored), copied: still none.
int a_copy_keeps_the_old_law() {
    Rig r;
    const int old_lock = r.offer("urn:sonora:native:stereo_lock-mono", {"mix"});
    std::string why;
    CHECK(r.inserts.add(0, 0, old_lock, why));
    r.catalog.plugins.clear();
    r.offer("urn:sonora:native:stereo_lock-mono", {"mix", "law"});
    bool done = false, ok = false;
    r.inserts.copy(0, 0, 0, 1, [&](bool o, const std::string&) { done = true, ok = o; });
    CHECK(done && ok);
    CHECK(r.params(0).empty() && r.params(1).empty());
    return 0;
}

}  // namespace

int main() {
    if (int rc = seeded()) return rc;
    if (int rc = older_builds_and_others_are_not()) return rc;
    if (int rc = a_copy_keeps_the_old_law()) return rc;
    std::printf("new_insert_params: ok\n");
    return 0;
}
