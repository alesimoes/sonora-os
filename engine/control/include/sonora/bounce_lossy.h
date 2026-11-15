// SPDX-License-Identifier: GPL-3.0-or-later
//
// The compressed files of Bounce Mix (ADR-0182, amended 2026-11-14): Ogg Opus
// and Ogg Vorbis, encoded from the bounce's float render by the lossy seam in
// common/audiofile. Worker and control threads only: an encoder allocates
// and may take seconds, so nothing here is reachable from Session::process().
#pragma once

#include <cstdint>
#include <string>

#include "sonora/api/bounce.h"
#include "sonora/audio_export.h"

namespace sonora {

// Whether this build can write `file`: always for the lossless files; for
// opus and ogg, whether the codec's library was found when it was built.
bool bounce_file_available(api::BounceFile file);

// Empty when `opts` can be written by this build, else why not, naming the
// codec and the library it lacks (ADR-0182 §3: refused, never replaced).
std::string bounce_lossy_problem(const api::BounceOptions& opts);

// The kept file's extension, with its dot: ".opus", ".ogg", or the lossless
// container's.
std::string bounce_file_extension(const api::BounceOptions& opts, const ExportSpec& spec);

// The rate of the file written from a render at `render_rate`.
uint32_t bounce_file_rate(const api::BounceOptions& opts, const ExportSpec& spec,
                          uint32_t render_rate);

// The float render at `src` converted to `dst`: export_audio() for the
// lossless files, export_lossy() for opus and ogg.
bool bounce_convert(const std::string& src, const std::string& dst,
                    const api::BounceOptions& opts, const ExportSpec& spec,
                    const ExportMeta& meta, double gain_db, std::string& error);

}  // namespace sonora
