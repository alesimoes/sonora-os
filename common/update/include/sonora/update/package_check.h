// SPDX-License-Identifier: GPL-3.0-or-later
//
// A downloaded package against its manifest entry (ADR-0344 section 3):
// size first, then SHA-256, and the file removed on any mismatch so nothing
// unverified is left to run. The installer (PR 4) checks again itself.
//
// Neutral (ADR-0008): standard C++ file streams. Never on the audio thread.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "sonora/update/fetch.h"
#include "sonora/update/manifest.h"
#include "sonora/update/verify.h"

namespace sonora::update {

// Streams the file through Sha256 in 64 KiB pieces.
class StreamFileHasher final : public FileHasher {
public:
    std::string sha256_hex(const std::string& path, std::string& why) const override;
};

// True when `path` is exactly `artifact.size` bytes with its SHA-256;
// otherwise false with `why`, and the file is removed.
bool check_package(const std::string& path, const Artifact& artifact, const FileHasher& hasher,
                   std::string& why);

// Fetches the artifact to `path` (https only, capped at its size) and
// checks it; `done(ok, why)` once, on the fetcher's thread. `fetcher` and
// `hasher` must outlive the call.
void download_package(PackageFetcher& fetcher, const FileHasher& hasher, const Artifact& artifact,
                      const std::string& path, uint32_t timeout_ms,
                      std::function<void(uint64_t, uint64_t)> progress,
                      std::function<void(bool, std::string)> done);

}  // namespace sonora::update
