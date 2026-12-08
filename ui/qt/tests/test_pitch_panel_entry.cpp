// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit window's entry to the Pitch editor (ADR-0360): offered only when
// the engine advertises pitch.tune, enabled only with a region selected, opens
// on the analysed take (a stand-in analyser), turns the panel's gestures into
// a tune edit, holds a refusal as a notice, and starts every opening clean.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickView>
#include <cmath>
#include <cstdio>
#include <memory>

#include "pitch_panel_controller.h"
#include "pitch_panel_view.h"
#include "register_types.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

constexpr uint32_t kRate = 48000;

std::vector<float> steady_a() {
    std::vector<float> out(kRate);
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = float(0.4 * std::sin(6.283185307179586 * 440.0 * double(i) / kRate));
    }
    return out;
}

// Stands in for analyse_voice(): one note, 30 cents sharp of A4, over the
// middle of the take.
bool one_note(const std::vector<float>& mono, uint32_t rate, const pitch::AnalysisConfig&,
              pitch::VoiceAnalysis& a, std::string&) {
    constexpr std::size_t kHop = 240;
    a = pitch::VoiceAnalysis{};
    a.contour.rate = rate;
    a.contour.hop = kHop;
    a.contour.length = mono.size();
    a.contour.frames.resize(mono.size() / kHop + 1);
    a.centre_cents.assign(a.contour.frames.size(), 30.0f);
    for (std::size_t i = 25; i < 175; ++i) {
        a.contour.frames[i].voiced = true;
        a.contour.frames[i].cents = 30.0f;
    }
    pitch::VoiceNote n;
    n.start = 25 * kHop;
    n.end = 175 * kHop;
    n.median_cents = 30.0;
    n.attack_end = n.start;
    n.release_start = n.end;
    a.notes.push_back(n);
    return true;
}

bool same_target(const pitch::VoiceAnalysis&, const api::TuneSpec&, pitch::TargetContour& out,
                 std::string&) {
    out = pitch::TargetContour{};
    return true;
}

void with_fakes(PitchPanelController& c) {
    c.setAnalyser(one_note);
    c.model().set_target_fn(same_target);
    c.setHasRegion([] { return true; });
}

QQuickItem* named(QQuickItem* item, const char* name) {
    if (item->objectName() == QLatin1String(name)) return item;
    for (QQuickItem* child : item->childItems()) {
        if (QQuickItem* found = named(child, name)) return found;
    }
    return nullptr;
}

// A click on the first note's bar, then a drag of `dy` pixels.
void drag_first_note(QQuickItem* panel, double dy) {
    const QVariantMap note = panel->property("notes").toList().front().toMap();
    const double x = note.value("x").toDouble() + 0.5 * note.value("w").toDouble();
    const double y = note.value("y").toDouble() + 0.5 * note.value("h").toDouble();
    QMetaObject::invokeMethod(panel, "pressedAt", Q_ARG(qreal, x), Q_ARG(qreal, y), Q_ARG(int, 0));
    QMetaObject::invokeMethod(panel, "draggedBy", Q_ARG(qreal, 0.0), Q_ARG(qreal, dy));
    QMetaObject::invokeMethod(panel, "released");
}

PitchPanelController::Capability capability(bool on) {
    return [on] {
        ui_pitch::PitchCapability c;
        c.available = on;
        if (!on) c.reason = "This engine cannot save a tuned vocal.";
        return c;
    };
}

PitchPanelController::Capture region_capture(bool ok) {
    return [ok](PitchCapture& cap, std::string& why) {
        if (!ok) {
            why = "The region's audio file is shorter than the region";
            return false;
        }
        cap.region.id = 7;
        cap.region.length = kRate;
        cap.region.rate = kRate;
        cap.region.name = "Lead";
        cap.mono = steady_a();
        return true;
    };
}

QQuickItem* window_root(QQuickView& view) {
    QQmlComponent comp(view.engine());
    comp.setData("import QtQuick 2.15\nItem { width: 1280; height: 720 }", QUrl());
    auto* item = qobject_cast<QQuickItem*>(comp.create());
    if (item != nullptr) item->setParent(&view);
    return item;
}

int hidden_when_not_advertised(QQuickItem* root) {
    PitchPanelController c(region_capture(true), capability(false));
    c.setHasRegion([] { return true; });
    CHECK(!c.available());
    CHECK(!c.canOpen());
    CHECK(!c.reason().isEmpty());
    CHECK(!c.open(root));
    CHECK(c.panel() == nullptr);
    return 0;
}

