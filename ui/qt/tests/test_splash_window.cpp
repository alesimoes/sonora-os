// SPDX-License-Identifier: GPL-3.0-or-later
//
// The launch window shows the artwork at 960x573 (smaller on a small screen),
// with the step, the version and the brand-green bar in the artwork's pixels,
// and no name of its own.
#include <cmath>
#include <cstdio>

#include <QEventLoop>
#include <QGuiApplication>
#include <QImage>
#include <QQuickItem>
#include <QQuickView>
#include <QTimer>

#include "boot_splash.h"
#include "register_types.h"
#include "theme.h"

using namespace sonora::ui;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

void the_size() {
    CHECK(splash_window_size(QSize(1920, 1080)) == QSize(960, 573));
    CHECK(splash_window_size(QSize(960, 573)) == QSize(960, 573));
    const QSize small = splash_window_size(QSize(800, 600));
    CHECK(small.width() == 800 && small.height() <= 600);
    CHECK(std::abs(small.height() - 800 * 573 / 960) <= 1);
}

void the_window() {
    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/SplashWindow.qml")));
    CHECK(view.status() == QQuickView::Ready);
    QQuickItem* page = view.rootObject();
    if (page == nullptr) return;
    page->setProperty("stage", QStringLiteral("Building the window"));
    page->setProperty("version", QStringLiteral("9.9.9"));
    page->setProperty("progress", 0.5);
    view.resize(960, 573);
    view.show();
    QEventLoop loop;
    QTimer::singleShot(0, &loop, &QEventLoop::quit);
    loop.exec();
    const QImage shot = view.grabWindow();

    const auto* image = page->findChild<QQuickItem*>(QStringLiteral("splashImage"));
    CHECK(image != nullptr && image->property("status").toInt() == 1);   // Image.Ready
    const auto* art = page->findChild<QQuickItem*>(QStringLiteral("splashArt"));
    CHECK(art != nullptr && std::abs(art->scale() - 960.0 / 1440.0) < 1e-9);
    const auto* stage = page->findChild<QQuickItem*>(QStringLiteral("splashStage"));
    CHECK(stage != nullptr && stage->x() == 68 && stage->property("text").toString() == "Building the window");
    const auto* version = page->findChild<QQuickItem*>(QStringLiteral("splashVersion"));
    CHECK(version != nullptr && std::abs(version->x() + version->width() - 1372) < 0.5);
    CHECK(version != nullptr && version->property("text").toString() == "Version 9.9.9");
    const auto* fill = page->findChild<QQuickItem*>(QStringLiteral("splashFill"));
    CHECK(fill != nullptr && fill->width() == 652);
    CHECK(fill != nullptr && fill->property("color").value<QColor>() == QColor::fromRgba(theme::kBrand));
    // Kept beside the test for a look by eye.
    shot.save(QStringLiteral("splash_window.png"));

    // A full-screen kiosk window keeps the art at 960 wide, in the middle.
    // Set on the page itself: a window resize arrives whenever the platform says.
    page->setSize(QSizeF(1920, 1080));
    CHECK(art != nullptr && std::abs(art->scale() - 960.0 / 1440.0) < 1e-9 && art->x() == 480);
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    the_size();
    the_window();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
