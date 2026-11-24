// SPDX-License-Identifier: GPL-3.0-or-later
//
// The insert panel's controls (ui.insert_controls), Knob, Fader and the cell
// that holds them:
//   reset     a double-click returns a knob or a fader to its default
//   wheel     a turn moves the control under the pointer, Shift for fine; a run
//             of turns is one gesture (one begin, one end); with the owner's
//             `wheelEnabled` off (an overlay is open) it moves nothing
//   fine      Shift or Ctrl while dragging moves a tenth
//   typing    a double-click on the readout opens a field; Return sends the
//             text, a refusal leaves it open, Escape leaves the value alone
//   marker    every control type shows an automation lane
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <QWheelEvent>
#include <cmath>
#include <cstdio>

#include "register_types.h"

using namespace sonora::ui;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            return 1;                                                                  \
        }                                                                              \
    } while (0)

namespace {

class Log : public QObject {
    Q_OBJECT
public:
    int begins = 0, ends = 0, resets = 0, moves = 0;
    double last = -1;
    QObject* target = nullptr;
public slots:
    void onBegin() { ++begins; }
    void onEnd() { ++ends; }
    void onReset() { ++resets; }
    void onMoved(qreal p) {
        last = p;
        ++moves;
        target->setProperty("position", p);
    }
};

// What InsertModel offers the cell; paramSetText is the part it lacks today.
class Stub : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap panelValues MEMBER values CONSTANT)
public:
    QVariantMap values;
    QString typed;
    bool accept = true;
    int resets = 0;
    Q_INVOKABLE void paramBegin() {}
    Q_INVOKABLE void paramEnd() {}
    Q_INVOKABLE void paramPosition(const QString&, qreal) {}
    Q_INVOKABLE void paramStep(const QString&, int) {}
    Q_INVOKABLE void paramReset(const QString&) { ++resets; }
    Q_INVOKABLE bool paramSetText(const QString&, const QString& text) {
        typed = text;
        return accept;
    }
};

bool wheel(QQuickView& v, QPoint at, int delta, Qt::KeyboardModifiers m = {}) {
    QWheelEvent e(QPointF(at), QPointF(v.mapToGlobal(at)), QPoint(), QPoint(0, delta), Qt::NoButton, m,
                  Qt::NoScrollPhase, false);
    return QGuiApplication::sendEvent(&v, &e);
}

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems())
        if (QQuickItem* f = named(c, name)) return f;
    return nullptr;
}

QPoint centre(QQuickItem* i) { return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint(); }

bool near(double a, double b, double eps = 1e-6) { return std::fabs(a - b) < eps; }

