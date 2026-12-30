// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cabinet inside AS Amp's editor (ADR-0417 sections 7 and 9): "matched"
// names what cabinets::rig() plays for all nine heads, every cab_* parameter
// is moved from the panel, "cab" off takes the microphone away, an AS Cab
// later on the track is warned about, HEAD off leaves the cabinet and nothing of
// the amplifier on the panel, and no printed words overlap. SONORA_HEAD_SHOTS=<dir>
// saves a frame of the panel with the head off.
#include <QGuiApplication>
#include <QVariant>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "clarity_rig.h"
#include "faceplate_words.h"
#include "scenes/faceplate_catalog.h"
#include "sonora/cabinets/rig.h"
#include "theme.h"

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

// The parameters of plugins/native/amp/src/amp.cpp AS Amp's faceplate is chosen by.
api::PluginInfo amp_plugin() {
    using facecat::choice;
    using facecat::knob;
    std::vector<api::PluginParam> params = {
        choice("voice", "Voice",
               {"Capture", "Glass", "Tweed", "Crown", "Molten", "Razor", "Brass", "Crown head", "Anvil", "Chime",
                "Bulwark", "Forge", "Ember", "Apex"},
               "")};
    for (const char* key : {"input", "gate", "tight", "sag", "mix", "output", "gain", "bass", "middle", "treble", "master",
                            "presence", "depth", "bright", "normalise", "channel", "gain_2", "bass_2",
                            "middle_2", "treble_2", "presence_2", "master_2", "gain_3", "bass_3", "middle_3",
                            "treble_3", "presence_3", "master_3", "cut", "crunch", "cascade", "boost", "notch",
                            "mode", "rectifier", "tubes", "power"})
        params.push_back(knob(key, key, 0.0f, 10.0f, 5.0f, "", ""));
    params.push_back(facecat::toggle("cab", "Cabinet", 1.0f, ""));
    params.push_back(choice("cab_shape", "Cabinet shape",
                            {"matched", "4x12 slant", "4x12 straight", "4x12 oversize", "2x12 combo", "2x12 closed"},
                            ""));
    params.push_back(choice("cab_speaker", "Speaker",
                            {"matched", "broad 75", "warm 25", "forward 60", "tight 20", "bell 15", "solid 100"}, ""));
    params.push_back(
        choice("cab_mic", "Microphone", {"matched", "dynamic", "ribbon", "large dynamic", "condenser"}, ""));
    api::PluginParam position =
        choice("cab_position", "Mic position", {"cap", "cap edge", "cone", "mid cone", "surround"}, "");
    position.default_value = 1.0f;
    params.push_back(position);
    params.push_back(knob("cab_distance", "Mic distance", 0.0f, 30.0f, 2.5f, "cm", ""));
    params.push_back(facecat::toggle("head_on", "Head", 1.0f, ""));
    params.push_back(facecat::toggle("cab_mic_on", "Mic on", 1.0f, ""));
    params.push_back(choice("cab_box", "Cabinet box",
                            {"shape", "own", "1x12 open", "2x12 open", "4x10 open", "4x12 vintage", "4x12 modern",
                             "8x10 bass"},
                            ""));
    params.push_back(knob("cab_low_cut", "Cabinet low cut", 0.0f, 1.0f, 0.0f, "", ""));
    params.push_back(knob("cab_high_cut", "Cabinet high cut", 0.0f, 1.0f, 1.0f, "", ""));
    params.push_back(facecat::toggle("cab_trim", "Cabinet trim", 1.0f, ""));
    params.push_back(facecat::toggle("cab_normalise", "Cabinet normalise", 1.0f, ""));
    return facecat::entry("amp", "AS Amp", std::move(params), false);
}

api::PluginInfo cab_plugin() {
    return facecat::entry("cab", "AS Cab", {facecat::knob("output", "Output", -24.0f, 12.0f, 0.0f, "dB", "")}, false);
}

QVariantMap value(ClarityRig& r, const char* key) { return r.inserts.panelValues().value(k(key)).toMap(); }
int step(ClarityRig& r, const char* key) { return value(r, key).value(k("step")).toInt(); }
double position(ClarityRig& r, const char* key) { return value(r, key).value(k("position")).toDouble(); }

void set(ClarityRig& r, const char* key, int to) {
    r.inserts.paramStep(k(key), to);
    r.settle();
    r.polish();
}

