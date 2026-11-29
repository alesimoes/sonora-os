// SPDX-License-Identifier: GPL-3.0-or-later
//
// FinisherTipsPanel.qml against the controller:
//   1. with no controller, or no Finisher publishing, nothing is shown;
//   2. folded it is a pill that counts the tips; a click opens the list;
//   3. each row shows the strip, the suggestion and the dB it proposes, and
//      its Show button asks the window for that strip and slot;
//   4. the texts follow the controller's language;
//   5. the panel is drawn (SONORA_UI_SHOT_DIR set: saved there as
//      finisher-tips-panel.png; a generated picture is never committed).
#include <QGuiApplication>
#include <QImage>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTest>
#include <QtGui/qtestsupport_gui.h>
#include <QtTest/qtestmouse.h>
#include <cstdio>

#include "finisher_tips_controller.h"
#include "finisher_tips_rig.h"
#include "register_types.h"

using namespace sonora;
using namespace sonora::ui;
using tips_rig::Frame;
using tips_rig::Rig;

namespace {

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

constexpr uint64_t kSecond = 1'000'000'000ull;

QQuickItem* find(QQuickItem* it, const QString& name) {
    if (it == nullptr) return nullptr;
    if (it->objectName() == name) return it;
    for (QQuickItem* c : it->childItems())
        if (QQuickItem* hit = find(c, name)) return hit;
    return nullptr;
}

// Lets the scene catch up with a property change, for at most two seconds.
template <typename Cond>
bool settles(Cond&& cond) {
    for (int i = 0; i < 200 && !cond(); ++i) QTest::qWait(10);
    return cond();
}

void click(QQuickWindow& w, QQuickItem* item) {
    const QPointF centre = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
    QTest::mouseClick(&w, Qt::LeftButton, Qt::NoModifier, centre.toPoint());
}

int run() {
    Rig r;
    const model::Id master = r.add(r.master_strip(), r.master_plugin);
    const model::Id bass = r.add(1, r.track_plugin, 2);
    const model::Id guitar = r.add(0, r.track_plugin);
    CHECK(master != 0 && bass != 0 && guitar != 0);
    std::string why;
    CHECK(r.inserts.param_begin(bass, why) && r.inserts.param_set(bass, "profile", 3.0f, why) && r.inserts.param_end(why));
    CHECK(r.inserts.param_begin(guitar, why) && r.inserts.param_set(guitar, "profile", 1.0f, why) &&
          r.inserts.param_end(why));
    FinisherTipsController c(r.inserts);
    c.setLanguage(QStringLiteral("pt"));

    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/FinisherTipsPanel.qml")));
    QQuickWindow window;
    window.resize(480, 420);
    window.setColor(QColor(0x1e, 0x1f, 0x22));
    QObject* made = comp.create();
    if (made == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    auto* panel = qobject_cast<QQuickItem*>(made);
    CHECK(panel != nullptr);
    panel->setParentItem(window.contentItem());
    panel->setPosition(QPointF(20, 20));
    window.show();
    CHECK(QTest::qWaitForWindowExposed(&window));

    // 1. Not wired, then wired with nothing publishing: nothing to see.
    CHECK(!panel->isVisible());
    panel->setProperty("tips", QVariant::fromValue(static_cast<QObject*>(&c)));
    uint64_t now = 30 * kSecond;
    c.refresh(now);
    CHECK(!panel->isVisible());

    // The mix: too much low end, which the bass track explains; narrow;
    // leaning left. The guitar: muffled.
    Frame mix;
    mix.excess[1] = mix.excess[2] = 2.7f;
    mix.width = -22.0f;
    mix.balance = 1.8f;
    Frame bass_frame;
    bass_frame.excess[1] = bass_frame.excess[2] = 3.0f;
    Frame guitar_frame;
    for (std::size_t b = 16; b <= 21; ++b) guitar_frame.excess[b] = -2.7f;
    now += kSecond;
    r.inserts.set_telemetry(tips_rig::telemetry(master, mix), now);
    r.inserts.set_telemetry(tips_rig::telemetry(bass, bass_frame), now);
    r.inserts.set_telemetry(tips_rig::telemetry(guitar, guitar_frame), now);
    CHECK(c.refresh(now) && c.count() >= 3);

    // 2. Folded: the pill, with the count; a click opens the list.
    QQuickItem* pill = find(panel, "finisherTipsPill");
    QQuickItem* list = find(panel, "finisherTipsList");
    CHECK(panel->isVisible() && pill != nullptr && list != nullptr && pill->isVisible() && !list->isVisible());
    click(window, pill);
    CHECK(c.expanded());
    CHECK(settles([&] { return list->isVisible(); }));
    CHECK(!pill->isVisible());
    // The rows are placed by the Column on its next polish, not when the list
    // turns visible: wait until the last row sits below the first.
    CHECK(settles([&] {
        QQuickItem* first_row = find(panel, QStringLiteral("finisherTip_0"));
        QQuickItem* last_row = find(panel, QStringLiteral("finisherTip_%1").arg(c.count() - 1));
        return first_row != nullptr && last_row != nullptr && last_row->y() > first_row->y();
    }));

    // 3. The rows, most pressing first, as the controller has them.
    for (int i = 0; i < c.count(); ++i) {
        const QVariantMap tip = c.tips().at(i).toMap();
        QQuickItem* text = find(panel, QStringLiteral("finisherTipText_%1").arg(i));
        QQuickItem* target = find(panel, QStringLiteral("finisherTipTarget_%1").arg(i));
        QQuickItem* amount = find(panel, QStringLiteral("finisherTipAmount_%1").arg(i));
        CHECK(text != nullptr && target != nullptr && amount != nullptr);
        CHECK(text->property("text").toString() == tip.value("text").toString());
        CHECK(target->property("text").toString() == tip.value("target").toString());
        CHECK(amount->isVisible() == tip.value("hasAmount").toBool());
        std::printf("  %-10s %-8s %s\n", qPrintable(target->property("text").toString()),
                    amount->isVisible() ? qPrintable(amount->property("text").toString()) : "", qPrintable(text->property("text").toString()));
    }
    const QVariantMap first = c.tips().at(0).toMap();
    CHECK(first.value("rule").toString() == "low_excess");
    CHECK(first.value("target").toString() == QString::fromStdString(r.inserts.strip_name(1)));
    CHECK(find(panel, "finisherTipAmount_0")->property("text").toString() == "~2 dB");

    // Show on the first row: the bass track's strip and slot, a track.
    QSignalSpy shown(panel, SIGNAL(showStrip(int, int, bool)));
    QQuickItem* show = find(panel, "finisherTipShow_0");
    CHECK(show != nullptr && show->isVisible() && show->property("text").toString() == "Mostrar");
    click(window, show);
    CHECK(shown.count() == 1);
    CHECK(shown.at(0).at(0).toInt() == 1 && shown.at(0).at(1).toInt() == 2 && shown.at(0).at(2).toBool());

    // 5. The picture.
    const QImage shot = window.grabWindow();
    CHECK(!shot.isNull() && shot.width() >= 480);
    const QByteArray dir = qgetenv("SONORA_UI_SHOT_DIR");
    if (!dir.isEmpty()) {
        const QString path = QString::fromLocal8Bit(dir) + QStringLiteral("/finisher-tips-panel.png");
        CHECK(shot.save(path));
        std::printf("screenshot: %s (%dx%d)\n", qPrintable(path), shot.width(), shot.height());
    }

    // 4. English, and folding back.
    c.setLanguage(QStringLiteral("en"));
    now += kSecond;
    r.inserts.set_telemetry(tips_rig::telemetry(master, mix, 2), now);
    r.inserts.set_telemetry(tips_rig::telemetry(bass, bass_frame, 2), now);
    r.inserts.set_telemetry(tips_rig::telemetry(guitar, guitar_frame, 2), now);
    CHECK(c.refresh(now));
    CHECK(settles([&] {
        QQuickItem* b = find(panel, "finisherTipShow_0");
        return b != nullptr && b->property("text").toString() == "Show";
    }));
    CHECK(find(panel, "finisherTipText_0")->property("text").toString().contains("dominates"));
    // The English rows wrap differently, so the panel is placed again on the next
    // polish: click the fold button where it settles, not where it was.
    QPointF last(-1, -1);
    int still = 0;
    CHECK(settles([&] {
        QQuickItem* f = find(panel, "finisherTipsFold");
        const QPointF p = f != nullptr ? f->mapToScene(QPointF()) : QPointF(-2, -2);
        still = (p == last) ? still + 1 : 0;
        last = p;
        return still >= 3;
    }));
    click(window, find(panel, "finisherTipsFold"));
    CHECK(!c.expanded());
    delete made;
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    const int r = run();
    if (r == 0) std::printf("test_ui_finisher_tips_panel: pass\n");
    return r;
}
