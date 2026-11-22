// SPDX-License-Identifier: GPL-3.0-or-later
//
// A signed manifest read and judged (ADR-0344 section 2): strict fields,
// https only, unknown artifact kinds skipped, the 64 KiB cap; versions
// compared without downgrade; revoked, expired and minimum; the
// administrator's file over the user's URL over the build's.
#include <string>

#include "golden_vectors.h"
#include "sonora/update/config.h"
#include "sonora/update/manifest_parse.h"
#include "sonora/update/policy.h"
#include "sonora/update/semver.h"
#include "test_check.h"

using namespace sonora::update;

namespace {

int64_t day(const char* date) {
    int64_t d = -1;
    CHECK(parse_date(date, d));
    return d;
}

void versions() {
    Version v;
    CHECK(parse_version("1.2.3", v) && v.major == 1 && v.minor == 2 && v.patch == 3 && v.pre.empty());
    CHECK(parse_version("1.2.3+4.gabc", v) && v.patch == 3 && v.pre.empty());
    CHECK(parse_version("1.3.0-rc1", v) && v.pre == "rc1");
    for (const char* bad : {"", "1", "1.2", "1.2.x", "01.2.3", "1.2.3-", "1.2.3+", "v1.2.3", "1.2.3 "}) {
        CHECK(!parse_version(bad, v));
    }
    Version a, b;
    parse_version("1.3.0", a);
    parse_version("1.2.9", b);
    CHECK(compare_versions(a, b) > 0);
    parse_version("1.3.0-rc1", b);
    CHECK(compare_versions(a, b) > 0);
    parse_version("1.3.0+7.gdef", b);
    CHECK(compare_versions(a, b) == 0);
}

void dates() {
    CHECK(day("1970-01-01") == 0);
    CHECK(day("2000-03-01") - day("2000-02-28") == 2);
    int64_t d = 0;
    CHECK(!parse_date("2026-02-29", d));
    CHECK(!parse_date("2026-13-01", d));
    CHECK(!parse_date("26-01-01", d));
}

void urls() {
    CHECK(is_https_url("https://u.example/x"));
    CHECK(is_https_url("HTTPS://u.example/x"));
    CHECK(!is_https_url("http://u.example/x"));
    CHECK(!is_https_url("https://"));
    CHECK(!is_https_url("https:///path"));
    CHECK(!is_https_url("ftp://u.example/x"));
}

void good_manifest() {
    Manifest m;
    std::string why;
    CHECK(parse_manifest(golden::kGood, m, why));
    CHECK(m.schema == 1 && m.product == "sonora" && m.channel == "stable");
    CHECK(m.latest.version == "1.3.0" && m.latest.min_supported == "1.0.0");
    CHECK(m.revoked.size() == 1 && m.revoked[0] == "1.2.1");
    // The unknown "future-kind" is skipped, not refused.
    CHECK(m.artifacts.size() == 2);
    CHECK(m.artifacts[0].kind == "deb" && m.artifacts[0].size == 123456);
    CHECK(m.artifacts[1].kind == "image-bundle" && m.artifacts[1].version == "1.3.0");
}

void bad_manifests() {
    Manifest m;
    std::string why;
    CHECK(!parse_manifest(golden::kHttp, m, why) && why.find("https") != std::string::npos);
    CHECK(!parse_manifest(golden::kSchema2, m, why));
    CHECK(!parse_manifest(golden::kBadJson, m, why));
    const std::string good = golden::kGood;
    CHECK(!parse_manifest(good.substr(0, good.size() / 2), m, why));
    std::string big = good;
    big.insert(big.size() - 1, ",\"pad\":\"" + std::string(kMaxManifestBytes, 'x') + "\"");
    CHECK(!parse_manifest(big, m, why) && why.find("64 KiB") != std::string::npos);
    std::string short_digest = good;
    short_digest.replace(short_digest.find("abab"), 2, "");
    CHECK(!parse_manifest(short_digest, m, why));
    std::string other = good;
    other.replace(other.find("\"sonora\""), 8, "\"other\"");
    CHECK(!parse_manifest(other, m, why));
}

void policy() {
    Manifest m;
    std::string why;
    CHECK(parse_manifest(golden::kGood, m, why));
    const int64_t today = day("2026-12-01");

    Evaluation e = evaluate(m, "1.2.0+3.gabc", today, "deb", "amd64");
    CHECK(e.newer && !e.revoked && !e.expired && !e.below_minimum);
    CHECK(e.artifact.has_value() && e.artifact->kind == "deb");

    // Same version, and a newer running one: no offer, so no downgrade.
    CHECK(!evaluate(m, "1.3.0", today, "deb", "amd64").newer);
    CHECK(!evaluate(m, "1.3.0+2.g123", today, "deb", "amd64").newer);
    CHECK(!evaluate(m, "1.4.0", today, "deb", "amd64").newer);

    CHECK(evaluate(m, "1.2.1", today, "deb", "amd64").revoked);
    CHECK(evaluate(m, "0.9.0", today, "deb", "amd64").below_minimum);
    CHECK(!evaluate(m, "1.2.0", day("2027-02-22"), "deb", "amd64").expired);
    CHECK(evaluate(m, "1.2.0", day("2027-02-23"), "deb", "amd64").expired);

    CHECK(!evaluate(m, "1.2.0", today, "deb", "arm64").artifact.has_value());
    CHECK(!evaluate(m, "1.2.0", today, "", "amd64").artifact.has_value());
    CHECK(evaluate(m, "1.2.0", today, "image-bundle", "amd64").artifact.has_value());
    // A dev tree's "0.0.0+unknown" is offered the release.
    CHECK(evaluate(m, "0.0.0+unknown", today, "deb", "amd64").newer);
}

void admin_file() {
    CHECK(!parse_admin_config("").present);
    CHECK(!parse_admin_config("# base_url=https://x\n").present);
    const AdminConfig off = parse_admin_config("base_url=\n");
    CHECK(off.present && off.base_url.empty());
    const AdminConfig on = parse_admin_config("other=1\n base_url = https://a.example/u \r\n");
    CHECK(on.present && on.base_url == "https://a.example/u");
    CHECK(resolve_base_url(off, "https://user", "https://build").empty());
    CHECK(resolve_base_url(on, "https://user", "https://build") == "https://a.example/u");
    CHECK(resolve_base_url(AdminConfig{}, "https://user", "https://build") == "https://user");
    CHECK(resolve_base_url(AdminConfig{}, "", "https://build") == "https://build");
    CHECK(resolve_base_url(AdminConfig{}, "", "").empty());
    CHECK(!read_admin_config("/nonexistent/sonora-update.conf").present);
}

}  // namespace

int main() {
    versions();
    dates();
    urls();
    good_manifest();
    bad_manifests();
    policy();
    admin_file();
    return finish("test_update_manifest");
}