// The rig is below the head's front: scroll the panel until `item` shows.
void reveal(ClarityRig& r, QQuickItem* item) {
    QQuickItem* flick = named(r.root, k("insertPanelFlick"));
    QQuickItem* content = flick->property("contentItem").value<QQuickItem*>();
    const double y = item->mapToItem(content, QPointF(0, 0)).y();
    const double most = flick->property("contentHeight").toDouble() - flick->height();
    flick->setProperty("contentY", std::max(0.0, std::min(most, y - flick->height() / 3)));
    r.polish();
}
void click(ClarityRig& r, QQuickItem* item) {
    reveal(r, item);
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(item));
    r.settle();
    r.polish();
}
void drag(ClarityRig& r, QPoint from, QPoint to) {
    QTest::mousePress(&r.view, Qt::LeftButton, {}, from);
    QTest::mouseMove(&r.view, (from + to) / 2);
    QTest::mouseMove(&r.view, to);
    QTest::mouseRelease(&r.view, Qt::LeftButton, {}, to);
    r.settle();
    r.polish();
}

QVariantMap plays(QQuickItem* rig) { return rig->property("plays").toMap(); }
QString shown(QQuickItem* rig, const char* param) {
    QQuickItem* list = named(rig, k("faceCabRigChoice_") + k(param));
    return list == nullptr ? QString() : list->property("shownText").toString();
}

// "matched" says what the processor's own resolution gives.
int matched(ClarityRig& r, QQuickItem* rig) {
    for (std::uint32_t voice = 5; voice <= 13; ++voice) {
        for (std::uint32_t shape = 0; shape <= cabinets::kShapeCount; ++shape) {
            set(r, "voice", static_cast<int>(voice));
            set(r, "cab_shape", static_cast<int>(shape));
            const cabinets::Rig want = cabinets::rig(voice, {shape, 0, 0});
            const QString speaker = k(cabinets::kSpeakers[want.speaker - 1].name);
            const QString mic = k(cabinets::kMics[want.mic].name);
            CHECK(plays(rig).value(k("cabinet")).toMap().value(k("name")).toString() ==
                  k(cabinets::kCabinets[want.cabinet - 1].name));
            CHECK(shown(rig, "cab_speaker") == k("matched: ") + speaker);
            CHECK(shown(rig, "cab_mic") == k("matched: ") + mic);
            CHECK(overlapping_words(r.root, rig, "AS Amp") == 0);
        }
    }
    set(r, "cab_shape", 0);
    return 0;
}

// With SONORA_HEAD_SHOTS=<dir>, a frame of the cabinet as it stands.
void shot(ClarityRig& r, QQuickItem* rig, const char* name) {
    const QString dir = qEnvironmentVariable("SONORA_HEAD_SHOTS");
    if (dir.isEmpty()) return;
    QQuickItem* more = named(rig, k("faceCabAdvanced"));
    reveal(r, more->isVisible() ? more : rig);
    r.view.grabWindow().save(QStringLiteral("%1/rig-%2.png").arg(dir, k(name)));
}

// The CABINET list's older cabinets and the own file: no control that moves
// nothing, and the words stay apart.
int boxes(ClarityRig& r, QQuickItem* rig) {
    QQuickItem* mic_on = named(rig, k("faceCabRigMic"));
    QQuickItem* distance = named(rig, k("faceCabBar_cab_distance"));
    set(r, "cab_box", 7);  // 8x10 bass
    CHECK(plays(rig).value(k("cabinet")).toMap().value(k("name")).toString() == k(cabinets::kCabinets[5].name));
    CHECK(named(rig, k("faceCabRigName"))->isVisible() && named(rig, k("faceCabMic"))->isVisible());
    CHECK(!mic_on->isVisible() && !distance->isVisible());
    CHECK(named(rig, k("faceCabRigChoice_cab_mic"))->isVisible());
    CHECK(overlapping_words(r.root, rig, "AS Amp, older cabinet") == 0);
    shot(r, rig, "older");
    set(r, "cab_box", 1);  // own
    CHECK(named(rig, k("faceCabRigOwn"))->isVisible() && !named(rig, k("faceCabMic"))->isVisible());
    CHECK(!named(rig, k("faceCabRigChoice_cab_mic"))->isVisible() && !distance->isVisible());
    CHECK(named(rig, k("faceCabAdvanced_cab_trim"))->isVisible());
    CHECK(named(rig, k("faceCabAdvanced_cab_normalise"))->isVisible());
    CHECK(overlapping_words(r.root, rig, "AS Amp, own response") == 0);
    shot(r, rig, "own-advanced");
    // The one list moves both parameters.
    QMetaObject::invokeMethod(rig, "pickCabinet", Q_ARG(QVariant, 2));
    r.settle();
    r.polish();
    CHECK(step(r, "cab_box") == 0 && step(r, "cab_shape") == 2);
    QMetaObject::invokeMethod(rig, "pickCabinet", Q_ARG(QVariant, 6));
    r.settle();
    r.polish();
    CHECK(step(r, "cab_box") == 2);
    set(r, "cab_box", 0);
    set(r, "cab_shape", 0);
    click(r, named(rig, k("faceCabRigAdvanced")));
    CHECK(!named(rig, k("faceCabAdvanced"))->isVisible());
    shot(r, rig, "shape");
    return 0;
}

