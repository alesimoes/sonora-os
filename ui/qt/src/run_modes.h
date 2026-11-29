// SPDX-License-Identifier: GPL-3.0-or-later
//
// The two ways sonora-ui runs for a tool and not for an operator (out of
// main()): --measure, which times frames and ticks for a while and prints a
// report, and --screenshot, which saves the window after a wait and quits.
#pragma once

#include <QGuiApplication>
#include <QQuickView>
#include <memory>

#include "app_options.h"
#include "measure.h"
#include "shell_model.h"

namespace sonora::ui {

// What the timers armed below write to: kept by main() until the loop ends.
struct RunModes {
    std::unique_ptr<FrameMeter> meter;
    TickStats ticks;
};

void arm_run_modes(QGuiApplication& app, const Options& opt, QQuickView& view, ShellModel& model, RunModes& state);

}  // namespace sonora::ui
