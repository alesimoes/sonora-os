// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit window's entry to the Note Pitch panel (ADR-0143): offered only
// when the engine advertises pitch edit, enabled only with a region selected,
// opens the panel on the model it analysed, holds a refusal as a notice, and
// starts every opening from a clean model.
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

PitchPanelController::Capability capability(bool on) {
    return [on] {
        ui_pitch::PitchCapability c;
        c.available = on;
        if (!on) c.reason = "This engine was built without a pitch shifter.";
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
    c.setHasRegion([] { return true; });
    CHECK(c.canOpen());
    CHECK(c.open(root));
    QQuickItem* panel = c.panel();
    CHECK(panel != nullptr && panel->isVisible());
    CHECK(panel->property("available").toBool());
    CHECK(panel->property("regionName").toString() == "Lead");
    CHECK(c.model().is_open() && c.model().size() >= 1);
    CHECK(panel->property("notes").toList().size() == int(c.model().size()));

    // A drag on the first note reaches the model through the panel's signals.
    const QVariantMap note = panel->property("notes").toList().front().toMap();
    const double x = note.value("x").toDouble() + 0.5 * note.value("w").toDouble();
    const double y = note.value("y").toDouble() + 0.5 * note.value("h").toDouble();
    CHECK(!c.model().edited());
    QMetaObject::invokeMethod(panel, "pressedAt", Q_ARG(qreal, x), Q_ARG(qreal, y));
    QMetaObject::invokeMethod(panel, "draggedBy", Q_ARG(qreal, -40.0));
    QMetaObject::invokeMethod(panel, "released");
    CHECK(c.model().edited());

    // Opened again, the last region's edits are gone: a new session.
    CHECK(c.open(root));
    CHECK(c.panel() == panel);
    CHECK(!c.model().edited());
    return 0;
}

int refusal_is_held(QQuickItem* root) {
    PitchPanelController c(region_capture(false), capability(true));
    c.setHasRegion([] { return true; });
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
    c.setHasRegion([] { return true; });
    CHECK(c.open(root));
    QQuickItem* panel = c.panel();
    const QVariantMap note = panel->property("notes").toList().front().toMap();
    QMetaObject::invokeMethod(panel, "pressedAt", Q_ARG(qreal, note.value("x").toDouble() + 2),
                              Q_ARG(qreal, note.value("y").toDouble() + 2));
    QMetaObject::invokeMethod(panel, "draggedBy", Q_ARG(qreal, -40.0));
    QMetaObject::invokeMethod(panel, "released");
    QMetaObject::invokeMethod(panel, "applyClicked");
    CHECK(sink->sent == 1 && sink->command == "sample.edit");
    CHECK(c.model().pending() && !panel->property("canEdit").toBool());

    // A refusal from the engine is held on the panel, and editing resumes.
    c.applyReply(41, false, "No pitch shifter in this build");
    CHECK(!c.model().pending() && panel->property("canEdit").toBool());
    CHECK(panel->property("notice").toString().contains("No pitch shifter"));

    // An accepted render makes the notes stale: the copy is what plays now.
    QMetaObject::invokeMethod(panel, "applyClicked");
    CHECK(sink->sent == 2);
    c.applyReply(41, true, "");
    CHECK(!c.model().pending() && c.model().stale());
    CHECK(!panel->property("canEdit").toBool());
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
    if (int r = enable_table(root)) return r;
    if (int r = verdict_is_cached_per_region()) return r;
    if (int r = apply_sends_and_the_reply_comes_back(root)) return r;
    return 0;
}
