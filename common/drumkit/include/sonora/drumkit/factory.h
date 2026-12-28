// SPDX-License-Identifier: GPL-3.0-or-later
//
// The factory kick and snare of AS Drum Trigger, synthesised by this code.
// No recorded or copied audio and nothing fitted to a recording: damped
// sines, filtered pseudo-random noise and a soft saturation, aimed only at
// general published spectral knowledge of the two drums (factory/kick.cpp,
// factory/snare.cpp).
//
// Nothing is committed or installed as audio: the kit is rendered in memory,
// and written beside the user's kits at first use because a plugin's file
// slot needs a file (ADR-0029).
//
// Control threads only: it allocates and touches the disk.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/drumkit/kit.h"
#include "sonora/drumkit/kit_library.h"

namespace sonora::drumkit {

inline constexpr const char* kFactoryKitName = "AS Factory Kit";
// Bump with any change of the sound: a kit written by an older build is then
// written again.
inline constexpr const char* kFactoryKitNote = "Synthesised by Sonora (factory kit 1).";
constexpr std::uint32_t kFactoryLayers = 3;
constexpr std::uint32_t kFactoryRoundRobins = 3;

// Kick and snare, each kFactoryLayers by kFactoryRoundRobins. The same call
// of the same build gives the same samples.
DrumKit make_factory_kit();

// Sets folders.factory ("<user>-factory") when it is empty, and writes the
// kit there unless this version of it is already there. `path` is what the
// file slot is given. Refused when no user folder is known.
bool ensure_factory_kit(KitFolders& folders, std::string& path, std::string& error);

}  // namespace sonora::drumkit
