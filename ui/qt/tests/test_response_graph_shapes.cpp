// SPDX-License-Identifier: GPL-3.0-or-later
//
// The slice D response graphs (ADR-0272): the saturator's harmonics, the
// modulation plugins' LFO shape and the delay's echoes, next to the
// frequency and transfer graphs of slice C.
//   kinds   which curve of a plugin is which graph, from the units the plugin
//           declares them in, and which curve sits beside it (the harmonics
//           beside a transfer curve, the right channel beside a shape)
//   views   each view loads, says "waiting" with no data, and takes the data
//           the plugin publishes: seven harmonic bars, an LFO period with its
//           phase dot, the echoes of both channels
#include <QGuiApplication>
#include <QImage>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <cstdio>
#include <string>
#include <vector>

#include "insert_graphs.h"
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

QString k(const char* s) { return QString::fromLatin1(s); }

api::PluginCurveInfo curve(uint32_t slot, const char* id, const char* x, const char* y, bool log, uint32_t points) {
    api::PluginCurveInfo c;
    c.slot = slot;
    c.id = id;
    c.x_unit = x;
    c.y_unit = y;
    c.x_log = log;
    c.points = points;
    return c;
}

int kinds() {
    GraphKind kind = GraphKind::None;

    // Saturator: a transfer curve with the harmonics beside it.
    api::PluginInfo sat;
    sat.curves = {curve(0, "transfer", "dB", "dB", false, 128), curve(1, "harmonics", "harmonic", "dB", false, 7)};
    const api::PluginCurveInfo* main = graph_curve(sat, kind);
    CHECK(main != nullptr && kind == GraphKind::Transfer && main->id == "transfer");
    const api::PluginCurveInfo* aux = graph_aux_curve(sat, kind, *main);
    CHECK(aux != nullptr && aux->id == "harmonics" && aux->slot == 1);

    // A plugin with a transfer curve and nothing beside it.
    api::PluginInfo comp;
    comp.curves = {curve(0, "transfer", "dB", "dB", false, 128)};
    main = graph_curve(comp, kind);
    CHECK(main != nullptr && kind == GraphKind::Transfer && graph_aux_curve(comp, kind, *main) == nullptr);

    // Modulation: one period of the LFO, the right channel beside it.
    api::PluginInfo mod;
    mod.curves = {curve(0, "shape", "cycle", "mod", false, 128), curve(1, "shape_r", "cycle", "mod", false, 128)};
    main = graph_curve(mod, kind);
    CHECK(main != nullptr && kind == GraphKind::Shape && main->id == "shape");
    aux = graph_aux_curve(mod, kind, *main);
    CHECK(aux != nullptr && aux->id == "shape_r");

    // Delay: the echoes over time, the right channel beside them.
    api::PluginInfo del;
    del.curves = {curve(0, "decay", "s", "dB", false, 128), curve(1, "decay_r", "s", "dB", false, 128)};
    main = graph_curve(del, kind);
    CHECK(main != nullptr && kind == GraphKind::Decay && main->id == "decay");
    aux = graph_aux_curve(del, kind, *main);
    CHECK(aux != nullptr && aux->id == "decay_r");

    // Multiband: a frequency response, as before, and no aux.
    api::PluginInfo mb;
    mb.curves = {curve(0, "response", "Hz", "dB", true, 128)};
    main = graph_curve(mb, kind);
    CHECK(main != nullptr && kind == GraphKind::Frequency && graph_aux_curve(mb, kind, *main) == nullptr);

    // Nothing the views know.
    api::PluginInfo odd;
    odd.curves = {curve(0, "x", "ms", "V", false, 64)};
    CHECK(graph_curve(odd, kind) == nullptr && kind == GraphKind::None);
    std::printf("  kinds: ok\n");
    return 0;
}

QQuickItem* load(QQuickView& view, const char* file) {
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/") + QString::fromLatin1(file)));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    if (view.status() != QQuickView::Ready) return nullptr;
    view.resize(220, 200);
    view.show();
    if (!QTest::qWaitForWindowExposed(&view)) return nullptr;
    return view.rootObject();
}

// The picture drawn; with SONORA_GRAPH_SHOTS=<dir> it is also saved there, for
// the author to look at (screenshots are generated, never committed).
bool shot(QQuickView& view, const char* name) {
    const QImage img = view.grabWindow();
    if (img.isNull() || img.width() <= 0) return false;
    const QByteArray dir = qgetenv("SONORA_GRAPH_SHOTS");
    if (!dir.isEmpty()) img.save(QString::fromLocal8Bit(dir) + QStringLiteral("/") + QString::fromLatin1(name) + QStringLiteral(".png"));
    return true;
}

QVariantList values(int n, double v) {
    QVariantList l;
    for (int i = 0; i < n; ++i) l << v;
    return l;
}

