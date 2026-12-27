// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Pitch panel's timing row and audition (ADR-0398): a sideways drag, Align
// that only shows, a refused note, Listen before Apply, and an engine that goes
// away mid-render. And that no control of the panel is greyed once a take is in.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickView>
#include <cmath>
#include <cstdio>
#include <memory>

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

// One note, frames 6000 to 42000 of a one-second take.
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

bool capture(PitchCapture& cap, std::string&) {
    cap.region.id = 7;
    cap.region.position = 96000;
    cap.region.length = kRate;
    cap.region.rate = kRate;
    cap.region.name = "Lead";
    cap.mono.resize(kRate);
    for (std::size_t i = 0; i < cap.mono.size(); ++i) {
        cap.mono[i] = float(0.4 * std::sin(6.283185307179586 * 440.0 * double(i) / kRate));
    }
    return true;
}

ui_pitch::PitchCapability everything() {
    ui_pitch::PitchCapability c;
    c.available = true;
    return c;
}

void with_fakes(PitchPanelController& c) {
    c.setAnalyser(one_note);
    c.model().set_target_fn(same_target);
    c.setHasRegion([] { return true; });
}

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* child : item->childItems()) {
        if (QQuickItem* found = named(child, name)) return found;
    }
    return nullptr;
}

PitchHost align_host() {
    PitchHost host;
    host.align = [](const ui_pitch::PitchRegion&) {
        std::vector<AlignChoice> out(2);
        out[0].name = "Grid 1/4";
        out[0].find = [](std::vector<uint64_t>& to, std::string&) {
            to = {7200};
            return true;
        };
        out[1].name = "Drums";
        out[1].find = [](std::vector<uint64_t>&, std::string& why) {
            why = "the file is gone";
            return false;
        };
        return out;
    };
    host.beats = [](const ui_pitch::PitchRegion&) { return std::vector<uint64_t>{0, 24000}; };
    return host;
}

int nothing_is_greyed(QQuickItem* root) {
    PitchPanelController c(capture, everything);
    with_fakes(c);
    c.setHost(align_host());
    CHECK(c.open(root) && c.model().selected() == -1);
    QQuickItem* panel = c.panel();
    for (const char* dial : {"pitchCentre", "pitchDrift", "pitchVibrato", "pitchTransition",
                             "pitchFormant", "pitchGain", "pitchTiming", "pitchRate", "pitchDepth",
                             "pitchDelay", "pitchAttack"}) {
        QQuickItem* d = named(panel, dial);
        CHECK(d != nullptr && d->property("live").toBool());
    }
    for (const char* button : {"pitchUp", "pitchDown", "pitchSplit", "pitchJoin", "pitchAddVibrato",
                               "pitchCorrect", "pitchFoundKey", "pitchAlign", "pitchReset"}) {
        QQuickItem* b = named(panel, button);
        CHECK(b != nullptr && b->property("available").toBool());
    }
    CHECK(panel->property("inspector").toMap().value("name").toString() == "All notes");
    // The whole panel is on a 1280x720 screen.
    CHECK(named(panel, "pitchPanel")->height() <= 720.0);
    CHECK(named(panel, "pitchPanel")->width() <= 1280.0);
    return 0;
}

int a_sideways_drag_moves_in_time(QQuickItem* root) {
    PitchPanelController c(capture, everything);
    with_fakes(c);
    CHECK(c.open(root));
    QQuickItem* panel = c.panel();
    const QVariantMap note = panel->property("notes").toList().front().toMap();
    const double x = note.value("x").toDouble() + 0.5 * note.value("w").toDouble();
    const double y = note.value("y").toDouble() + 0.5 * note.value("h").toDouble();
    QMetaObject::invokeMethod(panel, "pressedAt", Q_ARG(qreal, x), Q_ARG(qreal, y), Q_ARG(int, 0));
    QMetaObject::invokeMethod(panel, "draggedBy", Q_ARG(qreal, 40.0), Q_ARG(qreal, 3.0));
    // The axis was chosen: a wobble up does not change the pitch as well.
    QMetaObject::invokeMethod(panel, "draggedBy", Q_ARG(qreal, 40.0), Q_ARG(qreal, 60.0));
    QMetaObject::invokeMethod(panel, "released");
    const api::TuneNote& t = c.model().note(0).tune;
    CHECK(t.move_start > 0 && t.move_start == t.move_end && t.correction_pct == 0);
    CHECK(panel->property("canUndoEdit").toBool() && !panel->property("canRedoEdit").toBool());
    QMetaObject::invokeMethod(panel, "undoEditClicked");
    CHECK(!c.model().edited() && panel->property("canRedoEdit").toBool());
    QMetaObject::invokeMethod(panel, "redoEditClicked");
    CHECK(c.model().edited());
    return 0;
}

