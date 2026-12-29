// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every control of the rack and console faceplates, over each processor's real
// ranges, units and labels (scenes/faceplate_catalog_units.h):
//   - every parameter has a control on the panel (quality is in the title
//     strip), with a tooltip that says what it does;
//   - the control changes its own parameter, and a knob shows the value and
//     unit of both ends of its travel;
//   - at 1280x720 no printed word overlaps, is cut, or leaves the panel.
#include <algorithm>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <cmath>
#include <cstdio>
#include <string>

#include "clarity_rig.h"
#include "faceplate_words.h"
#include "plugin_faceplate.h"
#include "scenes/faceplate_catalog_units.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::test;

namespace {

int failures = 0;

void expect(bool ok, const std::string& unit, const std::string& key, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL %s %s: %s\n", unit.c_str(), key.c_str(), what);
    ++failures;
}

QString q(const std::string& s) { return QString::fromStdString(s); }

QVariantMap now(ClarityRig& r, const std::string& key) { return r.inserts.panelValues().value(q(key)).toMap(); }
double position(ClarityRig& r, const std::string& key) { return now(r, key).value(k("position")).toDouble(); }
int step(ClarityRig& r, const std::string& key) { return now(r, key).value(k("step")).toInt(); }
QString text(ClarityRig& r, const std::string& key) { return now(r, key).value(k("text")).toString(); }

void put(ClarityRig& r, const std::string& key, double pos) {
    r.inserts.paramBegin();
    r.inserts.paramPosition(q(key), pos);
    r.inserts.paramEnd();
    r.settle();
}

void click(ClarityRig& r, QQuickItem* item) {
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(item));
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

// The decimals a value of `unit` is read in: dB in tenths (hundredths where one
// was set), cents in tenths, octaves in hundredths, per cent and zero whole.
int decimals_of(float a, const std::string& unit) {
    if (unit == "dB") return a < 10.0f && std::lround(a * 100.0f) % 10 != 0 ? 2 : 1;
    if (a == 0.0f || unit == "%") return 0;
    if (unit == "ct") return 1;
    if (unit == "oct") return 2;
    return a >= 100.0f ? 0 : a >= 10.0f ? 1 : a >= 0.1f ? 2 : 3;
}

// The end of a knob's travel. AS Channel opens in EQ type A, whose bands end
// at +-15 dB and Q 2.5 (ADR-0406 section 2); type B is in ui_faceplate_channel.
float travel_end(const std::string& unit, const api::PluginParam& p, bool top) {
    const float value = top ? p.max : p.min;
    if (unit != "channel") return value;
    if (p.key.find("f_gain") != std::string::npos) return top ? 15.0f : -15.0f;
    const bool filter = p.key == "hpf_q" || p.key == "lpf_q";
    return top && !filter && p.key.find("f_q") != std::string::npos ? 2.5f : value;
}

// What the panel must read for `value`: the number and the unit; AS Channel's filters read "off" at the end of their travel.
QString reads(const api::PluginParam& p, float value) {
    if (!p.labels.empty()) return q(p.labels[static_cast<std::size_t>(std::lround(value - p.min))]);
    if ((p.key == "hpf_freq" && value < 20.0f) || (p.key == "lpf_freq" && value > 16000.0f)) return k("off");
    const int decimals = decimals_of(std::fabs(value), p.unit);
    const QString n = QString::number(value == 0.0f ? 0.0 : static_cast<double>(value), 'f', decimals);
    return p.unit.empty() ? n : n + k(" ") + q(p.unit);
}

// The tooltip's words (FaceHelp.js), read as the faceplate reads them.
class Tips {
public:
    Tips() {
        QQmlComponent c(&engine_);
        c.setData("import QtQml\nimport \"FaceHelp.js\" as W\n"
                  "QtObject { function help(key, keys) { return W.help(key, W.unit(k => keys.indexOf(k) >= 0)) } }\n",
                  QUrl(QStringLiteral("qrc:/sonora/qml/FaceHelpControls.qml")));
        object_ = c.create();
        if (object_ == nullptr) std::fprintf(stderr, "%s\n", qPrintable(c.errorString()));
    }
    ~Tips() { delete object_; }
    QString help(const std::string& key, const api::PluginInfo& info) {
        QVariantList keys;
        for (const api::PluginParam& p : info.params) keys.append(q(p.key));
        QVariant out;
        if (object_ != nullptr)
            QMetaObject::invokeMethod(object_, "help", Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, q(key)),
                                      Q_ARG(QVariant, QVariant(keys)));
        return out.toString();
    }

private:
    QQmlEngine engine_;
    QObject* object_ = nullptr;
};

