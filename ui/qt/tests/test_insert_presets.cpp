// SPDX-License-Identifier: GPL-3.0-or-later
//
// The insert panel's presets (ADR-0393) over the fake engine:
//   - loading one sets every value it names, returns the others to their
//     default, ignores an id the plug-in lacks, leaves quality, the key
//     input and bypass alone, and is one undo step, values included;
//   - the bar says which preset the insert stands at, and "(edited)" after;
//   - saving, a taken name, replacing and deleting, through the bar;
//   - every factory file is compiled in, under its processor's name;
//   - no bar for a plug-in that is not ours, or with no library.
#include <QGuiApplication>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "clarity_rig.h"
#include "plugin_preset_files.h"
#include "scenes/faceplate_catalog.h"
#include "sonora/presets/fake_presets.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::test;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

const char* const kOptoPresets = R"({
  "format": "sonora.plugin-preset/1", "plugin": "opto", "presets": [
    {"name": "Smooth", "group": "Vocals", "params": {"peak_reduction": 60, "gain": 3, "from_the_future": 7}},
    {"name": "Steady", "group": "Bass", "params": {"peak_reduction": 80, "mode": 1}},
    {"name": "Close", "group": "Vocals", "params": {"peak_reduction": 40}}
  ]
})";

struct Rig {
    presets::FakePresetFiles files;
    presets::ParamPresetLibrary library{[](const std::string& native, std::string& bytes) {
                                            if (native != "opto") return false;
                                            bytes = kOptoPresets;
                                            return true;
                                        },
                                        "/user", files};
    ClarityRig r;

    explicit Rig(std::vector<api::PluginInfo> plugins) : r(2, std::move(plugins)) { r.inserts.setPresetLibrary(&library); }

    float at(const char* key) {
        InsertController& c = r.inserts.controller();
        const model::Id id = c.snapshot().edit->tracks[0]->inserts[0].id;
        for (const api::PluginParam& p : c.plugin_of(id)->params)
            if (p.key == key) return c.value(id, p);
        return -999.0f;
    }
    void set(const char* key, float v) {
        InsertController& c = r.inserts.controller();
        std::string why;
        c.param_set(c.snapshot().edit->tracks[0]->inserts[0].id, key, v, why);
        c.param_end(why);
        r.settle();
    }
    bool undo(bool back) {
        std::string why;
        const bool ok = back ? r.doc.undo(why) : r.doc.redo(why);
        r.settle();
        return ok;
    }
    void load(const char* id) {
        r.inserts.loadPreset(k(id));
        r.settle();
    }
    QString shown(const char* what) { return r.inserts.panelPresets().value(k(what)).toString(); }
    void click(const char* name) {
        r.polish();
        QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(named(r.root, k(name))));
        r.settle();
        r.polish();
    }
};

int load_and_undo() {
    Rig t({facecat::opto()});
    CHECK(t.r.open("mix"));
    t.r.show_panel(0);
    CHECK(t.shown("label") == k("Default settings"));
    t.set("emphasis", 40.0f);
    t.set("quality", 1.0f);
    t.set("external_sc", 1.0f);
    CHECK(t.shown("label") == k("Presets"));

    t.load("factory:Smooth");
    CHECK(t.at("peak_reduction") == 60.0f && t.at("gain") == 3.0f);
    CHECK(t.at("emphasis") == 0.0f);                                    // not named: its default
    CHECK(t.at("quality") == 1.0f && t.at("external_sc") == 1.0f);      // never a preset's
    CHECK(t.at("lv2_enabled") == 1.0f);
    CHECK(t.shown("label") == k("Smooth") && t.shown("currentId") == k("factory:Smooth"));
    t.load("factory:Steady");
    CHECK(t.at("peak_reduction") == 80.0f && t.at("mode") == 1.0f && t.at("gain") == 0.0f);

    // One step each, and the values come back.
    CHECK(t.undo(true) && t.at("peak_reduction") == 60.0f && t.at("gain") == 3.0f && t.at("mode") == 0.0f);
    CHECK(t.shown("label") == k("Smooth"));
    CHECK(t.undo(true) && t.at("peak_reduction") == 70.0f && t.at("emphasis") == 40.0f);
    CHECK(t.undo(false) && t.at("peak_reduction") == 60.0f && t.at("emphasis") == 0.0f);

    // Edited, and back to the plug-in's own settings.
    t.load("factory:Smooth");
    t.set("gain", 9.0f);
    CHECK(t.shown("label") == k("Smooth (edited)") && t.shown("currentId").isEmpty());
    t.load("default");
    CHECK(t.at("peak_reduction") == 70.0f && t.at("gain") == 0.0f && t.shown("label") == k("Default settings"));

    // One heading per instrument, however the file lists them.
    int vocals = 0;
    for (const QVariant& e : t.r.inserts.panelPresets().value(k("entries")).toList())
        vocals += e.toMap().value(k("header")).toString() == k("Vocals") ? 1 : 0;
    CHECK(vocals == 1);
    return 0;
}

