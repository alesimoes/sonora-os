// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the splash and the loading card say while a session is coming up
// (loading_model.h): the stage, the bar's position and the line of text, all
// from state the interface already has. Nothing here runs on a clock: the bar
// moves when a stage ends or a chain of inserts answers, and the counts of
// frames only decide when a stage is believed.
//
// Plug-in progress is read from the state block's insert flags. One host runs
// a whole strip's chain (ADR-0012), so the count moves a chain at a time, and
// the name given is the first insert still waited for.
//
// No Qt, so it is tested without a display.
#pragma once

#include <string>

#include "engine_adapter.h"
#include "sonora/model/model.h"

namespace sonora::ui {

struct PluginLoad {
    int total = 0;   // the document's active inserts
    int done = 0;    // of those: running, faulted or missing
    std::string waiting;   // the first one still coming up
};

PluginLoad count_plugin_load(const model::EditState& edit, const EngineFrame& frame);

struct LoadFacts {
    bool synced = false;         // the engine's document has arrived
    bool deciding = false;       // a session asked for at launch is not yet sent
    bool scanning = false;       // the engine's catalog is still empty (generation 0)
    bool rate_pending = false;   // the engine is restarting at the session's rate
    bool opening = false;        // a Load the engine has not accepted
    PluginLoad plugins;
};

class LoadingProgress {
public:
    // Startup is up from the first moment; an open from inside the
    // application only once it has taken several frames.
    enum class Reason { Startup, Open };
    enum class Stage { Session, Scan, Rate, Read, Plugins };

    // The flags of a session just replaced may still be in the first frame.
    static constexpr int kSettledFrames = 2;
    static constexpr int kOpenShownAfterFrames = 4;
    // A heartbeat that stands still while the engine builds a session is not
    // a dead engine; this many frames in a row is.
    static constexpr int kDeadFrames = 45;

    // A second begin() while one is up keeps the first's reason and bar.
    void begin(Reason reason);
    void dismiss() { active_ = false; }

    // One published frame of engine state.
    void step(const LoadFacts& facts, bool alive);

    bool active() const { return active_; }
    bool shown() const;
    Stage stage() const { return stage_; }
    double fraction() const { return fraction_; }
    const std::string& text() const { return text_; }

private:
    void describe(const LoadFacts& facts);

    bool active_ = false;
    Reason reason_ = Reason::Startup;
    Stage stage_ = Stage::Session;
    double fraction_ = 0.0;
    std::string text_;
    int frames_ = 0;
    int settled_ = 0;
    int dead_ = 0;
};

}  // namespace sonora::ui