int disabled_without_region(QQuickItem* root) {
    PitchPanelController c(region_capture(true), capability(true));
    CHECK(c.available() && !c.hasRegion() && !c.canOpen());  // unset: no, never "maybe"
    c.setHasRegion([] { return false; });
    CHECK(!c.canOpen());
    CHECK(!c.open(root));
    CHECK(c.panel() == nullptr);
    return 0;
}

int opens_on_the_analysed_region(QQuickItem* root) {
    PitchPanelController c(region_capture(true), capability(true));
    with_fakes(c);
    CHECK(c.canOpen());
    CHECK(c.open(root));
    QQuickItem* panel = c.panel();
    CHECK(panel != nullptr && panel->isVisible());
    CHECK(panel->property("available").toBool());
    CHECK(panel->property("regionName").toString() == "Lead");
    CHECK(c.model().is_open() && c.model().size() == 1);
    CHECK(panel->property("notes").toList().size() == 1);
    CHECK(panel->property("sungCurves").toList().size() == 1);

    // A wobbly click selects and changes nothing; a drag moves the note.
    drag_first_note(panel, 2.0);
    CHECK(c.model().selected() == 0 && !c.model().edited());
    drag_first_note(panel, -60.0);
    CHECK(c.model().edited() && c.model().note(0).tune.target_cents > 0);

    // The dials are wired, and survive their own value changing.
    QQuickItem* drift = named(panel, "pitchDrift");
    CHECK(drift != nullptr);
    QMetaObject::invokeMethod(drift, "turned", Q_ARG(double, 0.25));
    CHECK(c.model().note(0).tune.drift_pct == 25);
    CHECK(named(panel, "pitchDrift") == drift);
    QMetaObject::invokeMethod(panel, "addVibratoClicked");
    CHECK(c.model().note(0).tune.vibrato_depth_cents > 0);
    QQuickItem* depth = named(panel, "pitchDepth");
    QMetaObject::invokeMethod(depth, "turned", Q_ARG(double, 0.5));
    CHECK(c.model().note(0).tune.vibrato_depth_cents == 100);

    // Opened again, the last region's edits are gone: a new session.
    CHECK(c.open(root));
    CHECK(c.panel() == panel);
    CHECK(!c.model().edited() && c.model().selected() == -1);
    QMetaObject::invokeMethod(panel, "correctClicked");
    CHECK(c.model().note(0).tune.correction_pct == 100 && c.model().note(0).tune.drift_pct == 50);
    return 0;
}

// The take is analysed off the interface's thread: until it is done there is
// nothing to edit, and an analysis of an earlier opening is dropped.
int analysis_arrives_later(QQuickItem* root) {
    PitchPanelController c(region_capture(true), capability(true));
    with_fakes(c);
    std::vector<std::function<void()>> jobs;
    c.setRunner([&jobs](std::function<void()> work, std::function<void()> done) {
        jobs.push_back([work, done] {
            work();
            done();
        });
    });
    CHECK(c.open(root));
    QQuickItem* panel = c.panel();
    CHECK(!c.model().is_open() && !panel->property("canEdit").toBool());
    CHECK(panel->property("status").toString().startsWith("Listening"));
    c.sessionOpened();
    CHECK(!panel->isVisible());
    jobs.front()();
    CHECK(!c.model().is_open());  // the last session's take
    CHECK(c.open(root));
    jobs.back()();
    CHECK(c.model().is_open() && panel->property("canEdit").toBool());

    c.setAnalyser([](const std::vector<float>&, uint32_t, const pitch::AnalysisConfig&,
                     pitch::VoiceAnalysis&, std::string& why) {
        why = "This is more than one voice";
        return false;
    });
    CHECK(c.open(root));
    jobs.back()();
    CHECK(panel->property("notice").toString() == "This is more than one voice");
    return 0;
}

