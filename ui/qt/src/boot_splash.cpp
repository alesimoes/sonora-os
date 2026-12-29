// SPDX-License-Identifier: GPL-3.0-or-later
#include "boot_splash.h"

#include <QColor>
#include <QEventLoop>
#include <QQuickItem>
#include <QQuickView>
#include <QTimer>
#include <QUrl>
#include <cstdio>
#include <utility>

#include "theme.h"

namespace sonora::ui {

namespace {
// A display that never reports the frame must not hold the launch.
constexpr int kPaintLimitMs = 500;
}  // namespace

BootSplash::BootSplash(bool enabled, bool kiosk, QString product, QString version)
    : enabled_(enabled), kiosk_(kiosk), product_(std::move(product)), version_(std::move(version)) {}

BootSplash::~BootSplash() = default;

bool BootSplash::load() {
    if (view_) return true;
    auto view = std::make_unique<QQuickView>();
    view->setTitle(product_);
    view->setFlags(view->flags() | Qt::SplashScreen | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
    view->setColor(QColor::fromRgba(theme::kWindow));
    view->setResizeMode(QQuickView::SizeRootObjectToView);
    view->setSource(QUrl(QStringLiteral("qrc:/sonora/qml/SplashWindow.qml")));
    if (view->status() == QQuickView::Error) {
        // The interface starts without it.
        for (const auto& e : view->errors()) std::fprintf(stderr, "sonora-ui: %s\n", qPrintable(e.toString()));
        enabled_ = false;
        return false;
    }
    view->rootObject()->setProperty("productName", product_);
    view->rootObject()->setProperty("version", version_);
    // Under --kiosk the compositor's window rule sizes it (ADR-0010 section 2).
    if (!kiosk_) view->resize(560, 280);
    view_ = std::move(view);
    return true;
}

void BootSplash::say(const QString& stage, double progress) {
    if (!enabled_ || !load()) return;
    view_->rootObject()->setProperty("stage", stage);
    view_->rootObject()->setProperty("progress", progress);
    QEventLoop loop;
    QObject::connect(view_.get(), &QQuickWindow::frameSwapped, &loop, &QEventLoop::quit);
    QTimer::singleShot(kPaintLimitMs, &loop, &QEventLoop::quit);
    view_->show();
    view_->update();
    loop.exec(QEventLoop::ExcludeUserInputEvents);
}

void BootSplash::hide() {
    if (view_) view_->hide();
}

}  // namespace sonora::ui
