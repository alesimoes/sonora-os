// SPDX-License-Identifier: GPL-3.0-or-later
//
// One launch screen: the main window stays hidden behind the splash until the
// session is up, and the loading model's progress is reported on the splash
// meanwhile. A question only the operator can answer shows the window early.
#pragma once

#include <QObject>
#include <QString>
#include <functional>

#include "loading_model.h"

namespace sonora::ui {

class StartupReveal : public QObject {
    Q_OBJECT

public:
    struct Hooks {
        std::function<void(const QString&, double)> report;
        std::function<bool()> needs_operator;
        std::function<void()> reveal;   // called once
    };

    StartupReveal(LoadingModel& loading, Hooks hooks, QObject* parent = nullptr);

public slots:
    void check();
    // The operator clicked the splash.
    void skip();

private:
    LoadingModel& loading_;
    Hooks hooks_;
    bool revealed_ = false;
};

}  // namespace sonora::ui
