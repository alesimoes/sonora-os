// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a rack faceplate says about its bands and its values: the multiband's
// table (plugin_face_racks_rest.cpp) keeps every control of a band in that
// band's two columns and colour, and every knob of every rack prints the value
// it stands at (FaceplateRack.qml, faceValue_), over a scale that is its
// parameter's own values (plugin_face_marks.h), never a bare 0 to 10.
#include <QGuiApplication>
#include <QQuickItem>
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "clarity_rig.h"
#include "plugin_face_marks.h"
#include "plugin_faceplate.h"
#include "scenes/faceplate_catalog.h"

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

// The multiband: two columns a band, in band order, every control of a band in its
// colour, the make-up with the scale of its real range, nothing called BAND n that is
// a threshold, and band 4 answering with 4 bands only.
int multiband_named() {
    const FaceRack* mb = nullptr;
    for (const FaceRack& r : face_racks())
        if (std::string(r.native) == "multiband") mb = &r;
    CHECK(mb != nullptr && mb->controls.size() == 32);
    int slot[4] = {0, 0, 0, 0};
    for (const FaceControl& c : mb->controls) {
        const std::string key = c.key;
        CHECK(std::string(c.label).rfind("BAND", 0) != 0);
        const int at = slot[c.row]++;
        if (key[0] != 'b' || key[2] != '_') continue;
        const int band = key[1] - '0';
        CHECK(c.band == band && at / 2 == band - 1);
        CHECK((std::string(c.enabled_key) == "bands") == (band == 4));
        if (key.substr(3) == "makeup") CHECK((c.marks == std::vector<std::string>{"-12", "0", "+12", "+24"}));
    }
    for (int n : slot) CHECK(n == 8);
    return 0;
}

// A scale worked out from the plug-in: the values the travel passes through.
int own_marks() {
    CHECK(face_mark(0.05f) == "0.05" && face_mark(3.873f) == "3.9" && face_mark(34.09f) == "34");
    CHECK(face_mark(300.0f) == "300" && face_mark(1000.0f) == "1k" && face_mark(2828.4f) == "2.8k");
    CHECK(face_mark(0.0f) == "0" && face_mark(-20.0f) == "-20");
    api::PluginInfo info;
    api::PluginParam p;
    p.key = "attack";
    p.min = 0.05f;
    p.max = 300.0f;
    p.unit = "ms";
    p.flags = api::kParamLogarithmic;
    info.params = {p};
    // 0.05 * 6000^(i / 4).
    CHECK((face_marks(info, "attack") == std::vector<std::string>{"0.05", "0.44", "3.9", "34", "300"}));
    CHECK(face_marks(info, "none").empty());
    // A VST3 value is normalised and reads in per cent; its scale too.
    info.format = api::PluginFormat::Vst3;
    CHECK((face_marks(info, "attack") == std::vector<std::string>{"0", "25", "50", "75", "100"}));
    return 0;
}

// The gate draws only the controls its mode reads, the saturator its split only
// in the exciter.
int only_what_acts() {
    const auto control = [](const char* native, const char* key) -> const FaceControl* {
        for (const FaceRack& r : face_racks()) {
            if (std::string(r.native) != native) continue;
            for (const FaceControl& c : r.controls)
                if (std::string(c.key) == key) return &c;
        }
        return nullptr;
    };
    const struct { const char* native; const char* key; int step; } rows[] = {
        {"gate", "hold", 0}, {"gate", "hysteresis", 0}, {"gate", "ratio", 1}, {"gate", "knee", 1}, {"saturator", "focus", 1}};
    for (const auto& row : rows) {
        const FaceControl* c = control(row.native, row.key);
        CHECK(c != nullptr && std::string(c->enabled_key) == "mode" && c->enabled_step == row.step);
    }
    return 0;
}

// The rack's entry holds only the drawn controls. A choice they are gated on and
// the panel does not draw (AS Multiband's band count) must be added, or the
// gated controls are never drawn.
api::PluginInfo with_gates(const FaceRack& rack) {
    api::PluginInfo info = facecat::rack_entry(rack);
    for (const FaceControl& c : rack.controls) {
        const std::string gate = c.enabled_key;
        const bool has = std::any_of(info.params.begin(), info.params.end(),
                                     [&](const api::PluginParam& p) { return p.key == gate; });
        if (gate.empty() || has) continue;
        std::vector<std::string> steps;
        for (int i = 0; i <= std::max(c.enabled_step, 1); ++i) steps.push_back(std::to_string(i));
        info.params.push_back(facecat::choice(c.enabled_key, c.enabled_key, steps, ""));
        info.params.back().index = static_cast<uint32_t>(info.params.size() - 1);
    }
    return info;
}

// Every knob drawn on a rack prints its value on the panel, in the model's words, and
// follows the hand.
int values_printed() {
    for (const char* native : {"eq", "multiband", "compressor", "gate", "limiter", "varimu", "tube", "transient"}) {
        const FaceRack* rack = nullptr;
        for (const FaceRack& r : face_racks())
            if (std::string(r.native) == native) rack = &r;
        CHECK(rack != nullptr);
        ClarityRig r(2, {with_gates(*rack)});
        CHECK(r.open("mix", 1600, 900));
        r.show_panel(0);
        const auto model_text = [&](const char* key) {
            return r.inserts.panelValues().value(k(key)).toMap().value(k("text")).toString();
        };
        for (const FaceControl& c : rack->controls) {
            if (c.kind != FaceControlKind::BigKnob && c.kind != FaceControlKind::SmallKnob) continue;
            QQuickItem* value = named(r.root, k("faceValue_") + k(c.key));
            CHECK(value != nullptr);
            // A knob drawn only in a mode is looked at in that mode.
            if (c.enabled_key[0] != '\0') r.inserts.paramStep(k(c.enabled_key), c.enabled_step);
            if (!c.among.empty()) r.inserts.paramStep(k(c.among_key), c.among.front());
            if (c.from_key[0] != '\0') {
                r.inserts.paramBegin();
                r.inserts.paramPosition(k(c.from_key), 1.0);
                r.inserts.paramEnd();
            }
            r.settle();
            if (!value->isVisible()) std::fprintf(stderr, "  %s: %s is not drawn\n", native, c.key);
            CHECK(value->isVisible());
            CHECK(!model_text(c.key).isEmpty() && value->property("text").toString() == model_text(c.key));
        }
        const char* first = rack->controls.front().key;
        const QString before = model_text(first);
        r.inserts.paramBegin();
        r.inserts.paramPosition(k(first), 0.9);
        r.inserts.paramEnd();
        r.settle();
        CHECK(model_text(first) != before);
        CHECK(named(r.root, k("faceValue_") + k(first))->property("text").toString() == model_text(first));
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (multiband_named() || own_marks() || only_what_acts() || values_printed()) return 1;
    std::printf("face values: ok\n");
    return 0;
}