int bar() {
    Rig t({facecat::opto()});
    CHECK(t.r.open("mix"));
    t.r.show_panel(0);
    QQuickItem* slot = named(t.r.root, k("insertPanelPresetSlot"));
    CHECK(slot != nullptr && slot->height() >= 22);

    // The menu: a click loads.
    t.click("presetMenuButton");
    QQuickItem* row = named(t.r.root, k("preset_factory:Steady"));
    CHECK(row != nullptr && row->isVisible());
    t.click("preset_factory:Steady");
    // Loading moves the menu's tick, so its rows are rebuilt and `row` is gone:
    // the menu itself is asked whether it closed.
    CHECK(t.at("peak_reduction") == 80.0f && !named(t.r.root, k("presetMenu"))->isVisible());

    // Save under a name, a name taken, replaced on the second press.
    t.set("gain", 5.0f);
    t.click("presetSave");
    QQuickItem* name = named(t.r.root, k("presetName"));
    CHECK(name != nullptr && name->hasActiveFocus());
    name->setProperty("text", k("Mine"));
    t.click("presetSaveConfirm");
    CHECK(t.files.files.size() == 1 && t.shown("label") == k("Mine"));
    t.set("gain", 6.0f);
    CHECK(t.shown("label") == k("Mine (edited)"));
    t.click("presetSave");
    t.click("presetSaveConfirm");
    QQuickItem* message = named(t.r.root, k("presetMessage"));
    CHECK(message->isVisible() && message->property("text").toString().contains(k("already")));
    CHECK(named(t.r.root, k("presetSaveConfirm"))->property("text").toString() == k("Replace"));
    t.click("presetSaveConfirm");
    CHECK(t.files.files.size() == 1 && t.shown("label") == k("Mine") && !message->isVisible());

    // A factory name is refused and the reason stays.
    t.click("presetSave");
    name->setProperty("text", k("Smooth"));
    t.click("presetSaveConfirm");
    CHECK(message->isVisible() && message->property("text").toString().contains(k("factory")));
    t.click("presetSaveCancel");

    // Delete asks twice; the settings stay.
    t.click("presetDelete");
    CHECK(t.files.files.size() == 1);
    t.click("presetDelete");
    CHECK(t.files.files.empty() && t.at("gain") == 6.0f);
    return 0;
}

int no_bar() {
    api::PluginInfo other = facecat::opto();
    other.id = "urn:other:opto";
    other.name = "Other";
    Rig t({other});
    CHECK(t.r.open("mix"));
    t.r.show_panel(0);
    CHECK(!t.r.inserts.panelPresets().value(k("available")).toBool());
    CHECK(named(t.r.root, k("insertPanelPresetSlot"))->height() == 0);

    ClarityRig plain(2, {facecat::opto()});
    CHECK(plain.open("mix"));
    plain.show_panel(0);
    CHECK(named(plain.root, k("insertPanelPresetSlot"))->height() == 0);
    return 0;
}

int factory_files() {
    presets::FakePresetFiles files;
    const presets::ParamPresetLibrary library(factory_param_presets, "", files);
    int found = 0;
    for (const auto& dir : std::filesystem::directory_iterator(std::filesystem::path(SONORA_SOURCE_DIR) / "plugins/native")) {
        const std::string native = dir.path().filename().string();
        if (!std::filesystem::exists(dir.path() / "presets.json")) continue;
        const presets::ParamPresetList list = library.list(native);
        if (list.entries.empty() || !list.problems.empty()) std::fprintf(stderr, "%s: not compiled in\n", native.c_str());
        CHECK(!list.entries.empty() && list.problems.empty());
        ++found;
    }
    CHECK(found >= 21);
    CHECK(library.list("no_such_plugin").entries.empty());
    return 0;
}

int rows() {
    api::PluginInfo p = facecat::opto();
    CHECK(preset_native(p) == "opto");
    p.id += "-mono";
    CHECK(preset_native(p) == "opto");
    p.format = api::PluginFormat::Vst3;
    CHECK(preset_native(p).empty());
    // Out of range and between steps: held to what the control can be.
    presets::ParamPresetList list;
    list.entries.push_back({"user:x", true, {"Odd", "", {{"gain", 500.0f}, {"mode", 0.7f}}}});
    list.keep = {"emphasis"};
    const std::vector<PresetRow> r = preset_rows(facecat::opto(), list);
    CHECK(r.size() == 2 && r[1].values.at("gain") == 40.0f && r[1].values.at("mode") == 1.0f);
    CHECK(r[1].values.count("emphasis") == 0 && r[0].values.count("quality") == 0);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (rows() || factory_files() || load_and_undo() || bar() || no_bar()) return 1;
    std::printf("insert presets: ok\n");
    return 0;
}
