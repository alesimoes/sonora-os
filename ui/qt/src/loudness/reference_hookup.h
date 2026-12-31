// SPDX-License-Identifier: GPL-3.0-or-later
//
// Builds AS Loudness' Reference view (ADR-0419) over the running interface
// and hands it to the loudness monitor model, whose window shows it.
#pragma once

#include <memory>

namespace sonora::ui {

class ControlAdapter;
class LoudnessMonitorModel;
class SessionModel;
class ShellModel;

// Owns the view's objects; keep it until the windows are gone. Every
// argument outlives it.
class ReferenceView {
public:
    ReferenceView(ControlAdapter& engine, ShellModel& shell, SessionModel& session,
                  LoudnessMonitorModel& monitor);
    ~ReferenceView();

private:
    struct Parts;
    std::unique_ptr<Parts> parts_;
};

}  // namespace sonora::ui
