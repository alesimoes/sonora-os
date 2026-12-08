// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Pitch panel over the window (ADR-0360): Redo stays with the note edits,
// an Undo during a box drag leaves no note index behind, and a long region's
// audio is read and judged off the interface's thread.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickView>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

#include "pitch_panel_controller.h"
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

std::vector<float> steady_a(std::size_t frames) {
    std::vector<float> out(frames);
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = float(0.4 * std::sin(6.283185307179586 * 440.0 * double(i) / kRate));
    }
    return out;
}

// One note over the middle of a one-second take.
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

PitchPanelController::Capability capability() {
    return [] {
        ui_pitch::PitchCapability c;
        c.available = true;
        return c;
    };
}

// Leaves the audio to `load`, as the window's capture does.
PitchPanelController::Capture deferred(std::size_t frames, bool silent, int* loads) {
    return [=](PitchCapture& cap, std::string&) {
        cap.region.id = 7;
        cap.region.length = frames;
        cap.region.name = "Lead";
        cap.load = [=](PitchCapture& c, std::string&) {
            ++*loads;
            c.mono = silent ? std::vector<float>(frames, 0.0f) : steady_a(frames);
            c.region.rate = kRate;
            return true;
        };
        return true;
    };
}

int redo_stays_with_the_notes(QQuickItem* root) {
    int loads = 0;
    PitchPanelController c(deferred(kRate, false, &loads), capability());
    with_fakes(c);
    CHECK(c.open(root));
    // Nothing edited: Redo is the window's, as Undo is.
    CHECK(!c.claimCommand("edit.redo"));
    std::string why;
    CHECK(c.model().select(0) && c.model().set_value(ui_pitch::NoteField::Gain, -2, why));
    // Edits in hand and nothing undone: claimed, and said so.
    CHECK(c.claimCommand("edit.redo") && !c.model().notice().empty());
    CHECK(c.model().note(0).tune.gain_db == -2);
    CHECK(c.claimCommand("edit.undo") && c.model().note(0).tune.gain_db == 0);
    CHECK(c.claimCommand("edit.redo") && c.model().note(0).tune.gain_db == -2);
    return 0;
}

int undo_during_a_box_drag(QQuickItem* root) {
    int loads = 0;
    PitchPanelController c(deferred(kRate, false, &loads), capability());
    with_fakes(c);
    CHECK(c.open(root));
    QQuickItem* panel = c.panel();
    std::string why;
    CHECK(c.model().select(0) && c.model().split(0, why) && c.model().size() == 2);
    CHECK(c.model().select(1));
    QMetaObject::invokeMethod(panel, "pressedAt", Q_ARG(qreal, 1.0), Q_ARG(qreal, 1.0),
                              Q_ARG(int, int(Qt::ControlModifier)));
    QMetaObject::invokeMethod(panel, "draggedBy", Q_ARG(qreal, 20.0), Q_ARG(qreal, 20.0));
    CHECK(c.claimCommand("edit.undo") && c.model().size() == 1);
    QMetaObject::invokeMethod(panel, "draggedBy", Q_ARG(qreal, 30.0), Q_ARG(qreal, 30.0));
    for (const int i : c.model().selection().indices()) CHECK(i < int(c.model().size()));
    CHECK(panel->property("selectionBox").toMap().isEmpty());
    QMetaObject::invokeMethod(panel, "released");
    return 0;
}

int a_long_region_is_judged_off_the_thread(QQuickItem* root) {
    int loads = 0;
    PitchPanelController c(deferred(kInlineVerdictFrames + 1, true, &loads), capability());
    with_fakes(c);
    c.setRegionKey([] { return uint64_t{5}; });
    std::vector<std::function<void()>> jobs;
    c.setRunner([&jobs](std::function<void()> work, std::function<void()> done) {
        jobs.push_back([work, done] {
            work();
            done();
        });
    });
    // Asking reads nothing: the entry stays offered until the answer is in.
    CHECK(c.canOpen() && c.canOpen() && loads == 0 && jobs.size() == 1);
    // Opening reads nothing on this thread either, and still refuses silence.
    CHECK(c.open(root) && loads == 0 && jobs.size() == 2);
    jobs[1]();
    CHECK(loads == 1 && !c.model().is_open());
    CHECK(!c.panel()->property("notice").toString().isEmpty());
    jobs[0]();
    CHECK(!c.canOpen() && !c.disabledReason().isEmpty() && jobs.size() == 2);

    // An answer from the last session is dropped.
    c.sessionOpened();
    CHECK(c.canOpen() && jobs.size() == 3);
    c.sessionOpened();
    jobs[2]();
    CHECK(c.canOpen() && jobs.size() == 4);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    register_types();
    QQuickView view;
    QQmlComponent comp(view.engine());
    comp.setData("import QtQuick 2.15\nItem { width: 1280; height: 720 }", QUrl());
    auto* root = qobject_cast<QQuickItem*>(comp.create());
    CHECK(root != nullptr);
    root->setParent(&view);
    if (int r = redo_stays_with_the_notes(root)) return r;
    if (int r = undo_during_a_box_drag(root)) return r;
    if (int r = a_long_region_is_judged_off_the_thread(root)) return r;
    return 0;
}
