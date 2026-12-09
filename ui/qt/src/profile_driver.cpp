// SPDX-License-Identifier: GPL-3.0-or-later
#include "profile_driver.h"

#include <QMouseEvent>
#include <QTimer>
#include <QWheelEvent>
#include <cmath>
#include <functional>

namespace sonora::ui {

namespace {

constexpr int kStepMs = 16;
// Where on the window the pointer scenarios act: over the track lanes of
// the Edit window at its default layout. Not asserted; the scenario's own
// event counts (--measure's scene-item rows) show whether it landed.
constexpr double kLaneX = 0.6, kLaneY = 0.35;

QPointF lane_point(const QQuickView& v, double dx = 0) {
    return {v.width() * kLaneX + dx, v.height() * kLaneY};
}

void send_wheel(QQuickView& view, int sign) {
    const QPointF p = lane_point(view);
    QWheelEvent e(p, view.mapToGlobal(p.toPoint()), QPoint(), QPoint(120 * sign, 120 * sign), Qt::NoButton,
                  Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&view, &e);
}

void send_mouse(QQuickView& view, QEvent::Type type, double dx, bool down) {
    const QPointF p = lane_point(view, dx);
    const Qt::MouseButtons buttons = down ? Qt::LeftButton : Qt::NoButton;
    QMouseEvent e(type, p, view.mapToGlobal(p.toPoint()), Qt::LeftButton, buttons, Qt::NoModifier);
    QCoreApplication::sendEvent(&view, &e);
}

using Step = std::function<void(int)>;

// Each scenario is the input of its n-th 16 ms step.
Step zoom_steps(ShellModel& model) {
    return [&model](int n) {
        // Three steps in, three out: the view returns to where it began.
        const bool in = (n / 3) % 2 == 0;
        model.invoke(QString::fromLatin1(in ? "zoom.in" : "zoom.out"), -1);
    };
}

Step scroll_steps(QQuickView& view) {
    return [&view](int n) { send_wheel(view, (n / 30) % 2 == 0 ? 1 : -1); };
}

Step drag_steps(QQuickView& view) {
    return [&view](int n) {
        if (n == 0) send_mouse(view, QEvent::MouseButtonPress, 0, true);
        const double dx = 120.0 * std::sin(n * 0.05);
        send_mouse(view, QEvent::MouseMove, dx, true);
    };
}

Step steps_for(const QString& scenario, QQuickView& view, ShellModel& model) {
    if (scenario == QStringLiteral("zoom")) return zoom_steps(model);
    if (scenario == QStringLiteral("scroll")) return scroll_steps(view);
    if (scenario == QStringLiteral("drag")) return drag_steps(view);
    return {};
}

}  // namespace

bool is_profile_scenario(const QString& name) {
    static const char* const kNames[] = {"idle", "play-edit", "play-mix", "drag", "scroll", "zoom"};
    for (const char* n : kNames) {
        if (name == QLatin1String(n)) return true;
    }
    return false;
}

void start_profile(QGuiApplication& app, const QString& scenario, QQuickView& view, ShellModel& model) {
    if (scenario.startsWith(QStringLiteral("play-"))) model.invoke(QStringLiteral("transport.play"), -1);
    Step step = steps_for(scenario, view, model);
    if (!step) return;  // idle, and play-*: no input beyond the transport
    auto* timer = new QTimer(&app);
    timer->setInterval(kStepMs);
    QObject::connect(timer, &QTimer::timeout, timer, [step = std::move(step), n = 0]() mutable {
        step(n++);
    });
    timer->start();
}

}  // namespace sonora::ui