int panel() {
    ClarityRig r(2, {amp_plugin(), cab_plugin()});
    CHECK(r.open("mix", 1280, 720));
    r.show_panel(0);
    set(r, "voice", 5);
    QQuickItem* rig = named(r.root, k("faceCabRig"));
    CHECK(rig != nullptr && rig->isVisible());

    // Taller than this window: the panel says there is more below.
    CHECK(named(r.root, k("insertPanelScrollBar"))->isVisible());

    // AS Cab follows on the same track: two cabinets, until this one is off.
    QQuickItem* two = named(rig, k("faceCabRigTwo"));
    CHECK(two != nullptr && two->isVisible());

    // The speaker, the cuts, trim and normalise wait under ADVANCED.
    CHECK(!named(rig, k("faceCabAdvanced"))->isVisible());
    click(r, named(rig, k("faceCabRigAdvanced")));
    CHECK(named(rig, k("faceCabAdvanced"))->isVisible());
    CHECK(named(rig, k("faceCabBar_cab_low_cut"))->isVisible());
    CHECK(!named(rig, k("faceCabAdvanced_cab_trim"))->isVisible());
    CHECK(overlapping_words(r.root, rig, "AS Amp, advanced") == 0);

    if (matched(r, rig) != 0) return 1;
    shot(r, rig, "shape-advanced");
    if (boxes(r, rig) != 0) return 1;

    // The microphone dragged on the front and in the side view.
    QQuickItem* front = named(rig, k("faceCabFront"));
    QQuickItem* mic = named(rig, k("faceCabMic"));
    CHECK(front != nullptr && mic != nullptr);
    reveal(r, mic);
    const double sx = front->property("speakerX").toDouble(), sy = front->property("speakerY").toDouble();
    const double out = front->property("speakerRadius").toDouble() * std::sqrt(0.5) * 0.92;
    drag(r, centre(mic), front->mapToScene(QPointF(sx + out, sy + out)).toPoint());
    CHECK(step(r, "cab_position") == 4);  // surround
    QQuickItem* side = named(rig, k("faceCabSideMic"));
    CHECK(side != nullptr);
    reveal(r, side);
    const double per_cm = front->property("perCm").toDouble();
    const QPointF moved = side->mapToScene(QPointF(side->width() / 2 + 15.0 * per_cm, side->height() / 2));
    drag(r, centre(side), moved.toPoint());
    CHECK(std::fabs(position(r, "cab_distance") - 17.5 / 30.0) < 0.05);

    // Position and distance without a drag.
    click(r, named(rig, k("faceCabRigSpot_0")));
    CHECK(step(r, "cab_position") == 0);
    QQuickItem* bar = named(rig, k("faceCabBar_cab_distance"));
    CHECK(bar != nullptr);
    const double before = position(r, "cab_distance");
    bar->forceActiveFocus();
    QTest::keyClick(&r.view, Qt::Key_Right);
    r.settle();
    CHECK(position(r, "cab_distance") > before);

    // Off: no microphone and no curve, the shape and speaker stay.
    click(r, named(rig, k("faceCabRigOn")));
    CHECK(step(r, "cab") == 0);
    CHECK(!named(rig, k("faceCabMic"))->isVisible() && !named(rig, k("faceCabCurve"))->isVisible());
    CHECK(named(rig, k("faceCabRigChoice_cab_shape"))->isVisible());
    CHECK(named(rig, k("faceCabRigOff"))->isVisible() && !two->isVisible());
    CHECK(overlapping_words(r.root, rig, "AS Amp, cabinet off") == 0);
    return 0;
}

