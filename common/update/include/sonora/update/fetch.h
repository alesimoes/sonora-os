// SPDX-License-Identifier: GPL-3.0-or-later
//
// Getting bytes over the network for the update check (ADR-0344 section 3).
// Implemented at the edge (the Qt interface's QNetworkAccessManager, or
// libcurl); common/update holds no network code, and the engine never
// links any of this.
//
// Neutral (ADR-0008). Never on the audio thread.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace sonora::update {

// What one GET may be. The implementation sends exactly this: method GET,
// no body, no cookie, no query, User-Agent kUserAgent, no conditional or
// version header (ADR-0344 section 4). A test's fake records it.
struct FetchRequest {
    std::string url;          // https; a redirect only to https
    std::size_t max_bytes = 0;
    uint32_t timeout_ms = 0;
};

enum class FetchStatus : uint32_t {
    Ok = 0,
    NetworkError = 1,   // no route, DNS, TLS, timeout
    HttpError = 2,      // not 200
    TooLarge = 3,       // over max_bytes; what came is dropped
    InsecureUrl = 4,    // http, or a redirect to it
    Cancelled = 5,
};

struct FetchResult {
    FetchStatus status = FetchStatus::NetworkError;
    std::string bytes;    // Ok only
    std::string reason;   // words for the About window when not Ok
};

// The manifest and its signature: small, whole in memory.
class ManifestSource {
public:
    virtual ~ManifestSource() = default;
    // Calls `done` once, on a thread of the implementation's choosing.
    virtual void get(const FetchRequest& request, std::function<void(FetchResult)> done) = 0;
    virtual void cancel() = 0;
};

// A package, to a temporary file the caller owns.
class PackageFetcher {
public:
    virtual ~PackageFetcher() = default;
    // `progress(received, total)`; `done` once with `bytes` empty and the
    // file at `path` when Ok. A partial file is removed on any other end.
    virtual void fetch(const FetchRequest& request, const std::string& path,
                       std::function<void(uint64_t, uint64_t)> progress,
                       std::function<void(FetchResult)> done) = 0;
    virtual void cancel() = 0;
};

}  // namespace sonora::update