int views() {
    {
        QQuickView view;
        QQuickItem* h = load(view, "HarmonicsView.qml");
        CHECK(h != nullptr);
        CHECK(h->property("levels").toList().isEmpty());
        QVariantList bars;
        for (double db : {-30.0, -45.0, -38.0, -60.0, -52.0, -70.0, -66.0}) bars << db;
        h->setProperty("levels", bars);
        QCoreApplication::processEvents();
        CHECK(h->property("levels").toList().size() == 7);
        CHECK(shot(view, "harmonics"));
    }
    {
        QQuickView view;
        QQuickItem* s = load(view, "ShapeView.qml");
        CHECK(s != nullptr);
        CHECK(!s->property("hasPhase").toBool() && s->property("curve").toList().isEmpty());
        QVariantList period;
        for (int i = 0; i < 128; ++i) period << (i < 64 ? 0.5 : -0.5);
        s->setProperty("curve", period);
        s->setProperty("curveRight", period);
        s->setProperty("hasPhase", true);
        s->setProperty("phase", 0.25);
        QCoreApplication::processEvents();
        // The same curve on both channels draws one.
        CHECK(!s->property("differs").toBool());
        QVariantList shifted;
        for (int i = 0; i < 128; ++i) shifted << (i < 32 ? -0.5 : (i < 96 ? 0.5 : -0.5));
        s->setProperty("curveRight", shifted);
        QCoreApplication::processEvents();
        CHECK(s->property("differs").toBool());
        // The value the dot rides on, between the two nearest points.
        QVariant v;
        CHECK(QMetaObject::invokeMethod(s, "valueAt", Q_RETURN_ARG(QVariant, v), Q_ARG(QVariant, period), Q_ARG(QVariant, 0.25)));
        CHECK(std::abs(v.toDouble() - 0.5) < 1e-9);
        CHECK(shot(view, "shape"));
    }
    {
        QQuickView view;
        QQuickItem* d = load(view, "DecayView.qml");
        CHECK(d != nullptr);
        CHECK(d->property("curve").toList().isEmpty());
        QVariantList echoes = values(128, -60.0);
        echoes[0] = -3.0;
        echoes[12] = -9.0;
        echoes[24] = -18.0;
        d->setProperty("curve", echoes);
        d->setProperty("curveRight", values(128, -60.0));
        QCoreApplication::processEvents();
        CHECK(d->property("curve").toList().size() == 128);
        CHECK(shot(view, "decay"));
    }
    std::printf("  views: ok\n");
    return 0;
}

// The panel's component shows one graph at a time, by kind.
QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

int one_at_a_time() {
    QQuickView view;
    QQuickItem* g = load(view, "InsertShapeGraphs.qml");
    CHECK(g != nullptr);
    QQuickItem* h = named(g, k("harmonicsView"));
    QQuickItem* s = named(g, k("shapeView"));
    QQuickItem* d = named(g, k("decayView"));
    CHECK(h != nullptr && s != nullptr && d != nullptr);
    CHECK(!h->isVisible() && !s->isVisible() && !d->isVisible() && g->height() == 0);
    g->setProperty("kind", k("transfer"));
    g->setProperty("auxId", k("harmonics"));
    // No data, no graph: the frame takes no room until the plugin publishes.
    QCoreApplication::processEvents();
    CHECK(h->height() == 0 && g->height() == 0);
    g->setProperty("auxCurve", values(7, -30.0));
    QCoreApplication::processEvents();
    CHECK(h->isVisible());
    CHECK(!s->isVisible() && !d->isVisible());
    std::fprintf(stderr, "harmonics frame height %f, graphs %f, view %f\n", named(g, k("harmonicsFrame"))->height(), g->height(), h->height());
    CHECK(g->height() > 120);
    // A transfer curve with no harmonics beside it (a compressor) shows none.
    g->setProperty("auxId", k(""));
    QCoreApplication::processEvents();
    CHECK(!h->isVisible() && g->height() == 0);
    g->setProperty("kind", k("shape"));
    QVariantMap data;
    data.insert(k("live"), true);
    QVariantMap other;
    other.insert(k("phase"), 0.75);
    data.insert(k("other"), other);
    g->setProperty("graph", data);
    g->setProperty("curve", values(128, 0.0));
    QCoreApplication::processEvents();
    CHECK(s->isVisible() && !h->isVisible() && !d->isVisible());
    CHECK(s->property("hasPhase").toBool() && std::abs(s->property("phase").toDouble() - 0.75) < 1e-9);
    // No phase published: no dot, never one parked at zero.
    g->setProperty("graph", QVariantMap());
    QCoreApplication::processEvents();
    CHECK(!s->property("hasPhase").toBool());
    g->setProperty("kind", k("decay"));
    QCoreApplication::processEvents();
    CHECK(d->isVisible() && !s->isVisible());
    std::printf("  one at a time: ok\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (kinds() != 0) return 1;
    if (views() != 0) return 1;
    if (one_at_a_time() != 0) return 1;
    std::printf("ui response graph shapes: all checks passed\n");
    return 0;
}
