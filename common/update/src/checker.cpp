// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/update/checker.h"

#include <utility>

#include "sonora/update/manifest_parse.h"

namespace sonora::update {

namespace {

CheckReport failed(CheckStatus s, std::string reason) {
    CheckReport r;
    r.status = s;
    r.reason = std::move(reason);
    return r;
}

FetchRequest request_for(std::string url, std::size_t max_bytes, uint32_t timeout_ms) {
    FetchRequest q;
    q.url = std::move(url);
    q.max_bytes = max_bytes;
    q.timeout_ms = timeout_ms;
    return q;
}

}  // namespace

UpdateChecker::UpdateChecker(ManifestSource& source, const SignatureVerifier& verifier,
                             UpdateSettings& settings, const Clock& clock, CheckerConfig config,
                             bool keys_present)
    : source_(source),
      verifier_(verifier),
      settings_(settings),
      clock_(clock),
      config_(std::move(config)),
      keys_present_(keys_present) {}

void UpdateChecker::check(bool user_initiated, std::function<void(CheckReport)> done) {
    const std::string base = settings_.base_url();
    if (base.empty() || !keys_present_) {
        done(failed(CheckStatus::NotConfigured, "Updates are not configured for this build"));
        return;
    }
    if (!is_https_url(base)) {
        done(failed(CheckStatus::NotConfigured, "The update address is not https"));
        return;
    }
    if (!user_initiated && settings_.level() == UpdateLevel::Off) {
        done(failed(CheckStatus::Off, "Update checks are off"));
        return;
    }
    source_.get(request_for(manifest_url(base, config_.channel), kMaxManifestBytes, config_.timeout_ms),
                [this, base, done](FetchResult r) mutable { on_manifest(std::move(r), base, std::move(done)); });
}

void UpdateChecker::on_manifest(FetchResult r, const std::string& base,
                                std::function<void(CheckReport)> done) {
    if (r.status != FetchStatus::Ok) {
        done(failed(CheckStatus::NetworkError, r.reason.empty() ? "The update server could not be reached"
                                                                : r.reason));
        return;
    }
    auto manifest = std::make_shared<std::string>(std::move(r.bytes));
    source_.get(request_for(signature_url(base, config_.channel), kMaxSignatureBytes, config_.timeout_ms),
                [this, manifest, done](FetchResult s) mutable {
                    on_signature(std::move(*manifest), std::move(s), std::move(done));
                });
}

void UpdateChecker::on_signature(std::string manifest, FetchResult r, std::function<void(CheckReport)> done) {
    if (r.status != FetchStatus::Ok) {
        // No signature is no trust: the manifest stays unread.
        done(failed(CheckStatus::BadSignature, "The update's signature could not be fetched"));
        return;
    }
    done(judge(std::move(manifest), std::move(r.bytes)));
}

CheckReport UpdateChecker::judge(std::string manifest, std::string signature) {
    if (manifest.size() > kMaxManifestBytes || signature.size() != kSignatureBytes ||
        !verifier_.verify(manifest, signature)) {
        return failed(CheckStatus::BadSignature, "The update information is not signed by Sonora; ignored");
    }
    CheckReport report;
    if (!parse_manifest(manifest, report.manifest, report.reason)) {
        report.status = CheckStatus::BadManifest;
        return report;
    }
    // A signed manifest of another channel replayed at this path.
    if (report.manifest.channel != config_.channel) {
        return failed(CheckStatus::BadManifest, "The update information is for another channel");
    }
    const uint64_t now = clock_.unix_seconds();
    settings_.set_last_check(now);
    report.evaluation = evaluate(report.manifest, config_.running_version, static_cast<int64_t>(now / 86400),
                                 config_.artifact_kind, config_.arch);
    report.status = report.evaluation.newer ? CheckStatus::Available : CheckStatus::UpToDate;
    report.manifest_bytes = std::move(manifest);
    report.signature_bytes = std::move(signature);
    return report;
}

const char* UpdateChecker::status_word(CheckStatus s) {
    switch (s) {
    case CheckStatus::NotConfigured: return "not configured";
    case CheckStatus::Off: return "off";
    case CheckStatus::NetworkError: return "error";
    case CheckStatus::BadSignature: return "error";
    case CheckStatus::BadManifest: return "error";
    case CheckStatus::UpToDate: return "up to date";
    case CheckStatus::Available: return "available";
    }
    return "error";
}

}  // namespace sonora::update
