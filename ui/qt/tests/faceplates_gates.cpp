// SPDX-License-Identifier: GPL-3.0-or-later
//
// test_faceplates: Controls drawn only while another parameter lets them act.
#include "faceplates_common.h"

namespace faceplates {

// AS Finisher (Master): the Loudness, Tilt and Level knobs (ADR-0356
// sections 16, 17) are on the panel, gated on the engine's Modern step like
// the Track's macros, and the engine they answer to is printed ungated.
int finisher_master_panel() {
    const FaceRack* fm = nullptr;
    for (const FaceRack& r : face_racks())
        if (std::string(r.native) == "finisher") fm = &r;
    CHECK(fm != nullptr);
    const FaceControl* engine = nullptr;
    for (const FaceControl& c : fm->controls)
        if (std::string(c.key) == "engine") engine = &c;
    CHECK(engine != nullptr && engine->kind == FaceControlKind::Selector && engine->enabled_key[0] == '\0');
    const std::string src = slurp_sources("finisher");
    const char* const knobs[][2] = {{"loud", "Loudness"}, {"tilt", "Tilt"}, {"trim", "Level"}};
    for (const auto& kn : knobs) {
        const FaceControl* k = nullptr;
        for (const FaceControl& c : fm->controls) k = std::string(c.key) == kn[0] ? &c : k;
        CHECK(k != nullptr && std::string(k->enabled_key) == "engine" && k->enabled_step == 1);
        CHECK(src.find(std::string("{\"") + kn[0] + "\", \"" + kn[1] + "\"") != std::string::npos);
    }
    return 0;
}

// AS Track Finisher: the engine is always printed and explicit; the macros
// answer to Modern only, so on Classic they are not drawn (the id and its value
// stay), take no input, and follow the engine the moment it changes.
int finisher_track_panel() {
    const FaceRack* ft = nullptr;
    for (const FaceRack& r : face_racks())
        if (std::string(r.native) == "finisher_track") ft = &r;
    CHECK(ft != nullptr);
    const std::string source = slurp_sources("finisher_track");
    const FaceControl* engine = nullptr;
    int gated = 0;
    for (const FaceControl& c : ft->controls) {
        if (std::string(c.key) == "engine") engine = &c;
        if (c.enabled_key[0] == '\0') continue;
        ++gated;
        // Gated on a parameter that is itself on the panel, ungated, and a choice that has that step.
        CHECK(std::string(c.enabled_key) == "engine" && c.enabled_step == 1);
        CHECK(source.find(std::string("FIN_MACRO_PARAM(\"") + c.key + "\"") != std::string::npos);
    }
    CHECK(gated == 4);
    CHECK(engine != nullptr && engine->kind == FaceControlKind::Selector && engine->enabled_key[0] == '\0');
    CHECK(engine->marks.size() == 2 && engine->marks[0] == "CLASSIC" && engine->marks[1] == "MODERN");
    for (const char* id : {"body", "bite", "smash", "space"}) {
        bool found = false;
        for (const FaceControl& c : ft->controls) found = found || std::string(c.key) == id;
        CHECK(found);
    }

    ClarityRig r(2, {facecat::rack_entry(*ft)});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    QQuickItem* rack = named(r.root, k("faceplate_rack"));
    CHECK(rack != nullptr && rack->isVisible());
    // A session that never stored the engine reads Classic, the first step.
    CHECK(step(r, "engine") == 0);
    QQuickItem* body = named(rack, k("faceKnob_body"));
    QQuickItem* depth = named(rack, k("faceKnob_depth"));
    CHECK(body != nullptr && !body->isVisible() && !body->isEnabled());
    // What Classic shows is live as it was.
    CHECK(depth != nullptr && depth->isEnabled());
    CHECK(named(rack, k("faceSelector_engine"))->isEnabled());
    // A knob that is not drawn takes no drag.
    const double before = position(r, "body");
    drag_up(r, body, 40);
    CHECK(position(r, "body") == before);

    r.inserts.paramStep(k("engine"), 1);
    r.settle();
    CHECK(step(r, "engine") == 1);
    for (const char* id : {"body", "bite", "smash", "space"}) {
        CHECK(named(rack, k("faceKnob_") + k(id))->isVisible());
        CHECK(named(rack, k("faceKnob_") + k(id))->isEnabled());
    }
    drag_up(r, body, 40);
    CHECK(position(r, "body") > before + 0.05);

    r.inserts.paramStep(k("engine"), 0);
    r.settle();
    CHECK(!body->isEnabled() && !body->isVisible());
    // The value set on Modern is kept while the knob is away.
    CHECK(position(r, "body") > before + 0.05);
    return 0;
}

// AS Track Finisher on Modern: a macro is drawn only on a role that has a path
// for it, and on no other nor with no role (plugins/native/finisher's
// test_controls_answer holds the same table against the processor's data).
int finisher_track_roles() {
    const FaceRack* ft = rack_of("finisher_track");
    CHECK(ft != nullptr);
    const std::pair<const char*, std::vector<int>> table[] = {
        {"body", {3}}, {"bite", {3, 5}}, {"smash", {1, 2, 7, 17}}, {"space", {5}}};
    for (const auto& row : table) {
        const FaceControl* c = nullptr;
        for (const FaceControl& each : ft->controls) c = std::string(each.key) == row.first ? &each : c;
        CHECK(c != nullptr && std::string(c->among_key) == "role" && c->among == row.second);
    }
    // The role is a parameter of the processor that the panel does not carry.
    std::vector<api::PluginParam> params = facecat::rack_entry(*ft).params;
    params.push_back(facecat::choice("role", "Role", std::vector<std::string>(19, "ROLE"), ""));
    ClarityRig r(2, {facecat::entry(ft->native, ft->name, std::move(params), ft->meter)});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    QQuickItem* rack = named(r.root, k("faceplate_rack"));
    CHECK(rack != nullptr);
    r.inserts.paramStep(k("engine"), 1);
    r.settle();
    // Drawn and taking input, or neither: never a greyed knob.
    const auto live = [&](const char* id) {
        const QQuickItem* knob = named(rack, k("faceKnob_") + k(id));
        return knob->isVisible() && knob->isEnabled();
    };
    const auto gone = [&](const char* id) {
        const QQuickItem* knob = named(rack, k("faceKnob_") + k(id));
        return !knob->isVisible() && !knob->isEnabled();
    };
    for (const char* id : {"body", "bite", "smash", "space"}) CHECK(named(rack, k("faceKnob_") + k(id)) != nullptr);
    CHECK(step(r, "role") == 0);
    CHECK(gone("body") && gone("bite") && gone("smash") && gone("space"));
    r.inserts.paramStep(k("role"), 3);  // Bass
    r.settle();
    CHECK(live("body") && live("bite") && gone("smash") && gone("space"));
    r.inserts.paramStep(k("role"), 5);  // Snare
    r.settle();
    CHECK(gone("body") && live("bite") && gone("smash") && live("space"));
    r.inserts.paramStep(k("role"), 1);  // Vocal lead
    r.settle();
    CHECK(gone("body") && gone("bite") && live("smash") && gone("space"));
    // Classic takes them away whatever the role.
    r.inserts.paramStep(k("engine"), 0);
    r.settle();
    CHECK(gone("smash"));
    return 0;
}

// AS Limiter: TRUE PEAK acts at every look-ahead, 0 included (the instant limiter
// listens between the samples, limiter_instant.h), so it is always on the panel.
// It was hidden at 0 while the switch did nothing there.
int limiter_true_peak() {
    const FaceRack* lim = rack_of("limiter");
    CHECK(lim != nullptr);
    const FaceControl* tp = nullptr;
    for (const FaceControl& each : lim->controls) tp = std::string(each.key) == "true_peak" ? &each : tp;
    CHECK(tp != nullptr && tp->from_key[0] == '\0' && tp->enabled_key[0] == '\0');
    ClarityRig r(2, {facecat::rack_entry(*lim)});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    QQuickItem* rack = named(r.root, k("faceplate_rack"));
    CHECK(rack != nullptr);
    QQuickItem* sw = named(rack, k("faceToggle_true_peak"));
    CHECK(sw != nullptr);
    const auto look = [&](double position) {
        r.inserts.paramBegin();
        r.inserts.paramPosition(k("lookahead"), position);
        r.inserts.paramEnd();
        r.settle();
    };
    look(0.5);
    CHECK(sw->isVisible() && sw->isEnabled());
    look(0.0);
    CHECK(sw->isVisible() && sw->isEnabled());
    look(0.2);
    CHECK(sw->isVisible() && sw->isEnabled());
    return 0;
}

// AS Tube: SAG belongs to the output stage, which is not run with IRON at 0;
// the knob is drawn only once IRON is off its stop.
int tube_sag() {
    const FaceRack* tube = rack_of("tube");
    CHECK(tube != nullptr);
    const FaceControl* sag = nullptr;
    for (const FaceControl& each : tube->controls) sag = std::string(each.key) == "sag" ? &each : sag;
    CHECK(sag != nullptr && std::string(sag->from_key) == "transformer" && sag->from_position > 0.0 &&
          sag->from_position < 0.01);
    ClarityRig r(2, {facecat::rack_entry(*tube)});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    QQuickItem* rack = named(r.root, k("faceplate_rack"));
    CHECK(rack != nullptr);
    QQuickItem* knob = named(rack, k("faceKnob_sag"));
    CHECK(knob != nullptr);
    const auto iron = [&](double position) {
        r.inserts.paramBegin();
        r.inserts.paramPosition(k("transformer"), position);
        r.inserts.paramEnd();
        r.settle();
    };
    iron(0.0);
    CHECK(!knob->isVisible() && !knob->isEnabled());
    iron(0.3);
    CHECK(knob->isVisible() && knob->isEnabled());
    return 0;
}

}  // namespace faceplates
