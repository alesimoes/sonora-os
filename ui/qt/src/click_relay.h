// SPDX-License-Identifier: GPL-3.0-or-later
//
// A QML signal onto a std::function.
#pragma once

#include <QObject>
#include <functional>
#include <utility>

namespace sonora::ui {

class ClickRelay : public QObject {
    Q_OBJECT

public:
    ClickRelay(std::function<void()> run, QObject* parent) : QObject(parent), run_(std::move(run)) {}

public slots:
    void fire() {
        if (run_) run_();
    }

private:
    std::function<void()> run_;
};

}  // namespace sonora::ui
