// SPDX-License-Identifier: GPL-3.0-or-later
//
// The codec figure of AS Mastering's report (ADR-0389 section 12): the master
// through our own MP3 encoder and decoder, and the true peak that comes out.
// An encoder throws detail away, so its peaks land over a ceiling the WAV
// keeps. Offline, in the command only: it writes scratch files.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/analyze/master_search.h"

namespace sonora::analyze::app {

constexpr std::uint32_t kCheckBitrate = 320000;  // what the Bounce window offers as best

// False with `error`: no MP3 encoder in this build, a rate it cannot take, or
// no room for the scratch files. The mastering does not depend on it.
bool mp3_true_peak(const StereoBuffer& master, double& dbtp, std::string& error);

}  // namespace sonora::analyze::app
