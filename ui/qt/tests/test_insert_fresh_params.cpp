// SPDX-License-Identifier: GPL-3.0-or-later
//
// A new AS Reverb, AS Echo or AS Chorus starts on the newer algorithm, whose
// parameter defaults to the older sound for the sessions that lack it
// (insert_fresh_params.h). Nothing is written for another plug-in, for the
// VST3 build, or for an installed version without the parameter.
#include <cstdio>
#include <string>
#include <vector>

#include "insert_controller.h"
#include "insert_fresh_params.h"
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

api::PluginInfo effect(const std::string& native, const std::string& key) {
    api::PluginInfo p;
    p.format = api::PluginFormat::Lv2;
    p.id = "urn:sonora:native:" + native;
    p.name = native;
    p.inputs = p.outputs = 1;
    api::PluginParam param;
    param.key = key;
    param.name = key;
    param.max = 4.0f;
    p.params.push_back(param);
    return p;
}

int values() {
    const std::vector<model::ParamValue> chamber = {{"space", 2.0f}}, tape = {{"character", 2.0f}}, wide = {{"voicing", 1.0f}};
    CHECK(fresh_insert_params(effect("reverb", "space")) == chamber);
    CHECK(fresh_insert_params(effect("reverb-mono", "space")) == chamber);
    CHECK(fresh_insert_params(effect("delay", "character")) == tape);
    CHECK(fresh_insert_params(effect("chorus", "voicing")) == wide);
    CHECK(fresh_insert_params(effect("tape", "voicing")).empty());
    CHECK(fresh_insert_params(effect("reverb", "size")).empty());
    api::PluginInfo vst3 = effect("reverb", "space");
    vst3.format = api::PluginFormat::Vst3;
    CHECK(fresh_insert_params(vst3).empty());
    return 0;
}

int add_and_replace_write_them() {
    ModelDocument doc{make_empty_session(2, 48000)};
    InsertController inserts{doc};
    api::PluginCatalog c;
    c.plugins = {effect("reverb-mono", "space"), effect("delay-mono", "character")};
    inserts.set_catalog(c);
    const auto params = [&] {
        const model::InsertMix* m = doc.snapshot().mix.find_insert(inserts.slot(0, 0).insert);
        return m == nullptr ? std::vector<model::ParamValue>{} : m->params;
    };
    std::string why;
    CHECK(inserts.add(0, 0, 0, why));
    CHECK(params() == fresh_insert_params(c.plugins[0]) && !params().empty());
    CHECK(inserts.replace(0, 0, 1, why));
    CHECK(params() == fresh_insert_params(c.plugins[1]) && !params().empty());
    return 0;
}

}  // namespace

int main() {
    if (int rc = values()) return rc;
    if (int rc = add_and_replace_write_them()) return rc;
    std::printf("ok\n");
    return 0;
}
