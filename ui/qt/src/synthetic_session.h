// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session --synthetic-session profiles (plan ui.render_performance, P1):
// the demo's regions and waveforms on N tracks, plus what the demo leaves
// out and a full session has: three automation lanes, two sends and four
// inserts on every track. Built from the model's own operations with
// closed-form numbers, so two runs open the same session, which
// synthetic_digest() states.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/model/model.h"

namespace sonora::ui {

inline constexpr int kSyntheticLanesPerTrack = 3;
inline constexpr int kSyntheticSendsPerTrack = 2;
inline constexpr int kSyntheticInsertsPerTrack = 4;

// Adds the lanes, the sends and the inserts to the session `make_demo_session`
// built. Says on stderr what the model refused; returns false then.
bool add_synthetic_load(model::Snapshot& s);

// FNV-1a over the session file's canonical bytes (model::serialize), in
// hex; empty when the snapshot cannot be serialised.
std::string synthetic_digest(const model::Snapshot& s);

}  // namespace sonora::ui
