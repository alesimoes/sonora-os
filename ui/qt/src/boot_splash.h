// SPDX-License-Identifier: GPL-3.0-or-later
//
// The window up from process start until the main one has drawn
// (qml/SplashWindow.qml). The calls around it block the GUI thread, so each
// say() returns only once its line is on screen. It never takes the focus.
#pragma once

#include <QObject>
#include <QSize>
#include <QString>
#include <functional>
#include <memory>

class QQuickView;

namespace sonora::ui {

// The artwork's window: 960x573, smaller on a screen that cannot hold it.
QSize splash_window_size(const QSize& available);

class BootSplash {
public:
    // Disabled for pictures and measurements: every call then does nothing.
    BootSplash(bool enabled, bool kiosk, QString product, QString version);
    ~BootSplash();

    // `progress` is out of 1 (loading_progress.h has the stages after these).
    void say(const QString& stage, double progress);
    void hide();
    // As say(), without waiting for the paint: the event loop is running.
    void report(const QString& stage, double progress);
    // Runs `skip` when the splash is clicked.
    void on_click(QObject* context, std::function<void()> skip);

private:
    bool load();

    bool enabled_;
    bool kiosk_;
    QString product_;
    QString version_;
    std::unique_ptr<QQuickView> view_;
};

}  // namespace sonora::ui