int align_shows_and_move_moves(QQuickItem* root) {
    PitchPanelController c(capture, everything);
    with_fakes(c);
    c.setHost(align_host());
    CHECK(c.open(root));
    QQuickItem* panel = c.panel();
    CHECK(panel->property("alignNames").toStringList().size() == 2);
    CHECK(panel->property("beatLines").toList().size() == 2);

    // A source that cannot be read is said, held, and nothing is offered.
    QMetaObject::invokeMethod(panel, "alignChosen", Q_ARG(int, 1));
    QMetaObject::invokeMethod(panel, "alignClicked");
    CHECK(panel->property("notice").toString().contains("the file is gone"));
    CHECK(panel->property("proposalCount").toInt() == 0);
    QMetaObject::invokeMethod(panel, "noticeDismissed");

    QMetaObject::invokeMethod(panel, "alignChosen", Q_ARG(int, 0));
    QMetaObject::invokeMethod(panel, "alignClicked");
    CHECK(panel->property("proposals").toList().size() == 1 && !c.model().edited());
    CHECK(named(panel, "pitchProposal_0") != nullptr);
    QMetaObject::invokeMethod(panel, "proposalToggled", Q_ARG(int, 0));
    CHECK(panel->property("acceptedCount").toInt() == 0);
    QMetaObject::invokeMethod(panel, "acceptTimingClicked");
    CHECK(!c.model().edited() && !panel->property("notice").toString().isEmpty());
    QMetaObject::invokeMethod(panel, "noticeDismissed");
    QMetaObject::invokeMethod(panel, "proposalToggled", Q_ARG(int, 0));
    QMetaObject::invokeMethod(panel, "timingAmountMoved", Q_ARG(qreal, 50.0));
    QMetaObject::invokeMethod(panel, "acceptTimingClicked");
    CHECK(c.model().note(0).tune.move_start == 600);
    CHECK(panel->property("proposalCount").toInt() == 0);

    // The TIMING dial goes on from there.
    QMetaObject::invokeMethod(named(panel, "pitchTiming"), "turned", Q_ARG(double, 1.0));
    CHECK(c.model().note(0).tune.move_start == 1200);
    QMetaObject::invokeMethod(panel, "alignClicked");
    QMetaObject::invokeMethod(panel, "dropProposalsClicked");
    CHECK(panel->property("proposalCount").toInt() == 0);
    return 0;
}

int listens_before_apply(QQuickItem* root) {
    PitchPanelController c(capture, everything);
    with_fakes(c);
    std::vector<float> heard;
    int stops = 0, hushes = 0;
    uint64_t played_at = 0;
    bool refuse = false;
    PitchHost host;
    host.listen = [&](const std::vector<float>& mono, uint32_t rate, std::string& why) {
        if (refuse) {
            why = "The output is in use";
            return false;
        }
        heard = mono;
        return rate == kRate;
    };
    host.play = [&](uint64_t frame) { played_at = frame; };
    host.stop = [&] { ++stops; };
    host.hush = [&] { ++hushes; };
    c.setHost(std::move(host));
    CHECK(c.open(root));
    QQuickItem* panel = c.panel();
    CHECK(panel->property("canListen").toBool());
    CHECK(c.model().select(0));
    // The selected note alone, from the take.
    QMetaObject::invokeMethod(panel, "listenClicked", Q_ARG(bool, true));
    CHECK(heard.size() == 36000);
    QMetaObject::invokeMethod(panel, "playClicked");
    CHECK(played_at == 96000 + 6000);
    refuse = true;
    QMetaObject::invokeMethod(panel, "listenClicked", Q_ARG(bool, true));
    CHECK(panel->property("notice").toString().contains("in use"));
    QMetaObject::invokeMethod(panel, "stopClicked");
    CHECK(stops == 1);
    // Closing ends the phrase and leaves the session's transport alone.
    QMetaObject::invokeMethod(panel, "close");
    CHECK(stops == 1 && hushes == 1);
    return 0;
}

struct SilentSink final : ui_pitch::PitchCommandSink {
    uint64_t send(const std::string&, const std::string&, std::string&) override { return 41; }
};

int an_engine_gone_does_not_lock_the_panel(QQuickItem* root) {
    PitchPanelController c(capture, everything);
    c.setSink(std::make_unique<SilentSink>());
    with_fakes(c);
    CHECK(c.open(root));
    QQuickItem* panel = c.panel();
    QMetaObject::invokeMethod(panel, "correctClicked");
    QMetaObject::invokeMethod(panel, "applyClicked");
    CHECK(!panel->property("canEdit").toBool());
    c.engineLost();
    CHECK(panel->property("canEdit").toBool() && panel->property("canApply").toBool());
    CHECK(panel->property("notice").toString().contains("Apply again"));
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
    if (int r = nothing_is_greyed(root)) return r;
    if (int r = a_sideways_drag_moves_in_time(root)) return r;
    if (int r = align_shows_and_move_moves(root)) return r;
    if (int r = listens_before_apply(root)) return r;
    if (int r = an_engine_gone_does_not_lock_the_panel(root)) return r;
    return 0;
}
