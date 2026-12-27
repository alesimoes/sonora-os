// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the chooser and the plug-in manager offer (plugin_offer.h): no LV2
// example and no host-test plug-in, AS Vocal Balance only where AS Resonance
// is not there to use, one entry for an LV2 + VST3 pair, and a
// saved insert's id still resolved for every entry left out.
#include <QCoreApplication>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "insert_controller.h"
#include "plugin_favourites.h"
#include "plugin_manager_model.h"
#include "plugin_offer.h"
#include "replica_document.h"
#include "sonora/api/fake_engine.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
            return 1;                                                                     \
        }                                                                                 \
    } while (0)

namespace {

const std::string kEgAmp = "http://lv2plug.in/plugins/eg-amp";

api::PluginInfo entry(api::PluginFormat format, const std::string& id, const std::string& name,
                      const std::string& category) {
    api::PluginInfo p;
    p.format = format;
    p.id = id;
    p.name = name;
    p.vendor = "Sonora";
    p.categories = {category};
    p.inputs = p.outputs = 2;
    p.usable = true;
    return p;
}

api::PluginCatalog catalog() {
    using F = api::PluginFormat;
    api::PluginCatalog c;
    c.plugins = {
        entry(F::Lv2, kEgAmp, "Simple Amplifier", "Amplifier"),
        entry(F::Lv2, "urn:sonora:test#crash", "Crash", "Delay"),
        entry(F::Lv2, "urn:sonora:native:eq", "AS EQ", "EQ"),
        entry(F::Vst3, "2046504473616C6371654E536", "AS EQ", "EQ"),
    };
    return c;
}

// AS Vocal Balance in every build it ships as, without and with its successor.
std::vector<api::PluginInfo> vocal_balance_and(bool resonance, bool usable) {
    using F = api::PluginFormat;
    std::vector<api::PluginInfo> v = {
        entry(F::Lv2, "urn:sonora:native:vocal_balance", "AS Vocal Balance", "EQ"),
        entry(F::Lv2, "urn:sonora:native:vocal_balance-mono", "AS Vocal Balance (mono)", "EQ"),
        entry(F::Vst3, "0123456789ABCDEF", "AS Vocal Balance", "EQ"),
    };
    if (resonance) {
        v.push_back(entry(F::Lv2, "urn:sonora:native:resonance", "AS Resonance", "EQ"));
        v.push_back(entry(F::Lv2, "urn:sonora:native:resonance-mono", "AS Resonance (mono)", "EQ"));
    }
    for (api::PluginInfo& p : v) {
        if (p.name.find("(mono)") != std::string::npos) p.inputs = p.outputs = 1;
        if (p.name.rfind("AS Resonance", 0) == 0) p.usable = usable;
    }
    return v;
}

struct NullStore : FavouritesStore {
    bool load(std::set<std::string>&, std::string&) override { return true; }
    bool save(const std::set<std::string>&, std::string&) override { return true; }
};

int rule() {
    const api::PluginCatalog c = catalog();
    CHECK(is_example_plugin(c.plugins[0]) && is_example_plugin(c.plugins[1]));
    CHECK(!is_example_plugin(c.plugins[2]));
    const std::vector<bool> w = withheld_plugins(c.plugins);
    CHECK(w[0] && w[1] && !w[2] && w[3]);
    return 0;
}

int chooser_offers_one_eq_and_resolves_the_rest() {
    api::testing::FakeEngine fake;
    ControlAdapter engine{fake};
    ReplicaDocument doc{[&](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(1, 48000)};
    InsertController inserts{doc};
    inserts.set_catalog(catalog());

    CHECK(inserts.browse("", "", 0, true) == std::vector<int>{2});
    CHECK(inserts.browse("", "amplifier", 0, true).empty());
    CHECK(inserts.categories(0, true).size() == 1);
    // A session saved with an example, or with the VST3 twin, still finds it.
    CHECK(inserts.find_plugin({model::PluginFormat::Lv2, kEgAmp, {}, {}}) != nullptr);
    CHECK(inserts.find_plugin({model::PluginFormat::Vst3, "2046504473616C6371654E536", {}, {}}) != nullptr);
    return 0;
}

int resonance_takes_vocal_balance_s_place() {
    using Flags = std::vector<bool>;
    CHECK((withheld_plugins(vocal_balance_and(true, true)) == Flags{true, true, true, false, false}));
    // Not installed, or refused by the scan: the old one is still offered (once: the VST3 twin yields).
    CHECK((withheld_plugins(vocal_balance_and(false, false)) == Flags{false, false, true}));
    CHECK((withheld_plugins(vocal_balance_and(true, false)) == Flags{false, false, true, false, false}));
    // Somebody else's plug-in of that name is not ours to hide.
    std::vector<api::PluginInfo> other = vocal_balance_and(true, true);
    other[2].vendor = "Someone";
    CHECK((replaced_plugins(other) == Flags{true, true, false, false, false}));

    api::PluginCatalog c;
    c.plugins = vocal_balance_and(true, true);
    api::testing::FakeEngine fake;
    ControlAdapter engine{fake};
    ReplicaDocument doc{[&](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(1, 48000)};
    InsertController inserts{doc};
    inserts.set_catalog(c);
    CHECK(inserts.browse("", "vocal balance", 0, true).empty());
    CHECK(inserts.browse("", "resonance", 0, true).size() == 2);
    // A session saved with it still finds it.
    CHECK(inserts.find_plugin({model::PluginFormat::Lv2, "urn:sonora:native:vocal_balance", {}, {}}) != nullptr);

    NullStore store;
    PluginFavourites favourites{store};
    PluginManagerModel manager{favourites, {}};
    manager.onCatalog(c);
    for (const auto& row : manager.all()) CHECK(row.name.rfind("AS Resonance", 0) == 0);
    CHECK(manager.all().size() == 2);
    return 0;
}

int manager_lists_the_same() {
    NullStore store;
    PluginFavourites favourites{store};
    PluginManagerModel manager{favourites, {}};
    manager.onCatalog(catalog());
    CHECK(manager.all().size() == 1 && manager.all()[0].name == "AS EQ");
    CHECK(manager.catalogSize() == 1);
    CHECK(manager.categories() == QStringList{QStringLiteral("EQ")});
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    int failed = 0;
    failed += rule();
    failed += chooser_offers_one_eq_and_resolves_the_rest();
    failed += resonance_takes_vocal_balance_s_place();
    failed += manager_lists_the_same();
    if (failed == 0) std::printf("test_plugin_offer: all passed\n");
    return failed == 0 ? 0 : 1;
}