// All, Ctrl+A and a box select the notes; a dial reaches every one of them in
// one step that Undo takes back, and differing values read "mixed".
int selects_and_edits_several(QQuickItem* root) {
    PitchPanelController c(region_capture(true), capability(true));
    with_fakes(c);
    CHECK(!c.claimCommand("edit.select_all"));  // no panel: the window's key
    CHECK(c.open(root));
    QQuickItem* panel = c.panel();
    std::string why;
    CHECK(c.model().select(0) && c.model().split(0, why));
    CHECK(c.model().size() == 2 && c.model().select(-1));

    // A box over the whole roll takes both.
    QMetaObject::invokeMethod(panel, "pressedAt", Q_ARG(qreal, 1.0), Q_ARG(qreal, 1.0),
                              Q_ARG(int, 0));
    QMetaObject::invokeMethod(panel, "draggedBy", Q_ARG(qreal, 770.0), Q_ARG(qreal, 440.0));
    CHECK(c.model().selection().size() == 2);
    CHECK(!panel->property("selectionBox").toMap().isEmpty());
    QMetaObject::invokeMethod(panel, "released");
    CHECK(panel->property("selectionBox").toMap().isEmpty());

    CHECK(c.model().select(0));
    CHECK(c.claimCommand("edit.select_all") && c.model().selection().size() == 2);
    CHECK(c.model().select(-1));
    QMetaObject::invokeMethod(panel, "selectAllClicked");
    CHECK(c.model().selection().size() == 2);
    for (const QVariant& n : panel->property("notes").toList()) {
        CHECK(n.toMap().value("selected").toBool());
    }
    CHECK(panel->property("inspector").toMap().value("name").toString() == "2 notes");

    QQuickItem* drift = named(panel, "pitchDrift");
    CHECK(drift != nullptr);
    QMetaObject::invokeMethod(drift, "began");
    QMetaObject::invokeMethod(drift, "turned", Q_ARG(double, 0.5));
    QMetaObject::invokeMethod(drift, "turned", Q_ARG(double, 0.25));
    QMetaObject::invokeMethod(drift, "ended");
    CHECK(c.model().note(0).tune.drift_pct == 25 && c.model().note(1).tune.drift_pct == 25);
    CHECK(c.claimCommand("edit.undo"));  // one step for the whole turn
    CHECK(c.model().note(0).tune.drift_pct == 100 && c.model().note(1).tune.drift_pct == 100);

    CHECK(c.model().select(0) && c.model().set_value(ui_pitch::NoteField::Drift, 40, why));
    QMetaObject::invokeMethod(panel, "selectAllClicked");
    const QVariantMap mixed = panel->property("inspector").toMap().value("mixed").toMap();
    CHECK(mixed.value("drift").toBool() && !mixed.value("gain").toBool());
    panel->setVisible(false);
    CHECK(!c.claimCommand("edit.select_all"));
    return 0;
}

int listening_buttons_reach_the_window(QQuickItem* root) {
    PitchPanelController c(region_capture(true), capability(true));
    with_fakes(c);
    int played = 0, stopped = 0, undone = 0;
    PitchHost host;
    host.play = [&played](uint64_t) { ++played; };
    host.stop = [&stopped] { ++stopped; };
    host.undo = [&undone] { ++undone; };
    host.undo_text = [] { return std::string("Undo Sample Edit"); };
    host.can_undo = [] { return true; };
    host.tuned = [](uint64_t) { return true; };
    c.setHost(std::move(host));
    CHECK(c.open(root));
    QQuickItem* panel = c.panel();
    CHECK(panel->property("undoText").toString() == "Undo Sample Edit");
    CHECK(panel->property("tunedBefore").toBool());
    QMetaObject::invokeMethod(panel, "playClicked");
    QMetaObject::invokeMethod(panel, "stopClicked");
    QMetaObject::invokeMethod(panel, "undoClicked");
    CHECK(played == 1 && stopped == 1 && undone == 1);
    return 0;
}

int refusal_is_held(QQuickItem* root) {
    PitchPanelController c(region_capture(false), capability(true));
    with_fakes(c);
    CHECK(c.open(root));
    QQuickItem* panel = c.panel();
    CHECK(panel != nullptr && panel->isVisible());
    CHECK(panel->property("notice").toString().contains("shorter than the region"));
    QMetaObject::invokeMethod(panel, "noticeDismissed");
    CHECK(panel->property("notice").toString().isEmpty());
    return 0;
}

struct RecordingSink final : ui_pitch::PitchCommandSink {
    int sent = 0;
    std::string command, argument;
    uint64_t send(const std::string& c, const std::string& a, std::string&) override {
        ++sent;
        command = c;
        argument = a;
        return 41;
    }
};

