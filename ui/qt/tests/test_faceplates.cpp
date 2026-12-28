// SPDX-License-Identifier: GPL-3.0-or-later
//
// The hardware-style faceplates of the insert panel (plugin_faceplate.h,
// FaceplateView.qml):
//   - which catalog entry gets which faceplate, and that an entry missing a
//     parameter the panel carries, or any other plug-in, gets none;
//   - the panel leads with the faceplate, widens for it, and lists under it
//     only the parameters it does not carry; "Controls" brings the generic
//     sections back, and a plug-in with no faceplate never sees the switch;
//   - each kind of control moves its parameter through the model: a knob by
//     a drag (and one printed against its parameter the other way), a bat
//     toggle, the ratio buttons with Shift for "all buttons", a selector by
//     its printed position and by its handle, the POWER switch as bypass;
//   - the meter says NO DATA until a frame arrives, then reads it.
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

namespace {

api::PluginInfo plain() {
    api::PluginInfo p = facecat::entry("x", "Plain", {facecat::knob("gain", "Gain", -12.0f, 12.0f, 0.0f, "dB", "")},
                                       false);
    p.id = "urn:other:plain";
    p.vendor = "Someone";
    return p;
}

int choosing() {
    const Faceplate* f = faceplate_for(facecat::opto());
    CHECK(f != nullptr && std::string(f->kind) == "lume" && std::string(f->product) == "AS-2A");
    CHECK(std::string(faceplate_for(facecat::fet())->kind) == "talon");
    CHECK(std::string(faceplate_for(facecat::passiveeq())->kind) == "aurea");
    CHECK(std::string(faceplate_for(facecat::tape())->kind) == "tape");
    CHECK(std::string(faceplate_for(facecat::echo())->kind) == "echo");
    CHECK(std::string(faceplate_for(facecat::dehum())->kind) == "dehum");
    // A format whose id is not the URI: the vendor and the name decide.
    api::PluginInfo vst = facecat::fet();
    vst.id = "ABCDEF0123456789";
    CHECK(faceplate_for(vst) != nullptr);
    vst.vendor = "Someone else";
    CHECK(faceplate_for(vst) == nullptr);
    // The mono bundle a mono track gets ("<name>-mono", "... (mono)") has the same faceplate.
    api::PluginInfo mono = facecat::opto();
    mono.id = "urn:sonora:native:opto-mono";
    mono.name = "AS-2A (mono)";
    CHECK(faceplate_for(mono) != nullptr && faceplate_for(mono)->kind == "lume");
    mono.id = "0123456789ABCDEF";
    CHECK(faceplate_for(mono) != nullptr);
    // A parameter the panel carries is missing: no faceplate, the generic panel.
    api::PluginInfo cut = facecat::opto();
    cut.params.erase(cut.params.begin() + 1);   // peak_reduction (the first is the bundle's enable switch)
    CHECK(faceplate_for(cut) == nullptr);
    CHECK(faceplate_for(plain()) == nullptr);
    // A panel prints the plugin's own "AS <Name>" or "AS-<number>" (owner, 2026-12-07).
    for (const Faceplate& each : faceplates())
        CHECK(each.product.rfind("AS", 0) == 0 && each.product == each.name);
    return 0;
}

std::string slurp_sources(const std::string& native) {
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

// The rack faceplates: every one is chosen for its processor, refused when a
// control's parameter is missing, and every key a faceplate (drawn or rack)
// puts under the hand is a parameter id in that processor's own source: a
// table that drifted from the processor would fall back to the generic panel
// for ever, silently.
// A band's controls are one colour and one column, and no two controls of the
// mastering console carry the same name (it had two knobs called FREQ).
int bands_named() {
    const FaceRack* eq = nullptr;
    const FaceRack* master = nullptr;
    for (const FaceRack& r : face_racks()) {
        if (std::string(r.native) == "eq") eq = &r;
        if (std::string(r.native) == "mastering") master = &r;
    }
    CHECK(eq != nullptr && master != nullptr);
    const auto find = [](const FaceRack& r, const std::string& key) -> const FaceControl* {
        for (const FaceControl& c : r.controls)
            if (key == c.key) return &c;
        return nullptr;
    };
    // The equalizer: the node numbers of its response graph, band by band.
    const std::pair<const char*, int> eq_bands[] = {{"hpf", 1},   {"lpf", 2},   {"low_shelf", 3}, {"high_shelf", 4},
                                                    {"bell1", 5}, {"bell2", 6}, {"bell3", 7},     {"bell4", 8}};
    for (const auto& [prefix, band] : eq_bands) {
        int found = 0;
        for (const FaceControl& c : eq->controls) {
            if (std::string(c.key).rfind(std::string(prefix) + "_", 0) != 0) continue;
            CHECK(c.band == band);
            ++found;
        }
        CHECK(found >= 3);
    }
    CHECK(find(*eq, "output")->band == 0 && find(*eq, "mode")->band == 0);
    // The mastering console: four tone bands, each mid's frequency under its gain.
    const char* gains[] = {"low_gain", "lowmid_gain", "highmid_gain", "high_gain"};
    for (int i = 0; i < 4; ++i) {
        CHECK(find(*master, gains[i]) != nullptr && find(*master, gains[i])->band == i + 1);
        CHECK(std::string(master->controls[static_cast<std::size_t>(i)].key) == gains[i]);
    }
    const FaceControl* lm = find(*master, "lowmid_freq");
    const FaceControl* hm = find(*master, "highmid_freq");
    CHECK(lm != nullptr && lm->band == 2 && lm->column == 1 && hm != nullptr && hm->band == 3 && hm->column == 2);
    std::set<std::string> labels;
    int row0 = 0;
    for (const FaceControl& c : master->controls) {
        CHECK(labels.insert(c.label).second);
        if (c.row == 0) ++row0;
    }
    // A pinned control stands under a row-0 control that exists, in a row of pinned ones only.
    for (const FaceControl& c : master->controls) {
        if (c.column < 0) continue;
        CHECK(c.column < row0 && c.row == 1);
    }
    for (const FaceControl& c : master->controls) CHECK(c.row != 1 || c.column >= 0);
    return 0;
}

int racks() {
    CHECK(face_racks().size() == 43);
    std::set<std::string> products;
    for (const FaceRack& r : face_racks()) {
        const api::PluginInfo info = facecat::rack_entry(r);
        const Faceplate* f = faceplate_for(info);
        CHECK(f != nullptr && f->kind == "rack" && f->rack == &r && f->required.size() == r.controls.size() + r.detail.size());
        api::PluginInfo cut = info;
        cut.params.pop_back();
        CHECK(faceplate_for(cut) == nullptr);
        // The entry has one parameter more than the faceplate needs: the bundle's enable switch.
        CHECK(info.params.size() == r.controls.size() + r.detail.size() + 1);
        CHECK(products.insert(r.product).second);
        CHECK(r.units >= 2 && r.units <= 4);
        // A readout window names meters the processor itself declares.
        for (const char* id : {r.readout, r.bar, r.trigger})
            if (id[0] != '\0') CHECK(slurp_sources(r.native).find(std::string("\"") + id + "\"") != std::string::npos);
        CHECK((r.readout[0] == '\0') == (r.bar[0] == '\0'));
        // A big knob has its scale printed, the table's or the parameter's own values
        // (plugin_face_marks.h; test_face_values holds those), and a dial its values.
        for (const FaceControl& c : r.controls) {
            const std::size_t own = c.kind == FaceControlKind::BigKnob && c.marks.empty()
                                        ? face_marks(info, c.key).size() : c.marks.size();
            if (c.kind == FaceControlKind::BigKnob || c.kind == FaceControlKind::Dial) CHECK(own >= 4);
        }
        // A selector prints one position per step of its choice.
        for (const FaceControl& c : r.controls)
            if (c.kind == FaceControlKind::Selector || c.kind == FaceControlKind::Dial) CHECK(c.marks.size() >= 2);
    }
    // The equalizer and the units with a side-chain carry every
    // parameter of their processor: nothing of theirs is left to the generic
    // list alone (bypass is the panel's IN, quality the title strip's menu).
    for (const char* whole : {"eq", "gate", "compressor", "reverb", "limiter", "saturator", "cab"}) {
        const std::string source = slurp_sources(whole);
        const FaceRack* rack = nullptr;
        for (const FaceRack& r : face_racks())
            if (std::string(r.native) == whole) rack = &r;
        CHECK(rack != nullptr);
        std::set<std::string> carried = {"bypass", "quality"};
        for (const FaceControl& c : rack->controls) carried.insert(c.key);
        for (const FaceControl& c : rack->detail) carried.insert(c.key);
        for (const char* key : rack->variant_params) carried.insert(key);
        // Every parameter id the processor's kParams table names: {"id", "Name", Unit::... or helper("id", "Name"...
        std::size_t at = source.find("kParams[");
        CHECK(at != std::string::npos);
        const std::size_t end = source.find("};", at);
        const std::string table = source.substr(at, end - at);
        std::size_t q = 0;
        while ((q = table.find("\"", q)) != std::string::npos) {
            const std::size_t close = table.find("\"", q + 1);
            const std::string word = table.substr(q + 1, close - q - 1);
            // An id is the first string of an entry: after "{" or "(" and before a comma and a display name.
            const bool first = q > 0 && (table[q - 1] == '{' || table[q - 1] == '(');
            if (first && !word.empty() && carried.count(word) == 0) {
                std::fprintf(stderr, "FAIL %s (%s) does not carry the parameter \"%s\"\n", rack->product, whole,
                             word.c_str());
                return 1;
            }
            q = close + 1;
        }
    }
    for (const Faceplate& f : faceplates()) {
        const std::string source = slurp_sources(f.native);
        CHECK(!source.empty());
        for (const std::string& key : f.required) {
            // A key a macro builds ("b1" "_threshold", the multiband's bands) is found as its prefix and its suffix.
            const std::size_t us = key.find('_');
            const bool built = us != std::string::npos && source.find("\"" + key.substr(0, us) + "\"") != std::string::npos &&
                               source.find("\"" + key.substr(us) + "\"") != std::string::npos;
            if (!built && source.find("\"" + key + "\"") == std::string::npos) {
                std::fprintf(stderr, "FAIL %s: plugins/native/%s has no parameter \"%s\"\n", f.product.c_str(),
                             f.native.c_str(), key.c_str());
                return 1;
            }
        }
    }
    return 0;
}

double position(ClarityRig& r, const char* key) {
    return r.inserts.panelValues().value(k(key)).toMap().value(k("position")).toDouble();
}
int step(ClarityRig& r, const char* key) {
    return r.inserts.panelValues().value(k(key)).toMap().value(k("step")).toInt();
}
void click(ClarityRig& r, QQuickItem* item, Qt::KeyboardModifiers mods = {}) {
    QTest::mouseClick(&r.view, Qt::LeftButton, mods, centre(item));
    r.settle();
}
void drag_up(ClarityRig& r, QQuickItem* item, int by) {
    const QPoint from = centre(item);
    QTest::mousePress(&r.view, Qt::LeftButton, {}, from);
    QTest::mouseMove(&r.view, from - QPoint(0, by / 2));
    QTest::mouseMove(&r.view, from - QPoint(0, by));
    QTest::mouseRelease(&r.view, Qt::LeftButton, {}, from - QPoint(0, by));
    r.settle();
}

int panel() {
    ClarityRig r(2, {facecat::opto(), facecat::fet(), facecat::passiveeq(), plain(),
                     facecat::rack_entry(face_racks().front())});
    CHECK(r.open("mix", 1600, 900));

    // SN-Lume leads its panel, which is as wide as a panel gets.
    r.show_panel(0);
    CHECK(r.inserts.panelFaceplate() == k("lume"));
    QQuickItem* lume = named(r.root, k("faceplate_lume"));
    QQuickItem* face = named(r.root, k("faceplateView"));
    CHECK(lume != nullptr && lume->isVisible() && face != nullptr && face->height() > 100);
    CHECK(face->width() > kPanelDefaultWidth);
    // Nothing it carries is listed again under it; quality is in the title strip.
    CHECK(named(r.root, k("param_quality")) == nullptr && named(r.root, k("param_gain")) == nullptr);
    // Nor the bundle's own enable switch: POWER is that, through the insert's bypass.
    CHECK(named(r.root, k("param_lv2_enabled")) == nullptr);
    QQuickItem* quality = named(r.root, k("insertPanelQuality"));
    CHECK(quality != nullptr && quality->isVisible() && quality->property("current").toInt() == 0);
    r.inserts.paramStep(k("quality"), 2);
    r.settle();
    CHECK(quality->property("current").toInt() == 2);
    // The panel has a finish of its own, drawn over the paint.
    QQuickItem* finish = named(lume, k("facePanelFinish"));
    CHECK(finish != nullptr && finish->isVisible());
    // It never runs past the panel's edge, whatever the scale.
    CHECK(std::fabs(rect_in(r.root, lume).width() - face->width()) < 1.0);

    // A knob: a drag up turns the parameter up.
    const double gain = position(r, "gain");
    drag_up(r, named(r.root, k("faceKnob_gain")), 40);
    CHECK(position(r, "gain") > gain + 0.05);
    // A double-click types a value on the knob itself; text that is no value stays open, marked.
    QQuickItem* gain_knob = named(r.root, k("faceKnob_gain"));
    QQuickItem* typer = named(r.root, k("faceTyper_gain"));
    QQuickItem* typed = named(r.root, k("faceTyperInput_gain"));
    CHECK(typer != nullptr && typed != nullptr && !typer->isVisible());
    CHECK(QTest::qWaitForWindowActive(&r.view));
    QTest::mouseDClick(&r.view, Qt::LeftButton, {}, centre(gain_knob));
    r.settle();
    CHECK(typer->isVisible() && typed->hasActiveFocus());
    CHECK(typed->property("text").toString() == r.inserts.panelValues().value(k("gain")).toMap().value(k("text")).toString());
    typed->setProperty("text", k("not a value"));
    QTest::keyClick(&r.view, Qt::Key_Return);
    r.settle();
    CHECK(typer->isVisible() && typer->property("bad").toBool());
    typed->setProperty("text", k("20"));
    QTest::keyClick(&r.view, Qt::Key_Return);
    r.settle();
    CHECK(!typer->isVisible());
    CHECK(r.inserts.panelValues().value(k("gain")).toMap().value(k("text")).toString().contains(k("20")));

    // A bat toggle flips its two-step parameter, and back.
    CHECK(step(r, "mode") == 0);
    click(r, named(r.root, k("faceToggleArea_mode")));
    CHECK(step(r, "mode") == 1);
    click(r, named(r.root, k("faceToggleArea_mode")));
    CHECK(step(r, "mode") == 0);

    // The meter: no frame, no reading; a frame, and it names what it reads.
    QQuickItem* state = named(r.root, k("faceVuState"));
    QQuickItem* vu = named(r.root, k("faceVu"));
    CHECK(state != nullptr && vu != nullptr);
    CHECK(state->property("text").toString() == k("NO DATA") && !vu->property("valid").toBool());
    api::PluginTelemetry t;
    t.insert = r.inserts.controller().slot(0, 0).insert;
    t.sequence = 1;
    t.meter_mask = 0b111;
    t.meters = {6.0f, -12.0f, -16.0f};
    r.inserts.onTelemetry(t);
    QCoreApplication::processEvents();
    CHECK(vu->property("valid").toBool() && std::fabs(vu->property("value").toDouble() + 6.0) < 0.01);
    CHECK(state->property("text").toString() == k("GAIN REDUCTION"));
    // The selector turns the meter to the output against +4 dBu, then +10
    // (0 dBu at -18 dBFS: -16 dBFS is 2 dBu).
    click(r, named(r.root, k("faceMeterSelect")));
    CHECK(std::fabs(vu->property("value").toDouble() + 2.0) < 0.01);
    CHECK(state->property("text").toString().contains(k("+4")));
    click(r, named(r.root, k("faceMeterSelect_0")));
    CHECK(std::fabs(vu->property("value").toDouble() + 8.0) < 0.01);
    click(r, named(r.root, k("faceMeterSelect_1")));
    CHECK(state->property("text").toString() == k("GAIN REDUCTION"));

    // POWER is the insert's bypass.
    CHECK(!r.inserts.panelSlotInfo().value(k("bypass")).toBool());
    click(r, named(named(r.root, k("facePower")), k("faceToggleArea_host")));
    CHECK(r.inserts.panelSlotInfo().value(k("bypass")).toBool());

    // "Controls": the faceplate goes, every parameter is listed again.
    click(r, named(r.root, k("choice_panelView_1")));
    r.polish();
    CHECK(named(r.root, k("faceplate_lume")) == nullptr && named(r.root, k("param_gain")) != nullptr);
    CHECK(named(r.root, k("param_lv2_enabled")) != nullptr && named(r.root, k("param_quality")) != nullptr);
    // The choice is the panel's: opened again, it leads with the faceplate.
    r.inserts.closePanel();
    r.polish();

    // SN-Talon: the ratio buttons, Shift for every button in, and a knob
    // printed against its parameter.
    r.show_panel(1);
    CHECK(r.inserts.panelFaceplate() == k("talon") && named(r.root, k("faceplate_talon")) != nullptr);
    click(r, named(r.root, k("faceButton_ratio_2")));
    CHECK(step(r, "ratio") == 2);
    click(r, named(r.root, k("faceButton_ratio_0")), Qt::ShiftModifier);
    CHECK(step(r, "ratio") == 4);
    const double attack = position(r, "attack");
    drag_up(r, named(r.root, k("faceKnob_attack")), 30);
    CHECK(position(r, "attack") < attack - 0.05);
    r.inserts.closePanel();
    r.polish();

    // SN-Aurea: a selector by its printed position, then by its handle.
    r.show_panel(2);
    CHECK(r.inserts.panelFaceplate() == k("aurea") && named(r.root, k("faceplate_aurea")) != nullptr);
    click(r, named(r.root, k("faceSelectorMark_hf_freq_4")));
    CHECK(step(r, "hf_freq") == 4);
    QQuickItem* low = named(r.root, k("faceSelector_lf_freq"));
    // The insert starts at 60 Hz, not at the port's default.
    const int low_before = step(r, "lf_freq");
    const QPoint right_half = low->mapToScene(QPointF(low->width() * 0.8, low->height() / 2)).toPoint();
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, right_half);
    r.settle();
    CHECK(step(r, "lf_freq") == low_before + 1);
    // It has no meter of its own: nothing to read as silence.
    CHECK(named(r.root, k("faceVu")) == nullptr);
    // The mains knob makes the insert inactive, and active again; the fuse is a part.
    CHECK(named(r.root, k("faceFuse")) != nullptr);
    CHECK(r.inserts.panelSlotInfo().value(k("active")).toBool());
    click(r, named(r.root, k("faceMainsArea")));
    CHECK(!r.inserts.panelSlotInfo().value(k("active")).toBool());
    click(r, named(r.root, k("faceMainsArea")));
    CHECK(r.inserts.panelSlotInfo().value(k("active")).toBool());
    r.inserts.closePanel();
    r.polish();

    // A rack faceplate: laid out from its table, its name on it, its meter
    // there because the entry declares a gain reduction, a knob under the hand.
    r.show_panel(4);
    const FaceRack& first = face_racks().front();
    CHECK(r.inserts.panelFaceplate() == k("rack"));
    QQuickItem* rack = named(r.root, k("faceplate_rack"));
    CHECK(rack != nullptr && rack->isVisible());
    CHECK(named(rack, k("faceRackProduct"))->property("text").toString() == k(first.product));
    CHECK(named(rack, k("faceVu"))->isVisible() == first.meter);
    for (const FaceControl& c : first.controls) {
        QQuickItem* control = named(rack, (c.kind == FaceControlKind::Toggle ? k("faceToggle_")
                                           : c.kind == FaceControlKind::Selector || c.kind == FaceControlKind::Dial
                                                 ? k("faceSelector_") : k("face_")) +
                                              k(c.key));
        CHECK(control != nullptr && control->isVisible());
        // Every control is on the panel, none past its edge.
        const QRectF at = rect_in(r.root, control), panel_at = rect_in(r.root, rack);
        CHECK(at.left() >= panel_at.left() - 0.6 && at.right() <= panel_at.right() + 0.6 &&
              at.top() >= panel_at.top() - 0.6 && at.bottom() <= panel_at.bottom() + 0.6);
    }
    const std::string first_knob = first.controls.front().key;
    const double before = position(r, first_knob.c_str());
    drag_up(r, named(rack, k("faceKnob_") + k(first_knob.c_str())), 40);
    CHECK(position(r, first_knob.c_str()) > before + 0.05);
    r.inserts.closePanel();
    r.polish();

    // Any other plug-in: no faceplate, no switch, the generic panel as before.
    r.show_panel(3);
    CHECK(r.inserts.panelFaceplate().isEmpty());
    CHECK(named(r.root, k("faceplateView"))->height() == 0);
    CHECK(!named(r.root, k("insertPanelView"))->isVisible());
    CHECK(named(r.root, k("param_gain")) != nullptr && named(r.root, k("param_gain"))->isVisible());
    return 0;
}

// The equalizer's second unit: one band's own controls at a time, the band
// picked by its tab or on the graph, and a band listened to is said on every one.
int band_strip() {
    const FaceRack* eq = nullptr;
    for (const FaceRack& r : face_racks())
        if (std::string(r.native) == "eq") eq = &r;
    CHECK(eq != nullptr && eq->tabs.size() == 8);
    ClarityRig r(2, {facecat::rack_entry(*eq), facecat::fet()});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    QQuickItem* strip = named(r.root, k("faceBandStrip"));
    QQuickItem* rack = named(r.root, k("faceplate_rack"));
    CHECK(strip != nullptr && strip->isVisible() && rack != nullptr);
    CHECK(rect_in(r.root, strip).top() >= rect_in(r.root, rack).bottom() - 0.6);
    CHECK(rect_in(r.root, strip).bottom() <= rect_in(r.root, named(r.root, k("faceplateView"))).bottom() + 1.0);
    // Nothing of it is listed again in the plain controls below.
    CHECK(named(r.root, k("param_bell1_range")) == nullptr);
    for (const FaceBandTab& t : eq->tabs) {
        click(r, named(strip, k("faceBandTab_") + QString::number(t.band)));
        CHECK(named(strip, k("faceBandName"))->property("text").toString() == k(t.name).toUpper());
        const QRectF panel_at = rect_in(r.root, strip);
        for (const FaceControl& c : eq->detail) {
            const QString kind = c.kind == FaceControlKind::Toggle     ? k("faceToggle_")
                                 : c.kind == FaceControlKind::Selector ? k("faceSelector_")
                                                                       : k("face_");
            QQuickItem* control = named(strip, kind + k(c.key));
            CHECK((control != nullptr) == (c.band == t.band));
            if (control == nullptr) continue;
            const QRectF at = rect_in(r.root, control);
            CHECK(at.left() >= panel_at.left() && at.right() <= panel_at.right() && at.top() >= panel_at.top() &&
                  at.bottom() <= panel_at.bottom());
        }
        CHECK(overlapping_words(r.root, strip, t.name) == 0);
    }
    click(r, named(strip, k("faceBandTab_6")));
    CHECK(!named(strip, k("faceBandListening"))->isVisible());
    click(r, named(strip, k("faceToggleArea_bell2_listen")));
    CHECK(step(r, "bell2_listen") == 1);
    click(r, named(strip, k("faceBandTab_3")));
    CHECK(named(strip, k("faceBandListening"))->isVisible());
    CHECK(named(strip, k("faceBandListening"))->property("text").toString().contains(k("B2")));
    const double range = position(r, "low_shelf_range");
    drag_up(r, named(strip, k("faceKnob_low_shelf_range")), 30);
    CHECK(position(r, "low_shelf_range") > range + 0.05);
    // A unit without one has no room left for it.
    r.inserts.closePanel();
    r.polish();
    r.show_panel(1);
    CHECK(named(r.root, k("faceBandStrip")) == nullptr);
    return 0;
}

// No two printed words overlap on any rack faceplate nor on the two drawn ones that carry a
// lot of lettering (AS-2A and AS Tube EQ): the whole panel is checked, every pair, all reported.
int words_clear() {
    std::vector<api::PluginInfo> entries = {facecat::opto(), facecat::passiveeq(), facecat::channel()};
    for (const FaceRack& f : face_racks()) entries.push_back(facecat::rack_entry(f));
    int bad = 0;
    for (const api::PluginInfo& entry : entries) {
        ClarityRig r(2, {entry});
        CHECK(r.open("mix", 1600, 900));
        r.show_panel(0);
        QQuickItem* plate = named(r.root, k("faceplateView"));
        CHECK(plate != nullptr);
        bad += overlapping_words(r.root, plate, entry.name.c_str());
    }
    CHECK(bad == 0);
    return 0;
}

// AS Bass Mono: the curve window sits on the panel beside every control, and
// follows them: a knob turned moves the curve's input, the unit's bypass
// flattens it.
int bass_mono_panel() {
    const FaceRack* bm = nullptr;
    for (const FaceRack& r : face_racks())
        if (std::string(r.native) == "bass_mono") bm = &r;
    CHECK(bm != nullptr && std::string(bm->curve) == "bass_mono");
    ClarityRig r(2, {facecat::rack_entry(*bm)});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    QQuickItem* rack = named(r.root, k("faceplate_rack"));
    QQuickItem* window = named(rack, k("faceBassMonoWindow"));
    QQuickItem* curve = named(rack, k("faceBassMonoCurve"));
    CHECK(rack != nullptr && window != nullptr && window->isVisible() && curve != nullptr);
    // The controls and the window: all on the panel, none over the window.
    const QRectF panel_at = rect_in(r.root, rack), window_at = rect_in(r.root, window);
    CHECK(window_at.left() >= panel_at.left() && window_at.right() <= panel_at.right() &&
          window_at.top() >= panel_at.top() && window_at.bottom() <= panel_at.bottom());
    for (const FaceControl& c : bm->controls) {
        QQuickItem* control = named(rack, (c.kind == FaceControlKind::Dial     ? k("faceSelector_")
                                           : c.kind == FaceControlKind::Toggle ? k("faceToggle_")
                                                                               : k("face_")) +
                                              k(c.key));
        CHECK(control != nullptr && control->isVisible());
        const QRectF at = rect_in(r.root, control);
        CHECK(at.left() >= panel_at.left() && at.right() <= panel_at.right() && !at.intersects(window_at));
    }
    CHECK(std::fabs(curve->property("freqPosition").toDouble() - position(r, "freq")) < 1e-9);
    const double before = position(r, "freq");
    drag_up(r, named(rack, k("faceKnob_freq")), 40);
    CHECK(position(r, "freq") > before + 0.05);
    CHECK(std::fabs(curve->property("freqPosition").toDouble() - position(r, "freq")) < 1e-9);
    // A new insert is on Clean, folded at the dial (ADR-0388), and the window follows the switch.
    CHECK(curve->property("slopeStep").toInt() == 4 && curve->property("cleanOnDial").toBool());
    const QString at_dial = curve->property("foldText").toString();
    click(r, named(rack, k("faceToggleArea_clean_law")));
    CHECK(!curve->property("cleanOnDial").toBool() && curve->property("foldText").toString() != at_dial);
    // No frame yet: no reading, never a zero.
    CHECK(named(rack, k("faceBassMonoCorr"))->property("text").toString() == k("low-end correlation  -- in, -- out"));
    CHECK(!curve->property("bypassed").toBool());
    click(r, named(named(r.root, k("facePower")), k("faceToggleArea_host")));
    CHECK(curve->property("bypassed").toBool());
    return 0;
}

// AS Tuner and AS Imager: the display that reads the plug-in's meters is on
// the panel, inside it, clear of every control, and shows dashes, never a
// value, while no frame has come.
int meter_windows() {
    const struct {
        const char *native, *window, *figure;
    } cases[] = {{"tuner", "faceTunerWindow", "faceTunerHeard"}, {"imager", "faceImagerWindow", "faceImagerCorrelation"}};
    for (const auto& c : cases) {
        const FaceRack* rack = nullptr;
        for (const FaceRack& f : face_racks())
            if (std::string(f.native) == c.native) rack = &f;
        CHECK(rack != nullptr && std::string(rack->curve) == c.native);
        ClarityRig r(2, {facecat::rack_entry(*rack)});
        CHECK(r.open("mix", 1600, 900));
        r.show_panel(0);
        QQuickItem* plate = named(r.root, k("faceplate_rack"));
        QQuickItem* window = named(plate, k(c.window));
        CHECK(plate != nullptr && window != nullptr && window->isVisible());
        const QRectF panel_at = rect_in(r.root, plate), window_at = rect_in(r.root, window);
        CHECK(panel_at.adjusted(-0.6, -0.6, 0.6, 0.6).contains(window_at));
        for (const FaceControl& f : rack->controls) {
            const char* kind = f.kind == FaceControlKind::Toggle ? "faceToggle_"
                               : f.kind == FaceControlKind::Selector || f.kind == FaceControlKind::Dial ? "faceSelector_"
                                                                                                        : "face_";
            QQuickItem* control = named(plate, k(kind) + k(f.key));
            CHECK(control != nullptr && control->isVisible());
            CHECK(!rect_in(r.root, control).intersects(window_at));
        }
        QQuickItem* figure = named(window, k(c.figure));
        CHECK(figure != nullptr && figure->property("text").toString() == k("--"));
    }
    return 0;
}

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

const FaceRack* rack_of(const char* native) {
    for (const FaceRack& r : face_racks())
        if (std::string(r.native) == native) return &r;
    return nullptr;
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

// A retired parameter (AS Finisher's sample-peak `ceiling`) has no control on
// the panel and is in the panel's covered list, so the list under the panel
// does not show it either; no other rack retires anything.
int retired_not_listed() {
    for (const FaceRack& each : face_racks()) {
        const bool finisher = std::string(each.native) == "finisher";
        CHECK(each.retired.size() == (finisher ? 1u : 0u));
        for (const char* key : each.retired)
            for (const FaceControl& c : each.controls) CHECK(std::string(c.key) != key);
    }
    const FaceRack* fm = rack_of("finisher");
    CHECK(fm != nullptr && std::string(fm->retired[0]) == "ceiling");
    // The processor still declares the id: an old session's value has somewhere to load.
    CHECK(slurp_sources("finisher").find("\"ceiling\"") != std::string::npos);
    ClarityRig r(2, {facecat::rack_entry(*fm)});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    const QStringList covered = r.inserts.panelFaceSpec().value(k("covered")).toStringList();
    CHECK(covered.contains(k("ceiling")) && covered.contains(k("ceiling_dbtp")));
    return 0;
}

// AS De-Hum: the panel draws the lamp, the readout and the comb window.
int dehum_panel() {
    ClarityRig r(1, {facecat::dehum()});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    CHECK(r.inserts.panelFaceplate() == k("dehum"));
    CHECK(named(r.root, k("faceplate_dehum")) != nullptr);
    CHECK(named(r.root, k("dehumLamp")) != nullptr && named(r.root, k("dehumReadout")) != nullptr);
    CHECK(named(r.root, k("dehumTop")) != nullptr && named(r.root, k("dehumLearn")) != nullptr);
    QQuickItem* plate = named(r.root, k("faceplate_dehum"));
    QQuickItem* lamp = named(plate, k("dehumLamp"));
    QQuickItem* readout = named(plate, k("dehumReadout"));
    QQuickItem* top = named(plate, k("dehumTop"));
    // No frame: searching, no reading, TOP at its 8 kHz (the window's right edge).
    CHECK(readout->property("text").toString() == QString("--.--- Hz"));
    CHECK(lamp->property("color").value<QColor>() == QColor("#5a2220"));
    CHECK(std::fabs(top->x() - (330.0 - 1.0)) < 1.0);
    // A frame: f0 60.010 Hz, 100 harmonics, locked: the lamp is green and the readout says so.
    api::PluginTelemetry t;
    t.insert = r.inserts.controller().slot(0, 0).insert;
    t.sequence = 1;
    t.meter_mask = 0b11111;
    t.meters = {-20.0f, -20.0f, 60.01f, 100.0f, 2.0f};
    r.inserts.onTelemetry(t);
    QCoreApplication::processEvents();
    CHECK(readout->property("text").toString() == QString("60.010 Hz"));
    CHECK(lamp->property("color").value<QColor>() == QColor("#5be37a"));
    // Track: TOP is where it was set. Notch: it is drawn clamped to 32 x f0 (1920 Hz at 60 Hz).
    CHECK(std::fabs(top->x() - (330.0 - 1.0)) < 1.0);
    click(r, named(plate, k("faceToggleArea_mode")));
    QCoreApplication::processEvents();
    CHECK(step(r, "mode") == 1);
    CHECK(std::fabs(top->x() - (32.0 * 60.01 / 8000.0 * 330.0 - 1.0)) < 1.0);
    // LEARN is momentary: held while pressed, back to 0 on release.
    QQuickItem* learn = named(plate, k("dehumLearn"));
    CHECK(step(r, "learn") == 0);
    QTest::mousePress(&r.view, Qt::LeftButton, {}, centre(learn));
    r.settle();
    CHECK(step(r, "learn") == 1);
    QTest::mouseRelease(&r.view, Qt::LeftButton, {}, centre(learn));
    r.settle();
    CHECK(step(r, "learn") == 0);
    return 0;
}

// AS Echo: the tape echo's own panel carries every parameter of the delay,
// SYNC flips the parameter and a knob answers a drag.
int echo_panel() {
    ClarityRig r(1, {facecat::echo()});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    CHECK(r.inserts.panelFaceplate() == k("echo") && named(r.root, k("faceplate_echo")) != nullptr);
    CHECK(named(r.root, k("param_mix")) == nullptr && named(r.root, k("param_feedback")) == nullptr);
    CHECK(step(r, "sync") == 0);
    click(r, named(named(r.root, k("faceplate_echo")), k("faceToggleArea_sync")));
    CHECK(step(r, "sync") == 1);
    const double feedback = position(r, "feedback");
    drag_up(r, named(r.root, k("faceKnob_feedback")), 40);
    CHECK(position(r, "feedback") > feedback + 0.05);
    // WEAR belongs to TAPE: drawn there and nowhere else. A new insert starts
    // on Tape (insert_fresh_params.h), not at the port's Digital.
    QQuickItem* plate = named(r.root, k("faceplate_echo"));
    CHECK(named(plate, k("faceSelector_character")) != nullptr);
    CHECK(step(r, "character") == 2 && named(plate, k("face_wear"))->isVisible());
    r.inserts.paramStep(k("character"), 0);
    r.settle();
    CHECK(!named(plate, k("face_wear"))->isVisible());
    return 0;
}

// AS Tape: every parameter of the tape machine is on its own panel, inside
// it; the record and repro meters read the input and the output; wow and
// flutter are dim while Motion is off, and the motion lamp says so.
int tape_panel() {
    ClarityRig r(1, {facecat::tape()});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    QQuickItem* plate = named(r.root, k("faceplate_tape"));
    CHECK(r.inserts.panelFaceplate() == k("tape") && plate != nullptr);
    const QRectF panel_at = rect_in(r.root, plate);
    for (const char* key : {"drive", "output", "bump", "wow", "flutter", "motion", "speed", "eq", "quality", "voicing"}) {
        CHECK(named(r.root, k("param_") + k(key)) == nullptr);
        QQuickItem* c = named(plate, k("face_") + k(key));
        if (c == nullptr) c = named(plate, k("faceSelector_") + k(key));
        if (c == nullptr) c = named(plate, k("faceToggle_") + k(key));
        CHECK(c != nullptr && c->isVisible());
        const QRectF at = rect_in(r.root, c);
        CHECK(at.left() >= panel_at.left() - 0.6 && at.right() <= panel_at.right() + 0.6 &&
              at.top() >= panel_at.top() - 0.6 && at.bottom() <= panel_at.bottom() + 0.6);
    }
    // Two meters: no frame, no reading; a frame, each reads its own level.
    QQuickItem* in = named(plate, k("faceVuIn"));
    QQuickItem* out = named(plate, k("faceVu"));
    CHECK(in != nullptr && out != nullptr && !in->property("valid").toBool() && !out->property("valid").toBool());
    api::PluginTelemetry t;
    t.insert = r.inserts.controller().slot(0, 0).insert;
    t.sequence = 1;
    t.meter_mask = 0b11;
    t.meters = {-20.0f, -10.0f};
    r.inserts.onTelemetry(t);
    QCoreApplication::processEvents();
    CHECK(in->property("valid").toBool() && std::fabs(in->property("value").toDouble() + 6.0) < 0.01);
    CHECK(out->property("valid").toBool() && std::fabs(out->property("value").toDouble() - 4.0) < 0.01);
    // Motion off: wow and flutter dim, the lamp dark; on: both lit.
    QQuickItem* wow = named(plate, k("face_wow"));
    QQuickItem* lamp = named(plate, k("faceMotionLamp"));
    CHECK(step(r, "motion") == 0 && wow->opacity() < 0.5 && !lamp->property("lit").toBool());
    click(r, named(plate, k("faceToggleArea_motion")));
    CHECK(step(r, "motion") == 1 && wow->opacity() > 0.99 && lamp->property("lit").toBool());
    // The selectors by their printed positions, a knob by a drag.
    click(r, named(plate, k("faceSelectorMark_speed_2")));
    CHECK(step(r, "speed") == 2);
    click(r, named(plate, k("faceSelectorMark_eq_1")));
    CHECK(step(r, "eq") == 1);
    click(r, named(plate, k("faceSelectorMark_quality_1")));
    CHECK(step(r, "quality") == 1);
    const double drive = position(r, "drive");
    drag_up(r, named(plate, k("faceKnob_drive")), 40);
    CHECK(position(r, "drive") > drive + 0.05);
    // The IN switch is the insert's bypass, and the pilot lamp follows it.
    CHECK(named(plate, k("faceLamp"))->property("lit").toBool());
    click(r, named(named(plate, k("facePower")), k("faceToggleArea_host")));
    CHECK(r.inserts.panelSlotInfo().value(k("bypass")).toBool());
    CHECK(!named(plate, k("faceLamp"))->property("lit").toBool());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (choosing() || racks() || bands_named()) return 1;
    std::printf("  choosing: ok\n");
    if (panel() || band_strip() || words_clear() || echo_panel() || tape_panel() || dehum_panel() || bass_mono_panel() || meter_windows() || finisher_track_panel() ||
        finisher_master_panel() || finisher_track_roles() || limiter_true_peak() || tube_sag() || retired_not_listed())
        return 1;
    std::printf("faceplates: ok\n");
    return 0;
}
