// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the measured interval of `sonora-ui --measure --profile NAME` does
// (plan ui.render_performance, P1). The scenarios are the plan's: idle (stopped,
// nothing moving), play-edit and play-mix (transport rolling, the window
// the name says), drag (a pointer drag across the timeline), scroll (wheel
// events) and zoom (zoom.in / zoom.out). Input is synthesised at about
// 60 Hz of wall time, a profiling tool's clock, never a test's.
#pragma once

#include <QGuiApplication>
#include <QQuickView>
#include <QString>

#include "shell_model.h"

namespace sonora::ui {

bool is_profile_scenario(const QString& name);

// Called when the warm-up ends, as the meter begins; the input runs until
// the application quits.
void start_profile(QGuiApplication& app, const QString& scenario, QQuickView& view, ShellModel& model);

}  // namespace sonora::ui