// HEAD off: the front and the amplifier's knobs go, the cabinet stays, from a
// head and from a voice whose own panel is the plain rack.
int head_off() {
    ClarityRig r(1, {amp_plugin()});
    CHECK(r.open("mix", 1280, 900));
    r.show_panel(0);
    for (const int voice : {5, 0, 1}) {
        set(r, "voice", voice);
        CHECK(step(r, "head_on") == 1);
        if (voice >= 5) {
            CHECK(named(r.root, k("faceHeadRazor")) != nullptr);
            click(r, named(r.root, k("faceCabRigHead")));
        } else {
            QQuickItem* rack = named(r.root, k("faceplate_rack"));
            CHECK(rack != nullptr && rack->isVisible());
            CHECK(overlapping_words(r.root, rack, "AS Amp, plain panel") == 0);
            click(r, named(rack, k("faceToggle_head_on")));
        }
        CHECK(step(r, "head_on") == 0);
        QQuickItem* amp = named(r.root, k("faceplate_heads"));
        CHECK(amp != nullptr && amp->isVisible());
        CHECK(named(amp, k("faceHeadOff")) != nullptr && named(amp, k("faceHeadRazor")) == nullptr);
        CHECK(named(amp, k("faceCabMic"))->isVisible() && named(amp, k("faceCabCurve"))->isVisible());
        for (const char* gone : {"gate", "tight", "sag"}) CHECK(!named(amp, k("faceValue_") + k(gone))->isVisible());
        for (const char* stays : {"input", "mix", "output"}) CHECK(named(amp, k("faceValue_") + k(stays))->isVisible());
        const cabinets::Rig want = cabinets::rig(static_cast<std::uint32_t>(voice), {});
        CHECK(shown(named(amp, k("faceCabRig")), "cab_speaker") ==
              k("matched: ") + k(cabinets::kSpeakers[want.speaker - 1].name));
        CHECK(overlapping_words(r.root, amp, "AS Amp, head off") == 0);
        const QString dir = qEnvironmentVariable("SONORA_HEAD_SHOTS");
        if (!dir.isEmpty()) {
            reveal(r, named(amp, k("faceHeadOff")));
            CHECK(r.view.grabWindow().save(QStringLiteral("%1/head-off-%2.png").arg(dir).arg(voice)));
        }
        set(r, "cab", 0);
        CHECK(overlapping_words(r.root, amp, "AS Amp, head and cabinet off") == 0);
        set(r, "cab", 1);
        click(r, named(amp, k("faceCabRigHead")));
        CHECK(step(r, "head_on") == 1);
        CHECK((named(r.root, k("faceplate_heads")) != nullptr) == (voice >= 5));
        CHECK(named(r.root, k("faceHeadOff")) == nullptr);
    }
    return 0;
}

// A second AS Amp with its head off is a cabinet; a capture with its head on is not.
int two_amps() {
    api::PluginInfo second = amp_plugin();
    second.id += "-mono";
    ClarityRig r(1, {amp_plugin(), second});
    CHECK(r.open("mix", 1280, 900));
    r.show_panel(0);
    set(r, "voice", 5);
    QQuickItem* two = named(r.root, k("faceCabRigTwo"));
    CHECK(two != nullptr && !two->isVisible());
    r.show_panel(1);
    set(r, "head_on", 0);
    two = named(r.root, k("faceCabRigTwo"));
    CHECK(two != nullptr && two->isVisible());  // the head before it plays one
    r.show_panel(0);
    two = named(r.root, k("faceCabRigTwo"));
    CHECK(two != nullptr && two->isVisible());
    CHECK(overlapping_words(r.root, named(r.root, k("faceCabRig")), "AS Amp, two cabinets") == 0);
    shot(r, named(r.root, k("faceCabRig")), "two-amps");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (panel() != 0 || head_off() != 0 || two_amps() != 0) return 1;
    std::printf("faceplate rig: ok\n");
    return 0;
}