// A control drawn only in a mode is looked at in that mode.
void open_gates(ClarityRig& r, const Faceplate& face, const std::string& key) {
    if (face.rack == nullptr) return;
    for (const FaceControl& c : face.rack->controls) {
        if (key != c.key) continue;
        if (c.enabled_key[0] != '\0') r.inserts.paramStep(k(c.enabled_key), c.enabled_step);
        if (!c.among.empty()) r.inserts.paramStep(k(c.among_key), c.among.front());
        if (c.from_key[0] != '\0') put(r, c.from_key, 1.0);
        r.settle();
    }
}

// Printed positions (a ring, a rotary selector, a row of buttons): each picks its step.
bool picks(ClarityRig& r, QQuickItem* plate, const api::PluginParam& p, const std::string& unit) {
    for (const char* prefix : {"faceMarkArea_", "faceSelectorMark_", "faceButtonArea_"}) {
        const QString stem = k(prefix) + q(p.key) + k("_");
        if (named(plate, stem + k("0")) == nullptr) continue;
        for (int i = static_cast<int>(p.labels.size()) - 1; i >= 0; --i) {
            QQuickItem* mark = named(plate, stem + QString::number(i));
            expect(mark != nullptr && mark->isVisible(), unit, p.key, "a position is not on the panel");
            if (mark == nullptr) continue;
            click(r, mark);
            expect(step(r, p.key) == i, unit, p.key, "a printed position picks another step");
            expect(text(r, p.key) == q(p.labels[static_cast<std::size_t>(i)]), unit, p.key, "wrong value");
        }
        return true;
    }
    return false;
}

bool flips(ClarityRig& r, QQuickItem* plate, const api::PluginParam& p, const std::string& unit) {
    for (const char* prefix : {"faceToggleArea_", "faceButtonArea_"}) {
        QQuickItem* area = named(plate, k(prefix) + q(p.key));
        if (area == nullptr) continue;
        expect(area->isVisible(), unit, p.key, "switch not drawn");
        for (int i = 0; i < 2; ++i) {
            const int before = step(r, p.key);
            click(r, area);
            expect(step(r, p.key) == 1 - before, unit, p.key, "the switch does not flip it");
            if (!p.labels.empty())
                expect(text(r, p.key) == q(p.labels[static_cast<std::size_t>(step(r, p.key))]), unit, p.key,
                       "wrong value");
        }
        return true;
    }
    return false;
}

bool turns(ClarityRig& r, QQuickItem* plate, const api::PluginParam& p, const std::string& unit) {
    QQuickItem* knob = named(plate, k("faceKnob_") + q(p.key));
    if (knob == nullptr) return false;
    expect(knob->isVisible(), unit, p.key, "knob not drawn");
    QQuickItem* face = named(plate, k("face_") + q(p.key));
    const bool inverted = face != nullptr && face->property("invert").toBool();
    for (const double end : {0.0, 1.0}) {
        put(r, p.key, end);
        const QString want = reads(p, travel_end(unit, p, end == 1.0));
        if (text(r, p.key) != want)
            std::fprintf(stderr, "  reads '%s', not '%s'\n", qPrintable(text(r, p.key)), qPrintable(want));
        expect(text(r, p.key) == want, unit, p.key, "wrong value or unit");
        expect(knob->property("valueText").toString() == want, unit, p.key, "the knob says something else");
        QQuickItem* printed = named(plate, k("faceValue_") + q(p.key));
        if (printed != nullptr) expect(printed->property("text").toString() == want, unit, p.key, "printed value");
    }
    const bool stepped = !p.labels.empty();
    put(r, p.key, stepped ? (inverted ? 1.0 : 0.0) : 0.5);
    const double before = position(r, p.key);
    drag_up(r, knob, stepped ? 80 : 30);
    expect(inverted ? position(r, p.key) < before : position(r, p.key) > before, unit, p.key,
           "a drag up does not turn it");
    return true;
}

