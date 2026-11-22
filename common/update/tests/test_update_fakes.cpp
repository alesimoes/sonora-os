// SPDX-License-Identifier: GPL-3.0-or-later
//
// common/update's contract as its fakes hold it (ADR-0344): the only paths
// the check asks for, the default of no traffic before the user answers,
// the size cap, signatures matched exactly, and the gate closed unless idle.
#include <cstdio>
#include <string>

#include "sonora/update/fakes.h"
#include "sonora/update/manifest.h"

using namespace sonora::update;
using namespace sonora::update::testing;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

void urls() {
    CHECK(manifest_url("https://u.example/sonora", "stable") ==
          "https://u.example/sonora/stable/manifest.json");
    CHECK(manifest_url("https://u.example/sonora/", "stable") ==
          "https://u.example/sonora/stable/manifest.json");
    CHECK(signature_url("https://u.example", "beta") == "https://u.example/beta/manifest.json.sig");
    CHECK(std::string(kUserAgent) == "Sonora-update-check");
}

void off_until_asked() {
    FakeUpdateSettings s;
    s.level_value = UpdateLevel::Download;
    CHECK(!s.asked() && s.level() == UpdateLevel::Off);
    s.set_level(UpdateLevel::Notify);
    CHECK(s.asked() && s.level() == UpdateLevel::Notify);
}

void source() {
    FakeManifestSource src;
    const std::string url = manifest_url("https://u.example", "stable");
    src.script(url, FetchResult{FetchStatus::Ok, std::string(100, 'x'), {}});
    FetchResult got;
    src.get(FetchRequest{url, kMaxManifestBytes, 5000}, [&](FetchResult r) { got = r; });
    CHECK(got.status == FetchStatus::Ok && got.bytes.size() == 100);
    src.get(FetchRequest{url, 10, 5000}, [&](FetchResult r) { got = r; });
    CHECK(got.status == FetchStatus::TooLarge && got.bytes.empty());
    src.get(FetchRequest{"https://other.example/x", 10, 5000}, [&](FetchResult r) { got = r; });
    CHECK(got.status == FetchStatus::NetworkError && !got.reason.empty());
    CHECK(src.requests().size() == 3 && src.requests()[0].url == url);
}

void signatures() {
    FakeSignatureVerifier v;
    v.sign("{\"schema\":1}", "sig");
    CHECK(v.verify("{\"schema\":1}", "sig"));
    CHECK(!v.verify("{\"schema\":1} ", "sig"));
    CHECK(!v.verify("{\"schema\":1}", "sih"));
    CHECK(v.calls() == 3);
}

void gate() {
    FakeActivityGate g;
    FakeUpdateApplier a(g);
    for (const Activity busy : {Activity::Unknown, Activity::Recording, Activity::Playing,
                                Activity::UnsavedChanges}) {
        g.now = busy;
        CHECK(!may_install(busy));
        CHECK(a.apply("/tmp/p.deb", "m", "s").status == ApplyStatus::Refused);
    }
    CHECK(a.applied().empty() && a.refused().size() == 4);
    g.now = Activity::Idle;
    CHECK(a.apply("/tmp/p.deb", "m", "s").status == ApplyStatus::Started);
    CHECK(a.applied().size() == 1);
}

}  // namespace

int main() {
    urls();
    off_until_asked();
    source();
    signatures();
    gate();
    if (failures == 0) std::printf("update fakes: ok\n");
    return failures == 0 ? 0 : 1;
}