// Knob and Fader share the contract; `drag` is the pixels for the whole travel.
int control(const char* file, double drag) {
    QQuickView view;
    view.setInitialProperties({{QStringLiteral("position"), 0.5},
                               {QStringLiteral("defaultPosition"), 0.25},
                               {QStringLiteral("wheelEnabled"), true}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/") + QString::fromLatin1(file)));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    CHECK(QTest::qWaitForWindowActive(&view));
    QQuickItem* c = view.rootObject();
    Log log;
    log.target = c;
    QObject::connect(c, SIGNAL(begin()), &log, SLOT(onBegin()));
    QObject::connect(c, SIGNAL(end()), &log, SLOT(onEnd()));
    QObject::connect(c, SIGNAL(reset()), &log, SLOT(onReset()));
    QObject::connect(c, SIGNAL(moved(qreal)), &log, SLOT(onMoved(qreal)));
    const QPoint at = centre(c);

    // The wheel: one run is one gesture; Shift turns a tenth of a notch.
    QTest::mouseMove(&view, at);
    wheel(view, at, 120);
    wheel(view, at, 120);
    CHECK(log.begins == 1 && log.moves == 2 && near(log.last, 0.52));
    CHECK(QMetaObject::invokeMethod(c, "finishWheel"));
    CHECK(log.ends == 1);
    wheel(view, at, -120, Qt::ShiftModifier);
    QMetaObject::invokeMethod(c, "finishWheel");
    CHECK(log.begins == 2 && log.ends == 2 && near(log.last, 0.519, 1e-9));
    // An overlay is open: the turn changes nothing.
    c->setProperty("wheelEnabled", false);
    const int moves = log.moves;
    wheel(view, at, 120);
    CHECK(log.moves == moves && log.begins == 2);
    c->setProperty("wheelEnabled", true);

    // Shift and Ctrl while dragging are both fine.
    for (Qt::KeyboardModifier m : {Qt::ShiftModifier, Qt::ControlModifier}) {
        c->setProperty("position", 0.5);
        QTest::mousePress(&view, Qt::LeftButton, {}, at);
        QTest::mouseEvent(QTest::MouseMove, &view, Qt::LeftButton, m, at - QPoint(0, 20));
        QTest::mouseRelease(&view, Qt::LeftButton, m, at - QPoint(0, 20));
        CHECK(near(log.last, 0.5 + 20.0 / drag * 0.1, 1e-6));
    }

    // A double-click is the default; it moved nothing itself.
    c->setProperty("position", 0.8);
    const int resets = log.resets;
    QTest::mouseDClick(&view, Qt::LeftButton, {}, at);
    CHECK(log.resets == resets + 1);
    return 0;
}

QVariantMap param(const char* control, bool automated) {
    return {{QStringLiteral("key"), QStringLiteral("k")},
            {QStringLiteral("name"), QStringLiteral("Gain")},
            {QStringLiteral("control"), QString::fromLatin1(control)},
            {QStringLiteral("origin"), 0.0},
            {QStringLiteral("defaultPosition"), 0.5},
            {QStringLiteral("automated"), automated},
            {QStringLiteral("labels"), QStringList{QStringLiteral("Off"), QStringLiteral("On")}},
            {QStringLiteral("choiceStyle"), QStringLiteral("segments")}};
}

struct Cell {
    Stub stub;
    QQuickView view;
    bool open(const char* control, bool automated) {
        stub.values.insert(QStringLiteral("k"), QVariantMap{{QStringLiteral("text"), QStringLiteral("-6.0 dB")},
                                                            {QStringLiteral("position"), 0.4},
                                                            {QStringLiteral("step"), -1}});
        view.setInitialProperties({{QStringLiteral("modelData"), param(control, automated)},
                                   {QStringLiteral("inserts"), QVariant::fromValue(static_cast<QObject*>(&stub))},
                                   {QStringLiteral("cellWidth"), 120}});
        view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/InsertParamCell.qml")));
        for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
        if (view.status() != QQuickView::Ready) return false;
        view.show();
        return QTest::qWaitForWindowExposed(&view) && QTest::qWaitForWindowActive(&view);
    }
};

int typing() {
    Cell c;
    CHECK(c.open("knob", false));
    QQuickItem* root = c.view.rootObject();
    QQuickItem* area = named(root, QStringLiteral("readoutArea_k"));
    QQuickItem* input = named(root, QStringLiteral("readoutInput_k"));
    CHECK(area != nullptr && input != nullptr && !input->isVisible());
    QTest::mouseDClick(&c.view, Qt::LeftButton, {}, centre(area));
    CHECK(input->isVisible() && input->property("text").toString() == QStringLiteral("-6.0 dB"));
    // A refusal leaves the field open, marked.
    c.stub.accept = false;
    QTest::keyClick(&c.view, Qt::Key_Return);
    CHECK(c.stub.typed == QStringLiteral("-6.0 dB") && input->isVisible() && input->property("badInput").toBool());
    c.stub.accept = true;
    for (char ch : {'3', ' ', 'd', 'B'}) QTest::keyClick(&c.view, ch);
    QTest::keyClick(&c.view, Qt::Key_Return);
    CHECK(c.stub.typed.endsWith(QStringLiteral("3 dB")) && !input->isVisible());
    // Escape sends nothing.
    c.stub.typed.clear();
    QTest::mouseDClick(&c.view, Qt::LeftButton, {}, centre(area));
    CHECK(input->isVisible());
    QTest::keyClick(&c.view, Qt::Key_Escape);
    CHECK(!input->isVisible() && c.stub.typed.isEmpty());
    return 0;
}

int markers() {
    for (const char* kind : {"knob", "fader", "toggle", "choices"}) {
        for (bool automated : {false, true}) {
            Cell c;
            CHECK(c.open(kind, automated));
            QQuickItem* root = c.view.rootObject();
            // The knob draws its own marker, the others the cell's.
            QQuickItem* m = named(root, kind[0] == 'k' ? QStringLiteral("knobLaneMarker") : QStringLiteral("laneMarker_k"));
            CHECK(m != nullptr && m->isVisible() == automated);
        }
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (control("Knob.qml", 200.0) != 0) return 1;
    if (control("Fader.qml", 72.0) != 0) return 1;
    if (typing() != 0) return 1;
    if (markers() != 0) return 1;
    std::puts("PASS ui_insert_controls");
    return 0;
}

#include "test_insert_controls.moc"