int apply_sends_and_the_reply_comes_back(QQuickItem* root) {
    auto owned = std::make_unique<RecordingSink>();
    RecordingSink* sink = owned.get();
    PitchPanelController c(region_capture(true), capability(true));
    c.setSink(std::move(owned));
    with_fakes(c);
    CHECK(c.open(root));
    QQuickItem* panel = c.panel();
    CHECK(!panel->property("canApply").toBool());
    QMetaObject::invokeMethod(panel, "correctClicked");
    CHECK(panel->property("canApply").toBool());
    QMetaObject::invokeMethod(panel, "applyClicked");
    CHECK(sink->sent == 1 && sink->command == "sample.edit");
    CHECK(sink->argument.rfind("tune 7 0 48000 all n=", 0) == 0);
    CHECK(c.model().pending() && !panel->property("canEdit").toBool());

    // A refusal from the engine is held on the panel, and editing resumes.
    c.applyReply(41, false, "No room on the disk");
    CHECK(!c.model().pending() && panel->property("canEdit").toBool());
    CHECK(panel->property("notice").toString().contains("No room on the disk"));
    CHECK(!panel->property("tunedBefore").toBool());

    // An accepted render keeps the editor open on the original's notes.
    QMetaObject::invokeMethod(panel, "applyClicked");
    CHECK(sink->sent == 2);
    c.applyReply(41, true, "");
    CHECK(!c.model().pending() && panel->property("canEdit").toBool());
    CHECK(panel->property("tunedBefore").toBool());
    return 0;
}

std::vector<float> noise_burst() {
    std::vector<float> out(kRate);
    uint32_t x = 12345;
    for (float& v : out) {
        x = x * 1664525u + 1013904223u;
        v = 0.5f * (float(x >> 8) / float(1u << 24) - 0.5f);
    }
    return out;
}

std::vector<float> chord() {
    std::vector<float> out(kRate);
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double t = double(i) / kRate;
        out[i] = float(0.2 * std::sin(6.283185307179586 * 261.63 * t) +
                       0.2 * std::sin(6.283185307179586 * 329.63 * t) +
                       0.2 * std::sin(6.283185307179586 * 392.0 * t));
    }
    return out;
}

PitchPanelController::Capture audio_capture(std::vector<float> mono, int* reads = nullptr) {
    return [mono = std::move(mono), reads](PitchCapture& cap, std::string&) {
        if (reads != nullptr) ++*reads;
        cap.region.id = 9;
        cap.region.length = kRate;
        cap.region.rate = kRate;
        cap.region.name = "Take";
        cap.mono = mono;
        return true;
    };
}

// The enable table: pitched on; drums, polyphonic, no region and an engine
// without pitch edit off, each with its own reason.
int enable_table(QQuickItem* root) {
    {
        PitchPanelController c(audio_capture(steady_a()), capability(true));
        c.setHasRegion([] { return true; });
        CHECK(c.pitchedRegion() && c.canOpen() && c.disabledReason().isEmpty());
    }
    {
        PitchPanelController c(audio_capture(noise_burst()), capability(true));
        c.setHasRegion([] { return true; });
        CHECK(!c.pitchedRegion() && !c.canOpen());
        CHECK(!c.pitchReason().isEmpty() && c.disabledReason() == c.pitchReason());
        CHECK(!c.open(root));
    }
    {
        PitchPanelController c(audio_capture(chord()), capability(true));
        c.setHasRegion([] { return true; });
        CHECK(!c.canOpen() && !c.disabledReason().isEmpty());
    }
    {
        PitchPanelController c(audio_capture(steady_a()), capability(true));
        c.setHasRegion([] { return false; });
        CHECK(!c.canOpen());
        CHECK(c.disabledReason() == "Select a region to edit its pitch");
    }
    {
        PitchPanelController c(audio_capture(steady_a()), capability(false));
        c.setHasRegion([] { return true; });
        CHECK(!c.canOpen() && c.disabledReason() == c.reason());
    }
    return 0;
}

// The verdict is analysed once per region identity, so opening the menu never
// re-reads audio on the interface thread; an edit that changes the key does.
int verdict_is_cached_per_region() {
    int reads = 0;
    uint64_t key = 1;
    PitchPanelController c(audio_capture(steady_a(), &reads), capability(true));
    c.setHasRegion([] { return true; });
    c.setRegionKey([&key] { return key; });
    CHECK(c.canOpen() && c.canOpen() && c.disabledReason().isEmpty());
    CHECK(reads == 1);
    key = 2;
    CHECK(c.canOpen());
    CHECK(reads == 2);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    register_types();
    QQuickView view;
    QQuickItem* root = window_root(view);
    CHECK(root != nullptr);
    if (int r = hidden_when_not_advertised(root)) return r;
    if (int r = disabled_without_region(root)) return r;
    if (int r = opens_on_the_analysed_region(root)) return r;
    if (int r = refusal_is_held(root)) return r;
    if (int r = selects_and_edits_several(root)) return r;
    if (int r = analysis_arrives_later(root)) return r;
    if (int r = listening_buttons_reach_the_window(root)) return r;
    if (int r = enable_table(root)) return r;
    if (int r = verdict_is_cached_per_region()) return r;
    if (int r = apply_sends_and_the_reply_comes_back(root)) return r;
    return 0;
}
