// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the chooser and the plug-in manager offer (plugin_offer.h): no LV2
// example, no host-test plug-in and no retired one, AS Vocal Balance only where
// AS Resonance is not there to use, one entry for an LV2 + VST3 pair, and a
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
        entry(F::Lv2, "urn:sonora:native:finisher", "AS Finisher", "Mastering"),
        entry(F::Vst3, "2046504473616C6366534E53", "AS Finisher", "Mastering"),
        entry(F::Lv2, "urn:sonora:native:finisher_track-mono", "AS Track Finisher (mono)", "Mastering"),
        entry(F::Lv2, "urn:sonora:native:tonaltrim", "AS Tonal Trim", "EQ"),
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
    CHECK(w[4] && w[5] && w[6]);
    // The name alone retires nothing: another maker's plug-in is offered.
    api::PluginInfo other = c.plugins[5];
    other.vendor = "Someone else";
    CHECK(!is_retired_plugin(other));
    CHECK(!is_retired_plugin(c.plugins[7]) && !w[7]);
    // A package without AS Tonal Trim, or with one that does not run, still
    // offers the finishers (one of the LV2 and VST3 pair).
    api::PluginCatalog without = c;
    without.plugins[7].usable = false;
    std::vector<bool> kept = withheld_plugins(without.plugins);
    CHECK(!kept[4] && kept[5] && !kept[6]);
    without.plugins.pop_back();
    kept = withheld_plugins(without.plugins);
    CHECK(kept[0] && !kept[4] && kept[5] && !kept[6]);
    return 0;
}

int chooser_offers_one_eq_and_resolves_the_rest() {
    api::testing::FakeEngine fake;
    ControlAdapter engine{fake};
    ReplicaDocument doc{[&](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(1, 48000)};
    InsertController inserts{doc};
    inserts.set_catalog(catalog());

    CHECK(inserts.browse("", "", 0, true) == (std::vector<int>{2, 7}));
    CHECK(inserts.browse("", "amplifier", 0, true).empty());
    CHECK(inserts.categories(0, true).size() == 1);
    // A session saved with an example, or with the VST3 twin, still finds it.
    CHECK(inserts.find_plugin({model::PluginFormat::Lv2, kEgAmp, {}, {}}) != nullptr);
    CHECK(inserts.find_plugin({model::PluginFormat::Vst3, "2046504473616C6371654E536", {}, {}}) != nullptr);
    // So does one saved with a finisher, in either format.
    CHECK(inserts.find_plugin({model::PluginFormat::Lv2, "urn:sonora:native:finisher", {}, {}}) != nullptr);
    CHECK(inserts.find_plugin({model::PluginFormat::Vst3, "2046504473616C6366534E53", {}, {}}) != nullptr);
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

// AS Cab with AS Amp installed or not, in both widths and both formats.
std::vector<api::PluginInfo> cab_and(bool amp) {
    using F = api::PluginFormat;
    std::vector<api::PluginInfo> out = {
        entry(F::Lv2, "urn:sonora:native:cab", "AS Cab", "Amp"),
        entry(F::Vst3, "2046504473616C63534E6362", "AS Cab", "Amp"),
        entry(F::Lv2, "urn:sonora:native:cab-mono", "AS Cab (mono)", "Amp"),
    };
    out[2].inputs = out[2].outputs = 1;
    if (amp) {
        out.push_back(entry(F::Lv2, "urn:sonora:native:amp", "AS Amp", "Amp"));
        out.push_back(entry(F::Lv2, "urn:sonora:native:amp-mono", "AS Amp (mono)", "Amp"));
        out.back().inputs = out.back().outputs = 1;
    }
    return out;
}

int amp_takes_cab_s_place() {
    using Flags = std::vector<bool>;
    CHECK((withheld_plugins(cab_and(true)) == Flags{true, true, true, false, false}));
    // Without an AS Amp that runs, the cabinet is still offered.
    CHECK((replaced_plugins(cab_and(false)) == Flags{false, false, false}));
    std::vector<api::PluginInfo> refused = cab_and(true);
    refused[3].usable = refused[4].usable = false;
    CHECK((replaced_plugins(refused) == Flags{false, false, false, false, false}));

    api::PluginCatalog c;
    c.plugins = cab_and(true);
    api::testing::FakeEngine fake;
    ControlAdapter engine{fake};
    ReplicaDocument doc{[&](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(1, 48000)};
    InsertController inserts{doc};
    inserts.set_catalog(c);
    CHECK(inserts.browse("", "as cab", 0, true).empty());
    CHECK(inserts.browse("", "as amp", 0, true).size() == 2);
    // A session saved with it still finds it, in either format and width.
    CHECK(inserts.find_plugin({model::PluginFormat::Lv2, "urn:sonora:native:cab", {}, {}}) != nullptr);
    CHECK(inserts.find_plugin({model::PluginFormat::Lv2, "urn:sonora:native:cab-mono", {}, {}}) != nullptr);
    CHECK(inserts.find_plugin({model::PluginFormat::Vst3, "2046504473616C63534E6362", {}, {}}) != nullptr);

    NullStore store;
    PluginFavourites favourites{store};
    PluginManagerModel manager{favourites, {}};
    manager.onCatalog(c);
    CHECK(manager.all().size() == 2);
    for (const auto& row : manager.all()) CHECK(row.name.rfind("AS Amp", 0) == 0);
    return 0;
}

int manager_lists_the_same() {
    NullStore store;
    PluginFavourites favourites{store};
    PluginManagerModel manager{favourites, {}};
    manager.onCatalog(catalog());
    CHECK(manager.all().size() == 2 && manager.all()[0].name == "AS EQ");
    CHECK(manager.catalogSize() == 2);
    CHECK(manager.categories() == QStringList{QStringLiteral("EQ")});
    api::PluginCatalog without = catalog();
    without.plugins.pop_back();  // no AS Tonal Trim installed: the finishers are listed
    manager.onCatalog(without);
    CHECK(manager.all().size() == 3 && manager.categories().contains(QStringLiteral("Mastering")));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    int failed = 0;
    failed += rule();
    failed += chooser_offers_one_eq_and_resolves_the_rest();
    failed += resonance_takes_vocal_balance_s_place();
    failed += amp_takes_cab_s_place();
    failed += manager_lists_the_same();
    if (failed == 0) std::printf("test_plugin_offer: all passed\n");
    return failed == 0 ? 0 : 1;
}
