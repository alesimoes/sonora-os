// SPDX-License-Identifier: GPL-3.0-or-later
//
// What this build is (ADR-0343): the one source of the version, build id,
// commit date and distribution channel, for the About window, the engine's
// about.get answer and the packages. The values come from
// cmake/SonoraVersion.cmake at every build; they sit behind functions so a
// new commit recompiles version.cpp, not every file that includes this.
//
// Neutral (ADR-0008): standard C++ only.
#pragma once

namespace sonora::version {

inline constexpr const char* kProductName = "Sonora";
inline constexpr const char* kLicenseSpdx = "GPL-3.0-or-later";

// "1.2.3+4.gabc" from the last v* tag, "0.0.1+<AAAAMMDDhhmmss>.g<sha9>"
// (committer time, UTC) before any tag, SONORA_VERSION when the build names
// one, "0.0.0+unknown" without git.
const char* version();
// "AAAAMMDD.<sha9>", "-dirty" with uncommitted changes; the commit's date,
// so two builds of one commit share it. "unknown" without git.
const char* build_id();
// "AAAA-MM-DD", the commit's; "unknown" without git.
const char* commit_date();
// SONORA_CHANNEL at build time: deb, windows, image, dev or tgz. Never
// guessed at run time.
const char* channel();

}  // namespace sonora::version
