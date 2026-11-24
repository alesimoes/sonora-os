// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/update/manifest_parse.h"

#include "sonora/json/json.h"
#include "sonora/update/semver.h"

namespace sonora::update {

namespace {

using json::Value;

bool lower_hex(std::string_view s, std::size_t n) {
    if (s.size() != n) return false;
    for (char c : s)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}

// The string at `key`, or false when absent or not a string.
bool text_at(const Value& o, const char* key, std::string& out) {
    const Value* v = o.find(key);
    if (v == nullptr || !v->is_string()) return false;
    out = v->text();
    return true;
}

// Like text_at, but absent is allowed and leaves `out` empty.
bool optional_text(const Value& o, const char* key, std::string& out) {
    const Value* v = o.find(key);
    if (v == nullptr) return true;
    if (!v->is_string()) return false;
    out = v->text();
    return true;
}

bool valid_version(const std::string& s) {
    Version v;
    return parse_version(s, v);
}

bool read_latest(const Value& o, LatestRelease& out, std::string& why) {
    if (!o.is_object() || !text_at(o, "version", out.version) || !valid_version(out.version)) {
        why = "latest.version is missing or not a version";
        return false;
    }
    if (!optional_text(o, "build_id", out.build_id) || !optional_text(o, "notes_url", out.notes_url) ||
        !optional_text(o, "min_supported", out.min_supported)) {
        why = "a field of latest is not text";
        return false;
    }
    if (!out.notes_url.empty() && !is_https_url(out.notes_url)) {
        why = "the release notes address is not https";
        return false;
    }
    if (!out.min_supported.empty() && !valid_version(out.min_supported)) {
        why = "latest.min_supported is not a version";
        return false;
    }
    return true;
}

bool read_package(const Value& o, Artifact& a, std::string& why) {
    std::int64_t size = 0;
    const Value* sz = o.find("size");
    if (!text_at(o, "url", a.url) || !is_https_url(a.url)) {
        why = "a package address is not https";
        return false;
    }
    if (!text_at(o, "sha256", a.sha256) || !lower_hex(a.sha256, 64)) {
        why = "a package digest is not 64 hex digits";
        return false;
    }
    if (sz == nullptr || !sz->is_number() || !sz->to_int64(size) || size <= 0) {
        why = "a package size is missing or not positive";
        return false;
    }
    a.size = static_cast<uint64_t>(size);
    if (!optional_text(o, "arch", a.arch)) {
        why = "a package arch is not text";
        return false;
    }
    return true;
}

bool read_artifacts(const Value& list, Manifest& out, std::string& why) {
    if (!list.is_array()) {
        why = "artifacts is not a list";
        return false;
    }
    for (const Value& o : list.items()) {
        Artifact a;
        if (!o.is_object() || !text_at(o, "kind", a.kind)) {
            why = "an artifact has no kind";
            return false;
        }
        if (a.kind == kArtifactDeb || a.kind == kArtifactWindowsInstaller) {
            if (!read_package(o, a, why)) return false;
        } else if (a.kind == kArtifactImageBundle) {
            if (!optional_text(o, "note", a.note) || !optional_text(o, "version", a.version)) {
                why = "the image bundle entry is malformed";
                return false;
            }
        } else {
            continue;
        }
        out.artifacts.push_back(std::move(a));
    }
    return true;
}

bool read_revoked(const Value* list, Manifest& out, std::string& why) {
    if (list == nullptr) return true;
    if (!list->is_array()) {
        why = "revoked is not a list";
        return false;
    }
    for (const Value& v : list->items()) {
        if (!v.is_string() || !valid_version(v.text())) {
            why = "revoked holds something that is not a version";
            return false;
        }
        out.revoked.push_back(v.text());
    }
    return true;
}

bool read_header(const Value& root, Manifest& m, std::string& why) {
    std::int64_t schema = 0;
    const Value* s = root.find("schema");
    if (s == nullptr || !s->is_number() || !s->to_int64(schema) || schema != kManifestSchema) {
        why = "the manifest is of a format this version does not read";
        return false;
    }
    m.schema = kManifestSchema;
    if (!text_at(root, "product", m.product) || m.product != kManifestProduct) {
        why = "the manifest is not for Sonora";
        return false;
    }
    int64_t days = 0;
    if (!text_at(root, "channel", m.channel) || m.channel.empty() || !text_at(root, "issued", m.issued) ||
        !parse_date(m.issued, days) || !text_at(root, "expires", m.expires) || !parse_date(m.expires, days)) {
        why = "the manifest's channel or dates are missing or malformed";
        return false;
    }
    return true;
}

}  // namespace

bool is_https_url(std::string_view url) {
    constexpr std::string_view scheme = "https://";
    if (url.size() <= scheme.size()) return false;
    for (std::size_t i = 0; i < scheme.size(); ++i) {
        const char c = url[i];
        const char lower = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        if (lower != scheme[i]) return false;
    }
    const char host = url[scheme.size()];
    return host != '/' && host != '?' && host != '#' && host != '@';
}

bool parse_date(std::string_view t, int64_t& days) {
    if (t.size() != 10 || t[4] != '-' || t[7] != '-') return false;
    int64_t y = 0, m = 0, d = 0;
    for (int i : {0, 1, 2, 3}) {
        if (t[i] < '0' || t[i] > '9') return false;
        y = y * 10 + (t[i] - '0');
    }
    for (int i : {5, 6}) {
        if (t[i] < '0' || t[i] > '9') return false;
        m = m * 10 + (t[i] - '0');
    }
    for (int i : {8, 9}) {
        if (t[i] < '0' || t[i] > '9') return false;
        d = d * 10 + (t[i] - '0');
    }
    static const int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    if (m < 1 || m > 12 || d < 1 || d > kDays[m - 1] + (m == 2 && leap ? 1 : 0)) return false;
    // Howard Hinnant's days_from_civil.
    y -= m <= 2;
    const int64_t era = y / 400;
    const int64_t yoe = y - era * 400;
    const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    days = era * 146097 + doe - 719468;
    return true;
}

bool parse_manifest(std::string_view bytes, Manifest& out, std::string& why) {
    if (bytes.size() > kMaxManifestBytes) {
        why = "the manifest is larger than 64 KiB";
        return false;
    }
    json::Limits limits;
    limits.max_input_bytes = kMaxManifestBytes;
    limits.max_depth = 8;
    Value root;
    json::Error error;
    if (!json::parse(bytes, root, error, limits) || !root.is_object()) {
        why = "the manifest is not valid JSON";
        return false;
    }
    Manifest m;
    if (!read_header(root, m, why)) return false;
    const Value* latest = root.find("latest");
    if (latest == nullptr || !read_latest(*latest, m.latest, why)) {
        if (why.empty()) why = "the manifest names no latest version";
        return false;
    }
    if (!read_revoked(root.find("revoked"), m, why)) return false;
    const Value* artifacts = root.find("artifacts");
    if (artifacts == nullptr) {
        why = "the manifest lists no artifacts";
        return false;
    }
    if (!read_artifacts(*artifacts, m, why)) return false;
    out = std::move(m);
    return true;
}

}  // namespace sonora::update
