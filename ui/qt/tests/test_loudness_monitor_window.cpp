// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sonora Loudness window (ADR-0354, docs/design/loudness-monitor.md), loaded
// from its QML against stand-in models written in QML: it opens and closes
// (closing puts the tap back to Off), the source selector shows what the
// model lists and a pick reaches the model, an alarm lamp lights on a forced
// model state and goes dark with the engine, an offline figure is a dash, a
// refusal is held on the window, and nothing on the faceplate names a maker.
// No test here waits on a clock; the models are values set by hand.
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QGuiApplication>
#include <QJSValue>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QStringList>
#include <QVariantMap>
#include <cstdio>

#include "register_types.h"

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

// Delegates a Repeater makes hang off the visual tree, not the object tree.
QObject* find(QObject* root, const char* name) {
    if (root->objectName() == QLatin1String(name)) return root;
    for (QObject* c : root->children()) {
        if (QObject* f = find(c, name)) return f;
    }
    if (auto* item = qobject_cast<QQuickItem*>(root)) {
        for (QQuickItem* c : item->childItems()) {
            if (QObject* f = find(c, name)) return f;
        }
    }
    return nullptr;
}

QVariantList as_list(QVariant v) {
    if (v.canConvert<QJSValue>()) v = v.value<QJSValue>().toVariant();
    return v.toList();
}

const char* const kLoudnessStub = R"(
import QtQuick
QtObject {
    property bool alive: true
    property string integratedText: "-23.4"
    property string momentaryText: "-22.0"
    property string shortTermText: "-23.0"
    property string rangeText: "6.5"
    property string truePeakText: "-3.1"
    property double momentary: -22
    property double shortTerm: -23
    property double integrated: -23.4
    property bool truePeakOver: false
    property double targetLufs: -23
    property double toleranceLu: 1
    property string targetText: "-23 LUFS"
    property string deltaText: "-0.4 LU"
    property int verdict: 1
    property double balanceLr: 0.5
    property double balanceMs: -3
    property double correlation: 0.8
    property bool canReset: true
    property string refusal: ""
    property int resets: 0
    function reset() { resets += 1; return true }
}
)";

const char* const kMonitorStub = R"(
import QtQuick
QtObject {
    property bool live: true
    property string sourceKind: "off"
    property int sourceId: -1
    property string sourceLabel: "Off"
    property var sources: [
        { kind: "off", id: -1, label: "Off" },
        { kind: "master", id: -1, label: "Master" },
        { kind: "bus", id: 1, label: "Bus 1" },
        { kind: "track", id: 0, label: "Kick" } ]
    property bool alarmOverTarget: false
    property bool alarmTruePeak: false
    property bool alarmCorrelation: false
    property double correlation: 0.8
    property var correlationHistory: [0.8, 0.7, 0.9]
    property var histogramBins: [0, 0, 3, 5, 3, 0]
    property var dynamicsShortTerm: [-24, -23, -22]
    property var dynamicsRange: [3, 4, 5]
    property bool canReset: true
    property string refusal: ""
    property int resets: 0
    property string lastKind: ""
    property int lastId: -2
    function selectSource(kind, id) { lastKind = kind; lastId = id; sourceKind = kind; sourceId = id }
    function reset() { resets += 1 }
}
)";

struct Rig {
    QQmlEngine engine;
    QObject* loudness = nullptr;
    QObject* monitor = nullptr;
    QObject* window = nullptr;

