// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Pitch editor (ADR-0360). A sung phrase with vibrato and drift is written
// down as its analysis (so the picture does not depend on the tracker) and the
// panel is opened over the Edit window on it:
//   "edit-pitch"          corrected to E minor, the third note selected with
//                         vibrato added;
//   "edit-pitch-refused"  a take with nothing sung: the reason held in the
//                         notice band;
//   "edit-pitch-off"      the engine's own Hello read: where the demo's fake
//                         engine has no pitch.tune, the editor is replaced by
//                         why.
// The first two state the capability as an engine with the tune verb announces
// it; the demo engine cannot, and the third shows what it says.
//
// The panel is also reachable from the Edit window (pitch_panel_controller);
// these scenes open it directly.

// Only where ui/pitch is configured (the Linux build), as groove.cpp does.
#if __has_include("sonora/ui_pitch/pitch_panel.h")
#include "sonora/ui_pitch/pitch_editor_model.h"
#include "sonora/ui_pitch/pitch_panel.h"
#include "pitch_panel_view.h"
#include "sonora/ui_pitch/pitch_view.h"
#define SONORA_UI_PITCH_SCENE 1
#endif

#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QUrl>
#include <QVariantMap>

#include <cmath>

#include "screenshot_scene.h"

#ifdef SONORA_UI_PITCH_SCENE
namespace sonora::ui {
namespace {

using ui_pitch::PitchEditorModel;

constexpr uint32_t kRate = 48000;
constexpr std::size_t kHop = 240;
constexpr double kTwoPi = 6.283185307179586;

// E4 G4 A4 G4 E4 D4, sung: a scoop into each note, 5.5 Hz vibrato, the A
// 35 cents flat and drifting down, short breaths between some notes.
pitch::VoiceAnalysis sung_phrase() {
    struct Sung { double cents, seconds, gap, drift; };
    const Sung phrase[] = {{-500, 0.42, 0.05, 0}, {-200, 0.38, 0.00, 10}, {-35, 0.62, 0.06, -30},
                           {-200, 0.36, 0.00, 0}, {-488, 0.44, 0.07, 0}, {-700, 0.56, 0.00, 15}};
    pitch::VoiceAnalysis a;
    a.contour.rate = kRate;
    a.contour.hop = kHop;
    const auto frame = [&a](bool voiced, double cents, double centre) {
        pitch::PitchFrame f;
        f.voiced = voiced;
        f.cents = float(cents);
        a.contour.frames.push_back(f);
        a.centre_cents.push_back(float(centre));
    };
    for (const Sung& s : phrase) {
        pitch::VoiceNote note;
        note.start = a.contour.frames.size() * kHop;
        note.median_cents = s.cents;
        const std::size_t n = std::size_t(s.seconds * kRate) / kHop;
        for (std::size_t i = 0; i < n; ++i) {
            const double t = double(i * kHop) / kRate;
            const double centre = s.cents + s.drift * t / s.seconds;
            frame(true,
                  centre - 60.0 * std::exp(-t / 0.03) + 22.0 * std::sin(kTwoPi * 5.5 * t), centre);
        }
        note.end = a.contour.frames.size() * kHop;
        note.attack_end = note.start;
        note.release_start = note.end;
        a.notes.push_back(note);
        for (std::size_t i = 0; i < std::size_t(s.gap * kRate) / kHop; ++i) frame(false, 0, 0);
    }
    a.contour.length = a.contour.frames.size() * kHop;
    a.key.tonic = 4;
    a.key.minor = true;
    a.key.confidence = 0.82;
    return a;
}

ui_pitch::PitchRegion region_for(std::size_t length, const char* name) {
    ui_pitch::PitchRegion r;
    r.id = 1;
    r.length = length;
    r.rate = kRate;
    r.name = name;
    return r;
}

void open_panel(ShotContext& c, const PitchEditorModel& m) {
    QQmlComponent comp(c.view.engine());
    comp.setData(QByteArray(ui_pitch::pitch_panel_qml()),
                 QUrl(QString::fromLatin1(ui_pitch::kPitchPanelUrl)));
    QObject* o = comp.create();
    auto* panel = qobject_cast<QQuickItem*>(o);
    if (panel == nullptr) {
        std::fprintf(stderr, "sonora-ui: pitch scene: %s\n", qPrintable(comp.errorString()));
        delete o;
        return;
    }
    panel->setParent(c.view.rootObject());
    panel->setParentItem(c.view.rootObject());
    ui_pitch::TimeWindow time;
    time.reset(m.analysis().contour.length, kRate);
    show_pitch_model(panel, m,
                     ui_pitch::fit_viewport(m, panel->property("canvasWidth").toDouble(),
                                            panel->property("canvasHeight").toDouble(), time));
    QMetaObject::invokeMethod(panel, "show");
}

void complain(const std::string& why) {
    std::fprintf(stderr, "sonora-ui: pitch scene: %s\n", why.c_str());
}

void edited_phrase(ShotContext& c) {
    PitchEditorModel m;
    m.set_capability({true, ""});
    std::string why;
    pitch::VoiceAnalysis analysis = sung_phrase();
    const std::size_t length = analysis.contour.length;
    if (!m.open(region_for(length, "Lead Vocal_03"), std::move(analysis), {}, why)) {
        return complain(why);
    }
    if (!m.correct_all(why)) return complain(why);
    m.select(2);
    if (!m.toggle_added_vibrato(why)) return complain(why);
    open_panel(c, m);
}

void refused_silence(ShotContext& c) {
    PitchEditorModel m;
    m.set_capability({true, ""});
    std::string why;
    if (m.open(region_for(2 * kRate, "Room Tone_01"), pitch::VoiceAnalysis{}, {}, why)) {
        complain("a take with nothing sung was not refused");
    }
    open_panel(c, m);
}

void engine_without_shifter(ShotContext& c) {
    PitchEditorModel m;
    const EngineInfo& info = c.model.engineAdapter().info();
    m.set_capability(ui_pitch::pitch_capability(info.implemented_commands, info.capabilities));
    open_panel(c, m);
}

ShotScene scene(const char* name, void (*apply)(ShotContext&)) {
    ShotScene s;
    s.name = QString::fromLatin1(name);
    s.take = false;
    s.apply = apply;
    return s;
}

const ShotRegistrar edited{scene("edit-pitch", edited_phrase)};
const ShotRegistrar refused{scene("edit-pitch-refused", refused_silence)};
const ShotRegistrar off{scene("edit-pitch-off", engine_without_shifter)};

}  // namespace
}  // namespace sonora::ui
#endif
