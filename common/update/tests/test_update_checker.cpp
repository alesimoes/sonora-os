// SPDX-License-Identifier: GPL-3.0-or-later
//
// One whole check against the fake server and the real Ed25519 verifier
// (ADR-0344): no request without consent or configuration, exactly the
// two bare GETs, the signature judged before the manifest is read, key
// rotation, a stranger's key, expiry, downgrade, http; then the package's
// size and digest. No clock and no network: the clock and server are fakes.
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "golden_vectors.h"
#include "sonora/update/checker.h"
#include "sonora/update/ed25519.h"
#include "sonora/update/fakes.h"
#include "sonora/update/package_check.h"
#include "sonora/update/sha2.h"
#include "test_check.h"

using namespace sonora::update;
using namespace sonora::update::testing;

namespace {

const char* const kBase = "https://u.example/sonora";
const char* const kManifestUrl = "https://u.example/sonora/stable/manifest.json";
const char* const kSigUrl = "https://u.example/sonora/stable/manifest.json.sig";

// 2026-12-01, inside the golden manifest's issued..expires window.
constexpr uint64_t kInWindow = 1796083200;
// 2027-02-23, the day after it expires.
constexpr uint64_t kAfterExpiry = 1803340800;

struct Rig {
    FakeManifestSource server;
    Ed25519Verifier verifier{{key_of(golden::kCurrentKey), key_of(golden::kNextKey)}};
    FakeUpdateSettings settings;
    FakeClock clock;
    CheckerConfig config;
    Rig() {
        settings.base = kBase;
        settings.set_level(UpdateLevel::Notify);
        clock.now = kInWindow;
        config.running_version = "1.2.0+3.gabc";
        config.artifact_kind = "deb";
        config.arch = "amd64";
    }
    void serve(const std::string& manifest, const std::string& sig_hex) {
        server.script(kManifestUrl, FetchResult{FetchStatus::Ok, manifest, {}});
        server.script(kSigUrl, FetchResult{FetchStatus::Ok, unhex(sig_hex.c_str()), {}});
    }
    CheckReport run(bool user = false) {
        UpdateChecker checker(server, verifier, settings, clock, config);
        CheckReport out;
        int calls = 0;
        checker.check(user, [&](CheckReport r) {
            out = std::move(r);
            ++calls;
        });
        CHECK(calls == 1);
        return out;
    }
};

void consent_and_configuration() {
    {
        Rig rig;
        rig.settings.asked_value = false;   // first run, not answered yet
        rig.serve(golden::kGood, golden::kGoodSig);
        CHECK(rig.run().status == CheckStatus::Off);
        CHECK(rig.server.requests().empty());
        // "Check now" is consent for this one check.
        CHECK(rig.run(true).status == CheckStatus::Available);
        CHECK(rig.server.requests().size() == 2);
    }
    {
        Rig rig;
        rig.settings.set_level(UpdateLevel::Off);
        CHECK(rig.run().status == CheckStatus::Off);
        CHECK(rig.server.requests().empty());
    }
    {
        Rig rig;
        rig.settings.base.clear();
        CHECK(rig.run(true).status == CheckStatus::NotConfigured);
        rig.settings.base = "http://u.example/sonora";
        CHECK(rig.run(true).status == CheckStatus::NotConfigured);
        CHECK(rig.server.requests().empty());
    }
    {
        Rig rig;
        UpdateChecker keyless(rig.server, rig.verifier, rig.settings, rig.clock, rig.config, false);
        CheckStatus s = CheckStatus::Available;
        keyless.check(true, [&](CheckReport r) { s = r.status; });
        CHECK(s == CheckStatus::NotConfigured);
        CHECK(rig.server.requests().empty());
    }
}

// The privacy contract as far as the core sets it: two GETs to the fixed
// paths, no query, capped sizes. The Qt edge's test holds the bytes on the wire.
void exact_requests() {
    Rig rig;
    rig.serve(golden::kGood, golden::kGoodSig);
    rig.run();
    const auto& q = rig.server.requests();
    CHECK(q.size() == 2);
    if (q.size() != 2) return;
    CHECK(q[0].url == kManifestUrl && q[0].max_bytes == kMaxManifestBytes);
    CHECK(q[1].url == kSigUrl && q[1].max_bytes == kMaxSignatureBytes);
    for (const FetchRequest& r : q) {
        CHECK(r.url.find('?') == std::string::npos && r.url.find('#') == std::string::npos);
        CHECK(r.timeout_ms > 0);
    }
}

void signatures() {
    {
        Rig rig;
        rig.serve(golden::kGood, golden::kGoodSig);
        const CheckReport r = rig.run();
        CHECK(r.status == CheckStatus::Available);
        CHECK(r.manifest.latest.version == "1.3.0");
        CHECK(r.evaluation.artifact.has_value());
        CHECK(r.manifest_bytes == golden::kGood && r.signature_bytes.size() == 64);
        CHECK(rig.settings.last_check() == kInWindow);
    }
    {
        // Rotation: signed by the next key, which this build already trusts.
        Rig rig;
        rig.serve(golden::kGood, golden::kGoodSigNext);
        CHECK(rig.run().status == CheckStatus::Available);
    }
    {
        Rig rig;
        rig.serve(golden::kGood, golden::kGoodSigStranger);
        const CheckReport r = rig.run();
        CHECK(r.status == CheckStatus::BadSignature);
        CHECK(r.manifest.latest.version.empty());
        CHECK(rig.settings.last_check() == 0);
    }
    {
        Rig rig;
        std::string bent = golden::kGood;
        bent[bent.find("1.3.0")] = '9';   // a different "latest", same signature
        rig.serve(bent, golden::kGoodSig);
        CHECK(rig.run().status == CheckStatus::BadSignature);
    }
    {
        // Missing .sig: no trust, manifest unread.
        Rig rig;
        rig.server.script(kManifestUrl, FetchResult{FetchStatus::Ok, golden::kGood, {}});
        CHECK(rig.run().status == CheckStatus::BadSignature);
    }
    {
        // Broken JSON under a bad signature is a signature failure: nothing
        // was parsed. Under a good one it is a manifest failure.
        Rig rig;
        rig.serve(golden::kBadJson, golden::kGoodSig);
        CHECK(rig.run().status == CheckStatus::BadSignature);
        Rig signed_rig;
        signed_rig.serve(golden::kBadJson, golden::kBadJsonSig);
        CHECK(signed_rig.run().status == CheckStatus::BadManifest);
    }
    {
        Rig rig;
        rig.serve(golden::kSchema2, golden::kSchema2Sig);
        CHECK(rig.run().status == CheckStatus::BadManifest);
        Rig http;
        http.serve(golden::kHttp, golden::kHttpSig);
        CHECK(http.run().status == CheckStatus::BadManifest);
    }
    {
        Rig rig;
        rig.config.channel = "beta";   // the stable manifest replayed at beta's path
        rig.server.script("https://u.example/sonora/beta/manifest.json",
                          FetchResult{FetchStatus::Ok, golden::kGood, {}});
        rig.server.script("https://u.example/sonora/beta/manifest.json.sig",
                          FetchResult{FetchStatus::Ok, unhex(golden::kGoodSig), {}});
        CHECK(rig.run().status == CheckStatus::BadManifest);
    }
}

void rules() {
    {
        Rig rig;
        rig.config.running_version = "1.3.0";
        rig.serve(golden::kGood, golden::kGoodSig);
        CHECK(rig.run().status == CheckStatus::UpToDate);
        rig.config.running_version = "1.4.0";   // never offered a downgrade
        CHECK(rig.run().status == CheckStatus::UpToDate);
    }
    {
        Rig rig;
        rig.clock.now = kAfterExpiry;
        rig.serve(golden::kGood, golden::kGoodSig);
        const CheckReport r = rig.run();
        CHECK(r.status == CheckStatus::Available && r.evaluation.expired);
    }
    {
        Rig rig;
        rig.config.running_version = "1.2.1";
        rig.serve(golden::kGood, golden::kGoodSig);
        CHECK(rig.run().evaluation.revoked);
    }
    {
        Rig rig;
        rig.server.script(kManifestUrl, FetchResult{FetchStatus::InsecureUrl, {}, "redirected to http"});
        const CheckReport r = rig.run();
        CHECK(r.status == CheckStatus::NetworkError && r.reason == "redirected to http");
        CHECK(rig.server.requests().size() == 1);
    }
    {
        Rig rig;
        rig.server.script(kManifestUrl,
                          FetchResult{FetchStatus::Ok, std::string(kMaxManifestBytes + 1, ' '), {}});
        CHECK(rig.run().status == CheckStatus::NetworkError);   // the fake's TooLarge
    }
}

void packages() {
    const std::string body = "package bytes";
    Artifact a;
    a.kind = "deb";
    a.url = "https://u.example/p.deb";
    a.sha256 = sha256_hex(body);
    a.size = body.size();
    const std::string path =
        (std::filesystem::temp_directory_path() / "sonora-test-update-package.deb").string();
    StreamFileHasher hasher;

    FakePackageFetcher fetcher;
    fetcher.script(a.url, body);
    bool ok = false;
    std::string why;
    download_package(fetcher, hasher, a, path, 1000, nullptr, [&](bool o, std::string w) {
        ok = o;
        why = std::move(w);
    });
    CHECK(ok && std::filesystem::exists(path));
    CHECK(fetcher.requests().size() == 1 && fetcher.requests()[0].max_bytes == body.size());

    Artifact wrong_hash = a;
    wrong_hash.sha256 = sha256_hex("other");
    CHECK(!check_package(path, wrong_hash, hasher, why));
    CHECK(!std::filesystem::exists(path));   // nothing unverified is left

    std::ofstream(path, std::ios::binary) << body;
    Artifact wrong_size = a;
    wrong_size.size = body.size() + 1;
    CHECK(!check_package(path, wrong_size, hasher, why));
    CHECK(!std::filesystem::exists(path));

    Artifact http = a;
    http.url = "http://u.example/p.deb";
    download_package(fetcher, hasher, http, path, 1000, nullptr, [&](bool o, std::string) { ok = o; });
    CHECK(!ok && fetcher.requests().size() == 1);
}

}  // namespace

int main() {
    consent_and_configuration();
    exact_requests();
    signatures();
    rules();
    packages();
    return finish("test_update_checker");
}