    QObject* make(const char* source) {
        QQmlComponent comp(&engine);
        comp.setData(QByteArray(source), QUrl());
        QObject* o = comp.create();
        if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
        return o;
    }
    explicit Rig(bool with_monitor = true) {
        engine.addImportPath(QStringLiteral("qrc:/"));
        loudness = make(kLoudnessStub);
        if (with_monitor) monitor = make(kMonitorStub);
        QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/loudness/LoudnessMonitorWindow.qml")));
        QVariantMap props;
        props.insert("loudness", QVariant::fromValue(loudness));
        if (monitor != nullptr) props.insert("monitor", QVariant::fromValue(monitor));
        window = comp.createWithInitialProperties(props);
        if (window == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    }
    ~Rig() {
        delete window;
        delete monitor;
        delete loudness;
    }
};

void window_opens_with_its_parts() {
    Rig rig;
    CHECK(rig.window != nullptr);
    if (rig.window == nullptr) return;
    CHECK(rig.window->objectName() == "loudnessMonitorWindow");
    CHECK(rig.window->property("width").toDouble() >= rig.window->property("minW").toDouble());
    CHECK(rig.window->property("height").toDouble() >= rig.window->property("minH").toDouble());
    for (const char* part : {"loudnessMonitorHeader", "loudnessFaceplate", "loudnessGoniometer", "loudnessCorrelation",
                             "loudnessHistogram", "loudnessDynamics", "loudnessAlarms", "loudnessMonitorCorner",
                             "loudnessFigureIntegrated", "loudnessBarMomentary", "faceButtons_loudnessReset"}) {
        if (find(rig.window, part) == nullptr) std::fprintf(stderr, "missing part %s\n", part);
        CHECK(find(rig.window, part) != nullptr);
    }
    // Opened with nothing chosen: the master.
    CHECK(rig.monitor->property("lastKind").toString() == "master");
}

void the_cross_closes_and_puts_the_tap_off() {
    Rig rig;
    if (rig.window == nullptr) return;
    QSignalSpy closed(rig.window, SIGNAL(closeRequested()));
    QObject* cross = find(rig.window, "loudnessMonitorClose");
    CHECK(cross != nullptr);
    if (cross == nullptr) return;
    QMetaObject::invokeMethod(cross, "clicked", Q_ARG(QVariant, QVariant()));
    CHECK(closed.count() == 1);
    CHECK(rig.monitor->property("lastKind").toString() == "off");
}

void the_selector_shows_the_sources_and_a_pick_reaches_the_model() {
    Rig rig;
    if (rig.window == nullptr) return;
    QObject* selector = find(rig.window, "loudnessSourceSelector");
    CHECK(selector != nullptr);
    if (selector == nullptr) return;
    const QVariantList labels = as_list(selector->property("labels"));
    CHECK(labels.size() == 4);
    CHECK(labels.value(0).toString() == "Off" && labels.value(1).toString() == "Master" &&
          labels.value(2).toString() == "Bus 1" && labels.value(3).toString() == "Kick");
    // The window opened on the master.
    CHECK(selector->property("current").toInt() == 1);
    QObject* drop = find(selector, "loudnessSourceDrop");
    CHECK(drop != nullptr);
    if (drop == nullptr) return;
    QMetaObject::invokeMethod(drop, "picked", Q_ARG(int, 3));
    CHECK(rig.monitor->property("lastKind").toString() == "track");
    CHECK(rig.monitor->property("lastId").toInt() == 0);
    CHECK(selector->property("current").toInt() == 3);
    QMetaObject::invokeMethod(drop, "picked", Q_ARG(int, 2));
    CHECK(rig.monitor->property("lastKind").toString() == "bus");
    CHECK(rig.monitor->property("lastId").toInt() == 1);
}

void an_alarm_lamp_lights_on_a_forced_state_and_goes_dark_offline() {
    Rig rig;
    if (rig.window == nullptr) return;
    QObject* target = find(rig.window, "loudnessAlarmTarget");
    QObject* peak = find(rig.window, "loudnessAlarmTruePeak");
    QObject* phase = find(rig.window, "loudnessAlarmPhase");
    CHECK(target != nullptr && peak != nullptr && phase != nullptr);
    if (target == nullptr || peak == nullptr || phase == nullptr) return;
    CHECK(!target->property("lit").toBool() && !peak->property("lit").toBool() && !phase->property("lit").toBool());
    rig.monitor->setProperty("alarmTruePeak", true);
    CHECK(peak->property("lit").toBool());
    CHECK(!target->property("lit").toBool() && !phase->property("lit").toBool());
    rig.monitor->setProperty("alarmCorrelation", true);
    rig.monitor->setProperty("alarmOverTarget", true);
    CHECK(target->property("lit").toBool() && phase->property("lit").toBool());
    // The engine goes: a dark lamp then means "no reading", so nothing stays lit.
    rig.loudness->setProperty("alive", false);
    CHECK(!target->property("lit").toBool() && !peak->property("lit").toBool() && !phase->property("lit").toBool());
}

void an_offline_figure_is_a_dash() {
    Rig rig;
    if (rig.window == nullptr) return;
    QObject* figure = find(rig.window, "loudnessFigureIntegrated");
    CHECK(figure != nullptr);
    if (figure == nullptr) return;
    QObject* value = find(figure, "ledFigureValue");
    CHECK(value != nullptr);
    if (value == nullptr) return;
    CHECK(value->property("text").toString() == "-23.4");
    rig.loudness->setProperty("alive", false);
    CHECK(value->property("text").toString() == "--");
    QObject* corr = find(rig.window, "correlationValue");
    CHECK(corr != nullptr && corr->property("text").toString() == "--");
    CHECK(find(rig.window, "goniometerOffline")->property("visible").toBool());
}

void the_correlation_needle_reads_the_model() {
    Rig rig;
    if (rig.window == nullptr) return;
    QObject* corr = find(rig.window, "correlationValue");
    CHECK(corr != nullptr && corr->property("text").toString() == "+0.80");
    rig.monitor->setProperty("correlation", -0.5);
    CHECK(corr->property("text").toString() == "-0.50");
    // Above 1 is "none yet": a dash, never the middle of the scale.
    rig.monitor->setProperty("correlation", 2.0);
    CHECK(corr->property("text").toString() == "--");
}

void reset_goes_to_the_model_and_a_refusal_is_held() {
    Rig rig;
    if (rig.window == nullptr) return;
    QObject* notice = find(rig.window, "loudnessMonitorNotice");
    CHECK(notice != nullptr && !notice->property("visible").toBool());
    QObject* reset = find(rig.window, "faceButtons_loudnessReset");
    CHECK(reset != nullptr);
    if (reset != nullptr) QMetaObject::invokeMethod(reset, "picked", Q_ARG(int, 0), Q_ARG(int, 0));
    CHECK(rig.monitor->property("resets").toInt() == 1);
    rig.monitor->setProperty("refusal", "This engine has no loudness tap.");
    CHECK(notice->property("visible").toBool());
    CHECK(notice->property("message").toString() == "This engine has no loudness tap.");
}

void without_a_monitor_model_the_window_says_so() {
    Rig rig(false);
    CHECK(rig.window != nullptr);
    if (rig.window == nullptr) return;
    QObject* notice = find(rig.window, "loudnessMonitorNotice");
    CHECK(notice != nullptr && notice->property("visible").toBool());
    QObject* peak = find(rig.window, "loudnessAlarmTruePeak");
    CHECK(peak != nullptr && !peak->property("lit").toBool());
}

// Makers, brands and models the faceplate must never name (ADR-0011,
// .claude/rules/design-faceplates.md): whole words, any case.
void the_faceplate_names_no_maker() {
    static const QStringList kBrands = {"pultec", "fairchild", "urei", "neve", "ssl", "api", "ampex", "studer",
                                        "lexicon", "eventide", "universal audio", "waves", "pro tools", "logic pro",
                                        "tc electronic", "rtw", "nugen", "izotope", "dolby", "orban", "sonnox"};
    int files = 0;
    QDirIterator it(QStringLiteral(":/sonora/qml/loudness"), {QStringLiteral("*.qml")}, QDir::Files);
    while (it.hasNext()) {
        const QString path = it.next();
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        ++files;
        const QString text = QString::fromUtf8(f.readAll());
        for (const QString& b : kBrands) {
            const QRegularExpression re(QStringLiteral("(?<![A-Za-z0-9])") + QRegularExpression::escape(b) +
                                            QStringLiteral("(?![A-Za-z0-9])"),
                                        QRegularExpression::CaseInsensitiveOption);
            if (re.match(text).hasMatch()) std::fprintf(stderr, "%s names \"%s\"\n", qPrintable(path), qPrintable(b));
            CHECK(!re.match(text).hasMatch());
        }
    }
    CHECK(files >= 10);
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    window_opens_with_its_parts();
    the_cross_closes_and_puts_the_tap_off();
    the_selector_shows_the_sources_and_a_pick_reaches_the_model();
    an_alarm_lamp_lights_on_a_forced_state_and_goes_dark_offline();
    an_offline_figure_is_a_dash();
    the_correlation_needle_reads_the_model();
    reset_goes_to_the_model_and_a_refusal_is_held();
    without_a_monitor_model_the_window_says_so();
    the_faceplate_names_no_maker();
    if (failures == 0) std::printf("test_ui_loudness_monitor_window: all passed\n");
    return failures == 0 ? 0 : 1;
}
