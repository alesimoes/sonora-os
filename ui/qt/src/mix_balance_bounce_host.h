// SPDX-License-Identifier: GPL-3.0-or-later
//
// Mix Balance's pre-fader renders wired to the engine (ADR-0315, amendment
// 2026-12-08): the window's RenderFactory makes a BounceTrackRenderer
// (ui/mix_balance) whose mix.bounce requests go out through the
// ControlAdapter, whose replies come back through the shell's reply hook, and
// whose Bounce events are claimed before the Bounce window sees them. One
// renderer is live at a time; the host holds it weakly, so a renderer the
// window has dropped is never called. Interface thread only.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>

#include "sonora/ui_mix_balance/mix_balance_bounce.h"

namespace sonora::ui {

class ControlAdapter;
class ShellModel;

class MixBalanceBounceHost {
public:
    MixBalanceBounceHost(ControlAdapter& engine, ShellModel& shell, std::function<std::string()> session_folder);
    ~MixBalanceBounceHost();
    MixBalanceBounceHost(const MixBalanceBounceHost&) = delete;
    MixBalanceBounceHost& operator=(const MixBalanceBounceHost&) = delete;

    // The window's RenderFactory: null, `why` set, when this engine cannot
    // render a track before its fader.
    std::unique_ptr<ui_mix_balance::TrackRenderer> make(std::string& why);
    // A renderer of whole buses (source=output:<id>, float WAV) on the same
    // replies and events, for Guitar Rebuild (ADR-0379 §6); null, `why` set,
    // when this engine cannot bounce one output.
    std::unique_ptr<ui_mix_balance::TrackRenderer> make_bus(std::string& why);
    // A renderer of the main mix as it enters an insert of the Master
    // (before=<insert>, float WAV), for AS Mastering's Master button
    // (ADR-0389 section 10); null, `why` set, when this engine cannot.
    std::unique_ptr<ui_mix_balance::TrackRenderer> make_before(std::string& why);

private:
    ui_mix_balance::BounceLink link();
    std::unique_ptr<ui_mix_balance::TrackRenderer> own(ui_mix_balance::BounceLink l);
    // One renderer hears the engine at a time: a second while one renders is refused.
    bool rendering(std::string& why) const;

    ControlAdapter& engine_;
    ShellModel& shell_;
    std::function<std::string()> session_folder_;
    std::weak_ptr<ui_mix_balance::BounceTrackRenderer> active_;
    std::set<std::uint64_t> sent_;  // seqs of this host's mix.bounce requests
};

}  // namespace sonora::ui
