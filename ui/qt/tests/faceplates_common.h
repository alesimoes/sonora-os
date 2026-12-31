// SPDX-License-Identifier: GPL-3.0-or-later
//
// What test_faceplates' files share: the check, the helpers that put a control
// under the hand, and each file's areas.
#pragma once

#include <QGuiApplication>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <utility>

#include "clarity_rig.h"
#include "faceplate_words.h"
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

namespace faceplates {

inline api::PluginInfo plain() {
    api::PluginInfo p = facecat::entry("x", "Plain", {facecat::knob("gain", "Gain", -12.0f, 12.0f, 0.0f, "dB", "")},
                                       false);
    p.id = "urn:other:plain";
    p.vendor = "Someone";
    return p;
}

inline std::string slurp_sources(const std::string& native) {
    // The track finisher's parameters are declared with the master's (finisher/src/param_tables.cpp).
    std::string all = native == "finisher_track" ? slurp_sources("finisher") : std::string();
    const auto dir = std::filesystem::path(SONORA_SOURCE_DIR) / "plugins" / "native" / native / "src";
    for (const auto& f : std::filesystem::directory_iterator(dir)) {
        std::ifstream in(f.path());
        std::stringstream s;
        s << in.rdbuf();
        all += s.str();
    }
    return all;
}

inline double position(ClarityRig& r, const char* key) {
    return r.inserts.panelValues().value(k(key)).toMap().value(k("position")).toDouble();
}

inline int step(ClarityRig& r, const char* key) {
    return r.inserts.panelValues().value(k(key)).toMap().value(k("step")).toInt();
}

inline void click(ClarityRig& r, QQuickItem* item, Qt::KeyboardModifiers mods = {}) {
    QTest::mouseClick(&r.view, Qt::LeftButton, mods, centre(item));
    r.settle();
}

inline void drag_up(ClarityRig& r, QQuickItem* item, int by) {
    const QPoint from = centre(item);
    QTest::mousePress(&r.view, Qt::LeftButton, {}, from);
    QTest::mouseMove(&r.view, from - QPoint(0, by / 2));
    QTest::mouseMove(&r.view, from - QPoint(0, by));
    QTest::mouseRelease(&r.view, Qt::LeftButton, {}, from - QPoint(0, by));
    r.settle();
}

inline const FaceRack* rack_of(const char* native) {
    for (const FaceRack& r : face_racks())
        if (std::string(r.native) == native) return &r;
    return nullptr;
}

// faceplates_tables.cpp
int choosing();
int bands_named();
int racks();
int retired_not_listed();
// faceplates_panel.cpp
int panel();
int band_strip();
int words_clear();
// faceplates_dynamics.cpp
int band_dynamics();
// faceplates_units.cpp
int echo_panel();
int tape_panel();
int dehum_panel();
int bass_mono_panel();
int meter_windows();
// faceplates_gates.cpp
int finisher_master_panel();
int finisher_track_panel();
int finisher_track_roles();
int limiter_true_peak();
int tube_sag();
int trim_modes_panel();
// faceplates_heads.cpp
int head_keys();

}  // namespace faceplates
