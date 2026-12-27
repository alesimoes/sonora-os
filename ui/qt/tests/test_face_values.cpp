// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a rack faceplate says about its bands and its values: the multiband's
// table (plugin_face_racks_rest.cpp) keeps every control of a band in that
// band's two columns and colour, and the knobs of the equalizer and the
// multiband print the value they stand at (FaceplateRack.qml, faceValue_).
#include <QGuiApplication>
#include <QQuickItem>
#include <cstdio>
#include <string>
#include <vector>

#include "clarity_rig.h"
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

// Every knob of the equalizer and the multiband prints its value on the panel, in the
// model's words, and follows the hand.
int values_printed() {
    for (const char* native : {"eq", "multiband"}) {
        const FaceRack* rack = nullptr;
        for (const FaceRack& r : face_racks())
            if (std::string(r.native) == native) rack = &r;
        CHECK(rack != nullptr);
        ClarityRig r(2, {facecat::rack_entry(*rack)});
        CHECK(r.open("mix", 1600, 900));
        r.show_panel(0);
        const auto model_text = [&](const char* key) {
            return r.inserts.panelValues().value(k(key)).toMap().value(k("text")).toString();
        };
        for (const FaceControl& c : rack->controls) {
            if (c.kind != FaceControlKind::BigKnob && c.kind != FaceControlKind::SmallKnob) continue;
            QQuickItem* value = named(r.root, k("faceValue_") + k(c.key));
            CHECK(value != nullptr && value->isVisible());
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
    if (multiband_named() || values_printed()) return 1;
    std::printf("face values: ok\n");
    return 0;
}
