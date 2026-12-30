// SPDX-License-Identifier: GPL-3.0-or-later
//
// The dropout log as sonora-engine runs it: where its counts come from and
// where its lines go.
#pragma once

#include <memory>
#include <string>

#include "sonora/dropout_log.h"

namespace sonora {

class Session;
namespace backend {
class AudioBackend;
}

// Appends `line` to `path`, creating its folder; a full one is moved to
// `path`.1 first. Nothing to do for an empty path.
void append_dropout_line(const std::string& path, const std::string& line);

// Started. Lines go to stderr and, since the desktop launcher discards a
// clean run's stderr, to dropouts.log in the user's cache folder. The
// arguments outlive the logger.
std::unique_ptr<DropoutLogger> start_dropout_log(BlockStampTap& tap, Session& session,
                                                 const backend::AudioBackend& audio,
                                                 const SessionActivity& activity,
                                                 uint32_t sample_rate);

}  // namespace sonora
