// SPDX-License-Identifier: GPL-3.0-or-later
//
// test_faceplates: AS Tonal Trim draws, on the faceplate and in the plain
// controls, only what the mode in force reads (processor.cpp).
#include <QStringList>

#include "scenes/faceplate_catalog_units.h"
#include "faceplates_common.h"

namespace faceplates {

namespace {

const char* const kAdaptiveOnly[] = {"depth", "range", "speed", "tonal", "target", "low", "high", "stereo"};
const char* const kMatchOnly[] = {"match_depth", "match_range", "match_average", "match_band", "role", "match_lock"};

QStringList listed(ClarityRig& r) {
    QStringList keys;
    for (const QVariant& s : r.inserts.panelSections())
        for (const QVariant& p : s.toMap().value(k("params")).toList()) keys << p.toMap().value(k("key")).toString();
    return keys;
}

}  // namespace

int trim_modes_panel() {
    ClarityRig r(2, {*facecat::real_entry("tonaltrim")});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    QQuickItem* rack = named(r.root, k("faceplate_rack"));
    CHECK(rack != nullptr && rack->isVisible());
    // A choice, a knob or a switch: the item that carries the parameter.
    const auto drawn = [&](const char* key) {
        for (const char* prefix : {"faceKnob_", "faceSelector_", "faceToggle_"})
            if (QQuickItem* item = named(rack, k(prefix) + k(key))) return item->isVisible();
        std::fprintf(stderr, "  %s has no control\n", key);
        return false;
    };
    const auto mode_is = [&](int mode) {
        r.inserts.paramStep(k("mode"), mode);
        r.settle();
        const bool match = mode == 1;
        const QStringList keys = listed(r);
        for (const char* key : kAdaptiveOnly)
            if (drawn(key) == match || keys.contains(k(key)) == match) return false;
        for (const char* key : kMatchOnly)
            if (drawn(key) != match || keys.contains(k(key)) != match) return false;
        return drawn("mode") && drawn("match") && keys.contains(k("mode")) && keys.contains(k("match"));
    };
    CHECK(mode_is(0));
    CHECK(mode_is(1));
    CHECK(overlapping_words(r.root, rack, "tonaltrim match") == 0);
    // Match band Mix is the whole band: the role picks nothing.
    r.inserts.paramStep(k("match_band"), 1);
    r.settle();
    CHECK(!drawn("role") && !listed(r).contains(k("role")) && drawn("match_band"));
    r.inserts.paramStep(k("match_band"), 0);
    CHECK(mode_is(0));
    CHECK(overlapping_words(r.root, rack, "tonaltrim adaptive") == 0);
    return 0;
}

}  // namespace faceplates