bool listed(ClarityRig& r, const std::string& key) {
    for (const QVariant& s : r.inserts.panelSections())
        for (const QVariant& p : s.toMap().value(k("params")).toList())
            if (p.toMap().value(k("key")).toString() == q(key)) return true;
    return false;
}

int controls(Tips& tips, const std::string& unit) {
    const api::PluginInfo info = *facecat::real_entry(unit);
    const Faceplate* face = faceplate_for(info);
    if (face == nullptr) {
        expect(false, unit, "", "no faceplate");
        return 0;
    }
    ClarityRig r(2, {info});
    if (!r.open("mix", 1600, 900)) return 1;
    r.show_panel(0);
    QQuickItem* plate = named(r.root, k("faceplateView"));
    if (plate == nullptr) return 1;
    for (const api::PluginParam& p : info.params) {
        if (p.key == "lv2_enabled" || p.key == "quality") continue;
        expect(!tips.help(p.key, info).isEmpty(), unit, p.key, "no tooltip");
        open_gates(r, *face, p.key);
        if (face->rack != nullptr) {
            const auto& retired = face->rack->retired;
            if (std::any_of(retired.begin(), retired.end(), [&](const char* key) { return p.key == key; })) continue;
            // Behind Advanced: in the list under the panel, not on it.
            if (std::any_of(face->rack->controls.begin(), face->rack->controls.end(),
                            [&](const FaceControl& c) { return c.advanced && p.key == c.key; })) {
                expect(listed(r, p.key), unit, p.key, "not listed under Advanced");
                continue;
            }
        }
        const bool found = picks(r, plate, p, unit) || (p.steps == 2 && flips(r, plate, p, unit)) ||
                           turns(r, plate, p, unit);
        expect(found, unit, p.key, "not on the panel");
    }
    return 0;
}

void words_clear(ClarityRig& r, QQuickItem* plate, const std::string& unit) {
    expect(overlapping_words(r.root, plate, unit.c_str()) == 0, unit, "", "words overlap");
    sonora::ui::test::Words found;
    collect_words(r.root, plate, found);
    const QRectF bounds = rect_in(r.root, plate).adjusted(-1.0, -1.0, 1.0, 1.0);
    for (std::size_t i = 0; i < found.boxes.size(); ++i)
        expect(bounds.contains(found.boxes[i]), unit, found.names[i].toStdString(), "leaves the panel");
}

void nothing_cut(QQuickItem* item, const std::string& unit) {
    if (!item->isVisible()) return;
    const QString said = item->property("text").toString();
    if (!said.isEmpty() && item->property("truncated").isValid()) {
        const bool cut = item->property("truncated").toBool() ||
                         item->property("contentWidth").toDouble() > item->width() + 1.0;
        expect(!cut, unit, said.toStdString(), "text is cut");
    }
    for (QQuickItem* c : item->childItems()) nothing_cut(c, unit);
}

int layout(const std::string& unit) {
    const api::PluginInfo info = *facecat::real_entry(unit);
    ClarityRig r(2, {info});
    if (!r.open("mix", 1280, 720)) return 1;
    r.show_panel(0);
    QQuickItem* plate = named(r.root, k("faceplateView"));
    if (plate == nullptr) return 1;
    // At the defaults, then everything at the bottom and at the top of its travel.
    for (const double end : {-1.0, 0.0, 1.0}) {
        if (end >= 0.0)
            for (const api::PluginParam& p : info.params)
                if (p.key != "lv2_enabled" && p.key != "quality") put(r, p.key, end);
        r.polish();
        words_clear(r, plate, unit);
        nothing_cut(plate, unit);
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    Tips tips;
    for (const char* unit : {"root", "console_eq", "channel", "micro_pitch", "stepped_eq", "punch", "air", "exciter",
                             "spring", "rotary", "filter", "vocal_rider",
                             "tonaltrim"})
        if (controls(tips, unit) || layout(unit)) return 1;
    // AS Drum Trigger's controls are exercised by ui_drum_trigger_face; its words here.
    if (layout("drumtrigger")) return 1;
    if (failures != 0) return 1;
    std::puts("faceplate_controls: ok");
    return 0;
}
