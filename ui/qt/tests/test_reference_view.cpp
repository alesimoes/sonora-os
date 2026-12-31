// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Loudness' Reference view (ADR-0419) from its QML over a model written in
// QML: the switch, the analysis being on only while the view is, the state in
// words, the held notice and the region labels.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QVariantMap>
#include <cstdio>
#include <memory>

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

const char* const kRefsStub = R"(
import QtQuick
QtObject {
    property bool active: false
    property int viewMode: 0
    property bool last10: false
    property var references: [ { name: "song.wav", length: "3:20", enabled: true, note: "", bad: false } ]
    property int maxReferences: 8
    property var mixDb: []
    property var referenceDb: []
    property var differenceDb: []
    property var regions: []
    property var shares: []
    property string matchedText: ""
    property string stateText: "Nothing played yet: press play."
    property string notice: ""
    function add(p) { return true }
    function remove(i) {}
    function setEnabled(i, on) {}
    function reset() {}
    function clearNotice() { notice = "" }
}
)";

const char* const kMonitorStub = R"(
import QtQuick
QtObject {
    property QtObject reference: null
    property bool live: true
    property string sourceKind: "master"
    property int sourceId: -1
    property var sources: []
    property string refusal: ""
    function selectSource(kind, id) {}
}
)";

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

std::unique_ptr<QObject> make(QQmlEngine& engine, const char* source) {
    QQmlComponent comp(&engine);
    comp.setData(QByteArray(source), QUrl());
    return std::unique_ptr<QObject>(comp.create());
}

void the_view_over_the_model() {
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    const auto refs = make(engine, kRefsStub);
    const auto monitor = make(engine, kMonitorStub);
    monitor->setProperty("reference", QVariant::fromValue(refs.get()));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/loudness/LoudnessMonitorWindow.qml")));
    QVariantMap props;
    props.insert("monitor", QVariant::fromValue(monitor.get()));
    const std::unique_ptr<QObject> window(comp.createWithInitialProperties(props));
    if (!window) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(window != nullptr);
    if (!window) return;

    CHECK(find(window.get(), "balanceState") == nullptr && !refs->property("active").toBool());
    refs->setProperty("viewMode", 1);
    CHECK(refs->property("active").toBool());
    QObject* state = find(window.get(), "balanceState");
    CHECK(state != nullptr && state->property("text").toString() == "Nothing played yet: press play.");
    CHECK(find(window.get(), "balanceRegionLabel") == nullptr);

    CHECK(find(window.get(), "balanceShareKey") == nullptr);
    QVariantMap slice;
    slice["name"] = "Guitars";
    slice["colour"] = 2;
    QVariantList share;
    for (int i = 0; i < 109; ++i) share << 1.0;
    slice["share"] = share;
    refs->setProperty("shares", QVariantList{slice});
    QObject* key = find(window.get(), "balanceShareKey");
    CHECK(key != nullptr && key->property("name").toString() == "Guitars");

    QVariantMap region;
    region["peak"] = 50;
    region["peakDb"] = 3.4;
    region["label"] = "526 Hz +3.4 dB";
    region["owner"] = "Guitars 62%";
    region["colour"] = 2;
    refs->setProperty("regions", QVariantList{region});
    QObject* label = find(window.get(), "balanceRegionLabel");
    CHECK(label != nullptr && label->property("owner").toString() == "Guitars 62%");

    refs->setProperty("notice", "There are already 8 references. Remove one first.");
    QObject* notice = find(window.get(), "balanceNotice");
    CHECK(notice != nullptr && notice->property("visible").toBool());

    refs->setProperty("viewMode", 0);
    CHECK(!refs->property("active").toBool());
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    the_view_over_the_model();
    if (failures != 0) return 1;
    std::puts("reference view: ok");
    return 0;
}
