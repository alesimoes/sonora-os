// SPDX-License-Identifier: GPL-3.0-or-later
//
// One update check, end to end (ADR-0344): consent, the two GETs, the
// signature over the exact bytes BEFORE any parse, the manifest's rules.
// Everything it touches is injected, so tests run it with fakes, no clock
// and no network; the interface runs it on its own thread.
//
// Neutral (ADR-0008). Never on the audio thread.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "sonora/update/fetch.h"
#include "sonora/update/manifest.h"
#include "sonora/update/policy.h"
#include "sonora/update/settings.h"
#include "sonora/update/verify.h"

namespace sonora::update {

enum class CheckStatus : uint32_t {
    NotConfigured = 0,   // no base URL or no built-in key: nothing asked
    Off = 1,             // the user has not consented: nothing asked
    NetworkError = 2,
    BadSignature = 3,    // the manifest was not read
    BadManifest = 4,     // signed, but malformed or for another channel
    UpToDate = 5,
    Available = 6,       // see evaluation: expired and revoked still apply
};

struct CheckReport {
    CheckStatus status = CheckStatus::NotConfigured;
    std::string reason;   // words for the About window
    Manifest manifest;    // UpToDate and Available only
    Evaluation evaluation;
    // The exact signed bytes, kept for the installer to check again (PR 4).
    std::string manifest_bytes;
    std::string signature_bytes;
};

struct CheckerConfig {
    std::string running_version;   // common/version's kVersion
    std::string channel = "stable";
    std::string artifact_kind;     // "deb" on the .deb channel, empty elsewhere
    std::string arch;              // "amd64"
    uint32_t timeout_ms = 15000;
};

class UpdateChecker {
public:
    UpdateChecker(ManifestSource& source, const SignatureVerifier& verifier, UpdateSettings& settings,
                  const Clock& clock, CheckerConfig config, bool keys_present = true);

    // `user_initiated`: "Check now", consent for this one check even while
    // the level is Off. `done` is called once, on the source's thread.
    void check(bool user_initiated, std::function<void(CheckReport)> done);
    void cancel() { source_.cancel(); }

    // The words a status reads as, for the interface.
    static const char* status_word(CheckStatus s);

private:
    void on_manifest(FetchResult r, const std::string& base, std::function<void(CheckReport)> done);
    void on_signature(std::string manifest, FetchResult r, std::function<void(CheckReport)> done);
    CheckReport judge(std::string manifest, std::string signature);

    ManifestSource& source_;
    const SignatureVerifier& verifier_;
    UpdateSettings& settings_;
    const Clock& clock_;
    CheckerConfig config_;
    bool keys_present_;
};

}  // namespace sonora::update
