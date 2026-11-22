// SPDX-License-Identifier: GPL-3.0-or-later
//
// The update manifest's shape (ADR-0344 section 2): what a signed
// manifest.json says once its signature has passed. The parser and the
// rules that apply it (semver, revoked, expires, https only) are slice D's;
// this header fixes the fields and limits they work to.
//
// Neutral (ADR-0008): standard C++ only. Never on the audio thread.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sonora::update {

inline constexpr uint32_t kManifestSchema = 1;
// A manifest or its signature over this is refused before it is read.
inline constexpr std::size_t kMaxManifestBytes = 64 * 1024;
inline constexpr std::size_t kMaxSignatureBytes = 1024;
inline constexpr const char* kManifestProduct = "sonora";
// The only User-Agent the check sends: no version, OS, machine or session
// (ADR-0344 section 4).
inline constexpr const char* kUserAgent = "Sonora-update-check";

// The kinds an artifact may be; an unknown kind is skipped, not refused, so
// a later manifest can list more.
inline constexpr const char* kArtifactDeb = "deb";
inline constexpr const char* kArtifactWindowsInstaller = "windows-installer";
inline constexpr const char* kArtifactImageBundle = "image-bundle";

struct Artifact {
    std::string kind;
    std::string arch;     // "amd64", "x64"; empty for image-bundle
    std::string url;      // https only; empty for image-bundle
    std::string sha256;   // 64 lower-case hex; empty for image-bundle
    uint64_t size = 0;    // bytes; checked before anything runs
    std::string note;     // image-bundle: "use sonora-update"
    std::string version;  // image-bundle: the image release
};

struct LatestRelease {
    std::string version;        // semver "1.3.0"
    std::string build_id;       // tools/build-id.sh's form
    std::string notes_url;      // https
    std::string min_supported;  // older installs are told to update first
};

struct Manifest {
    uint32_t schema = 0;
    std::string product;   // kManifestProduct
    std::string channel;   // "stable"
    std::string issued;    // "AAAA-MM-DD"
    std::string expires;   // "AAAA-MM-DD"; past it nothing installs
    LatestRelease latest;
    std::vector<std::string> revoked;   // versions to leave at once
    std::vector<Artifact> artifacts;
};

// "<base>/<channel>/manifest.json" and its ".sig": the only paths the check
// asks for. No query, so nothing about the install rides in the URL. A
// trailing '/' on `base` is not doubled.
inline std::string manifest_url(const std::string& base, const std::string& channel) {
    std::string url = base;
    if (!url.empty() && url.back() == '/') url.pop_back();
    return url + "/" + channel + "/manifest.json";
}
inline std::string signature_url(const std::string& base, const std::string& channel) {
    return manifest_url(base, channel) + ".sig";
}

}  // namespace sonora::update
