// SPDX-License-Identifier: GPL-3.0-or-later
//
// What one held move costs the interface (ui.mix_move_latency, slice A): the
// real Main.qml with the Mix window shown, 8, 32 and 100 tracks, a press on
// strip 0's pan and then its fader, 240 one-pixel moves, release.
//
// Gated on counts, which do not depend on the host's load: allocations per
// move (process-wide operator new) and model requests (zero while held).
// Milliseconds are printed, never asserted. The tracks carry no regions: a
// held move reads none of them, and no sync runs for it to read them.
#include <QGuiApplication>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

#include "mix_hold_rig.h"
#include "register_types.h"

namespace {
std::atomic<unsigned long long> g_allocs{0};
}

void* operator new(std::size_t n) {
    g_allocs.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using namespace sonora;
using namespace sonora::ui;
using sonora::ui::testing::HoldRig;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

constexpr unsigned long long kAllocBudget = 200;
constexpr int kMoves = 240;

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

void mouse(QQuickView& view, QEvent::Type type, QPointF at, Qt::MouseButton button,
           Qt::MouseButtons down) {
    QMouseEvent e(type, at, view.mapToGlobal(at.toPoint()), button, down, Qt::NoModifier);
    QCoreApplication::sendEvent(&view, &e);
}

struct Result {
    unsigned long long worst_allocs = 0;
    double p50_ms = 0;
    int requests_held = 0;
    int requests_release = 0;
};

// One hold on `area`: the pan moves along x, the fader along y.
bool hold(HoldRig& r, QQuickView& view, QQuickItem* area, bool horizontal, Result& out) {
    const QPointF c = area->mapToScene(QPointF(area->width() / 2, area->height() / 2));
    mouse(view, QEvent::MouseButtonPress, c, Qt::LeftButton, Qt::LeftButton);
    const int req = r.requests;
    std::vector<double> ms;
    for (int i = 0; i < kMoves; ++i) {
        const double d = (i % 2 == 0) ? 1.0 : 0.0;
        const QPointF at = horizontal ? c + QPointF(d, 0) : c + QPointF(0, d);
        const auto t0 = std::chrono::steady_clock::now();
        const unsigned long long a0 = g_allocs.load();
        mouse(view, QEvent::MouseMove, at, Qt::NoButton, Qt::LeftButton);
        r.shell.tick();
        const unsigned long long a1 = g_allocs.load();
        ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0)
                         .count());
        out.worst_allocs = std::max(out.worst_allocs, a1 - a0);
    }
    out.requests_held = r.requests - req;
    std::sort(ms.begin(), ms.end());
    out.p50_ms = ms[ms.size() / 2];
    const int before = r.requests;
    mouse(view, QEvent::MouseButtonRelease, c, Qt::LeftButton, Qt::NoButton);
    r.settle();
    out.requests_release = r.requests - before;
    return true;
}

int run(int tracks, bool& failed) {
    HoldRig r(tracks);
    CHECK(r.connect());
    QQuickView view;
    view.setResizeMode(QQuickView::SizeViewToRootObject);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&r.shell)},
                               {QStringLiteral("session"), QVariant::fromValue(&r.session)},
                               {QStringLiteral("inserts"), QVariant::fromValue(&r.inserts)},
                               {QStringLiteral("sends"), QVariant::fromValue(&r.sends)},
                               {QStringLiteral("mixer"), QVariant::fromValue(&r.mixer)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    CHECK(view.status() == QQuickView::Ready);
    r.session.setWindow(QStringLiteral("mix"));
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    r.settle();
    QTest::qWait(50);
    view.rootObject()->setSize(QSizeF(1920, 1080));
    QTest::qWait(50);
    QQuickItem* pan = named(view.rootObject(), QStringLiteral("panArea0"));
    QQuickItem* fader = named(view.rootObject(), QStringLiteral("fader0"));
    CHECK(pan != nullptr && fader != nullptr);

    for (const bool is_pan : {true, false}) {
        Result res;
        CHECK(hold(r, view, is_pan ? pan : fader, is_pan, res));
        std::printf("%3d tracks %-5s: worst %llu allocs/move, p50 %.3f ms, requests held %d, "
                    "at release %d\n",
                    tracks, is_pan ? "pan" : "fader", res.worst_allocs, res.p50_ms,
                    res.requests_held, res.requests_release);
        // Every size is measured before the verdict, so one run shows them all.
        if (res.requests_held != 0 || res.worst_allocs > kAllocBudget || res.requests_release > 1) {
            std::fprintf(stderr, "FAIL %d tracks %s: over budget (%llu allocs, %d held requests)\n",
                         tracks, is_pan ? "pan" : "fader", kAllocBudget, res.requests_held);
            failed = true;
        }
    }
    return failed ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    bool failed = false;
    for (const int n : {8, 32, 100}) {
        if (run(n, failed) != 0 && !failed) return 1;
    }
    if (failed) return 1;
    std::printf("ui mix move: all checks passed\n");
    return 0;
}
