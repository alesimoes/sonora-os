// SPDX-License-Identifier: GPL-3.0-or-later
//
// The `.askit` file (ADR-0400 section 3): a RIFF/WAVE, 48 kHz, 32-bit float,
// one or two channels, the samples end to end, plus one `askt` chunk of JSON
// that says where each one is. Any audio editor opens it. One file, because a
// plugin's file slot copies one file into the session (ADR-0029).
//
// The bytes are untrusted: a kit may come with somebody's session. Reading is
// strict. A kit is taken whole or refused with a sentence; nothing is clamped
// or repaired, and no size in the file is allocated before it is checked
// against the bytes that are there.
//
// Control threads only.
#pragma once

#include <cstddef>
#include <string>

#include "sonora/drumkit/kit.h"

namespace sonora::drumkit {

inline constexpr const char* kKitExtension = "askit";
inline constexpr const char* kKitSchema = "sonora.drum_kit/1";
constexpr std::size_t kMaxKitBytes = std::size_t{64} << 20;
constexpr std::size_t kMaxKitJsonBytes = std::size_t{64} << 10;

// The file's bytes, and back. The audio survives bit for bit.
bool encode_kit(const DrumKit& kit, std::string& bytes, std::string& error);
bool decode_kit(const std::string& bytes, DrumKit& kit, std::string& error);

bool read_kit(const std::string& path, DrumKit& kit, std::string& error);
// The description without the audio, for a list of kits.
bool read_kit_info(const std::string& path, KitInfo& info, std::string& error);
// Replaces `path` whole or leaves it as it was: a temporary file beside it,
// then a rename. Creates the folder.
bool write_kit(const std::string& path, const DrumKit& kit, std::string& error);

}  // namespace sonora::drumkit
