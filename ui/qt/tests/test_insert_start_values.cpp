// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a new insert opens with when that is not the port default (ADR-0390):
// found by LV2 symbol and by VST3 name, scaled to each format's range, stored
// in the session by add and replace, and empty for every other plug-in.
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "insert_controller.h"
#include "insert_start_values.h"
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

api::PluginParam param(const char* key, const char* name, float max) {
    api::PluginParam p;
    p.key = key;
    p.name = name;
    p.max = max;
    return p;
}

api::PluginInfo plugin(api::PluginFormat format, const char* id, const char* name, std::vector<api::PluginParam> params) {
    api::PluginInfo p;
    p.format = format;
    p.id = id;
    p.name = name;
    p.vendor = "Sonora";
    p.inputs = p.outputs = 1;
    p.params = std::move(params);
    return p;
}

api::PluginInfo lv2_deesser() {
    return plugin(api::PluginFormat::Lv2, "urn:sonora:native:deesser-mono", "AS De-esser (mono)",
                  {param("threshold", "Threshold", 0.0f), param("detect", "Detection", 1.0f),
                   param("shape", "Cut shape", 1.0f)});
}
api::PluginInfo lv2_tube_eq() {
    return plugin(api::PluginFormat::Lv2, "urn:sonora:native:passiveeq", "AS Tube EQ",
                  {param("lf_freq", "Low frequency", 3.0f)});
}

bool holds(const std::vector<model::ParamValue>& v, const char* key, float value) {
    for (const model::ParamValue& p : v)
        if (p.key == key) return std::fabs(p.value - value) < 1e-6f;
    return false;
}

int by_entry() {
    const auto de = insert_start_values(lv2_deesser());
    CHECK(de.size() == 2 && holds(de, "detect", 1.0f) && holds(de, "shape", 1.0f));
    const auto eq = insert_start_values(lv2_tube_eq());
    CHECK(eq.size() == 1 && holds(eq, "lf_freq", 2.0f));   // 60 Hz

    // VST3: the id is a class id, a key a number and a value normalised.
    const auto vst = insert_start_values(plugin(api::PluginFormat::Vst3, "0123456789ABCDEF0123456789ABCDEF", "AS Tube EQ",
                                                {param("4711", "Low frequency", 1.0f)}));
    CHECK(vst.size() == 1 && holds(vst, "4711", 2.0f / 3.0f));

    // An older build without the parameter, and another maker's plug-in of the name.
    CHECK(insert_start_values(plugin(api::PluginFormat::Lv2, "urn:sonora:native:deesser", "AS De-esser",
                                     {param("threshold", "Threshold", 0.0f)})).empty());
    api::PluginInfo other = lv2_tube_eq();
    other.id = "urn:example:eq";
    other.vendor = "Example";
    CHECK(insert_start_values(other).empty());
    for (const api::PluginInfo& p : api::testing::fake_catalog()) CHECK(insert_start_values(p).empty());
    return 0;
}

int in_the_session() {
    ModelDocument doc{make_empty_session(2, 48000)};
    InsertController inserts{doc};
    api::PluginCatalog c;
    c.plugins = api::testing::fake_catalog();
    const int de = static_cast<int>(c.plugins.size());
    c.plugins.push_back(lv2_deesser());
    inserts.set_catalog(c);
    const auto params = [&](int slot) {
        const model::InsertMix* m = doc.snapshot().mix.find_insert(inserts.slot(0, slot).insert);
        return m == nullptr ? std::vector<model::ParamValue>{} : m->params;
    };
    std::string why;
    CHECK(inserts.add(0, 0, de, why));
    CHECK(holds(params(0), "detect", 1.0f) && holds(params(0), "shape", 1.0f));
    CHECK(inserts.add(0, 1, 0, why));
    CHECK(params(1).empty());
    CHECK(inserts.replace(0, 1, de, why));
    CHECK(holds(params(1), "detect", 1.0f));
    return 0;
}

}  // namespace

int main() {
    if (int rc = by_entry()) return rc;
    if (int rc = in_the_session()) return rc;
    std::printf("ok\n");
    return 0;
}
