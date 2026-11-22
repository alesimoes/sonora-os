// SPDX-License-Identifier: GPL-3.0-or-later
//
// The online reference contract (ADR-0350): the UrlPolicy table, the
// OnlinePolicy gate (off or unacknowledged creates no process), the fixed
// downloader argv, the fake fetcher's stages, and the `source` amendment to
// `sonora.refx/1` (round trip, absent = local, lossy needs lossy_v1, `url`
// refused by the parser, the schema and the privacy gate). No network, no
// process.
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "sonora/analyze/refx_online_fakes.h"
#include "sonora/analyze/refx_report_json.h"

using namespace sonora::analyze;

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_failures;
    }
}

const char* const kId = "dQw4w9WgXcQ";
const std::string kCanonical = std::string("https://www.youtube.com/watch?v=") + kId;

void test_url_accepted() {
    const std::vector<std::string> ok = {
        kCanonical,
        std::string("https://youtube.com/watch?v=") + kId,
        std::string("https://m.youtube.com/watch?v=") + kId,
        std::string("https://music.youtube.com/watch?v=") + kId,
        std::string("https://youtu.be/") + kId,
        std::string("https://youtu.be/") + kId + "?si=abc&t=42",
        std::string("HTTPS://WWW.YouTube.com/watch?v=") + kId,
        std::string("  https://www.youtube.com/watch?t=10&v=") + kId + "&pp=x&si=y#frag  ",
        "https://www.youtube.com/watch?v=-abc_DEF123",  // an id may start with '-': it goes after `--`
    };
    for (const auto& in : ok) {
        NormalizedUrl out;
        check(normalize_online_url(in, out) == UrlRefusal::None, in.c_str());
        check(out.url.rfind("https://www.youtube.com/watch?v=", 0) == 0 && out.video_id.size() == 11,
              "normalised to watch?v=<id>");
        check(out.url.find('&') == std::string::npos && out.url.find('#') == std::string::npos,
              "t/si/pp and the fragment are dropped");
    }
    NormalizedUrl out;
    normalize_online_url(std::string("https://youtu.be/") + kId + "?t=3", out);
    check(out.url == kCanonical && out.video_id == kId, "youtu.be becomes the canonical form");
}

void test_url_refused() {
    const std::string v = std::string("v=") + kId;
    const std::vector<std::pair<std::string, UrlRefusal>> bad = {
        {"", UrlRefusal::Empty},
        {std::string(3000, 'a'), UrlRefusal::TooLong},
        {"https://www.youtube.com/watch?" + v + "\n", UrlRefusal::ControlCharacter},
        {"https://www.youtube.com/watch?" + v + "&x=a b", UrlRefusal::ControlCharacter},
        {"-x", UrlRefusal::Option},
        {"--exec=rm", UrlRefusal::Option},
        {"http://www.youtube.com/watch?" + v, UrlRefusal::InsecureScheme},
        {"javascript:alert(1)", UrlRefusal::BadScheme},
        {"file:///etc/passwd", UrlRefusal::BadScheme},
        {"www.youtube.com/watch?" + v, UrlRefusal::BadScheme},
        {"https://youtube.com.evil.tld/watch?" + v, UrlRefusal::BadHost},
        {"https://evilyoutube.com/watch?" + v, UrlRefusal::BadHost},
        {"https://youtube.com@evil.tld/watch?" + v, UrlRefusal::BadHost},
        {"https://www.youtube.com:8080/watch?" + v, UrlRefusal::BadHost},
        {"https://vimeo.com/12345", UrlRefusal::BadHost},
        {"https://www.youtube.com/playlist?list=PL123", UrlRefusal::Playlist},
        {"https://www.youtube.com/watch?" + v + "&list=PL123", UrlRefusal::Playlist},
        {"https://youtu.be/" + std::string(kId) + "?list=PL123", UrlRefusal::Playlist},
        {"https://www.youtube.com/channel/UC123", UrlRefusal::Channel},
        {"https://www.youtube.com/@someone", UrlRefusal::Channel},
        {"https://www.youtube.com/c/someone", UrlRefusal::Channel},
        {"https://www.youtube.com/user/someone", UrlRefusal::Channel},
        {"https://www.youtube.com/results?search_query=x", UrlRefusal::Search},
        {"https://www.youtube.com/embed/" + std::string(kId), UrlRefusal::BadPath},
        {"https://youtu.be/" + std::string(kId) + "/x", UrlRefusal::BadPath},
        {"https://www.youtube.com/watch?v=short", UrlRefusal::BadVideoId},
        {"https://www.youtube.com/watch?v=dQw4w9WgXc%51", UrlRefusal::BadVideoId},
        {"https://www.youtube.com/watch?" + v + "&" + v, UrlRefusal::BadVideoId},
        {"https://www.youtube.com/watch", UrlRefusal::BadVideoId},
        {"https://youtu.be/", UrlRefusal::BadPath},
    };
    for (const auto& b : bad) {
        NormalizedUrl out;
        const std::string label = "refused: " + b.first.substr(0, 80);
        check(normalize_online_url(b.first, out) == b.second, label.c_str());
        check(out.url.empty(), "a refusal leaves no URL");
    }
}

void test_online_policy() {
    OnlinePrefs prefs;
    check(online_allowed(prefs) == OnlineError::Disabled, "off by default");
    prefs.ack_version = kOnlineAckVersion;
    check(online_allowed(prefs) == OnlineError::Disabled, "acknowledged but off stays off");
    prefs.enabled = true;
    prefs.ack_version = 0;
    check(online_allowed(prefs) == OnlineError::NotAcknowledged, "on without acknowledgement asks");
    prefs.ack_version = kOnlineAckVersion;
    check(online_allowed(prefs) == OnlineError::None, "on and acknowledged");
    check(online_allowed(prefs, kOnlineAckVersion + 1) == OnlineError::NotAcknowledged,
          "an older acknowledgement asks again");
}

void test_gate_creates_nothing_when_refused() {
    OnlinePrefs off;
    FakeOnlineFetcherFactory factory;
    OnlineFetcher* f = nullptr;
    check(open_online_fetch(off, kCanonical, "/cache", factory, f) == OnlineError::Disabled && !f,
          "off: refused");
    OnlinePrefs unack;
    unack.enabled = true;
    check(open_online_fetch(unack, kCanonical, "/cache", factory, f) == OnlineError::NotAcknowledged,
          "unacknowledged: refused");
    OnlinePrefs on;
    on.enabled = true;
    on.ack_version = kOnlineAckVersion;
    check(open_online_fetch(on, "https://www.youtube.com/playlist?list=PL1", "/cache", factory, f) ==
              OnlineError::InvalidUrl,
          "invalid link: refused");
    check(factory.created() == 0, "no fetcher (no process) created by a refused gate");

    FakeOnlineFetcherFactory missing(FakeOnlineFetcher::Mode::Ok, false);
    check(open_online_fetch(on, kCanonical, "/cache", missing, f) == OnlineError::ToolMissing && !f,
          "no tool: ToolMissing");
}

void test_fake_fetcher_stages() {
    OnlinePrefs on;
    on.enabled = true;
    on.ack_version = kOnlineAckVersion;
    FakeOnlineFetcherFactory factory;
    OnlineFetcher* f = nullptr;
    check(open_online_fetch(on, std::string("https://youtu.be/") + kId + "?si=x", "/cache", factory, f) ==
                  OnlineError::None && f,
          "allowed: started");
    check(factory.created() == 1 && factory.last()->started_url() == kCanonical, "the fetcher gets the canonical URL");
    std::vector<OnlineStage> seen;
    OnlineStatus s;
    for (int i = 0; i < 10 && s.stage != OnlineStage::Done; ++i) {
        s = f->poll();
        if (seen.empty() || seen.back() != s.stage) seen.push_back(s.stage);
    }
    check((seen == std::vector<OnlineStage>{OnlineStage::Downloading, OnlineStage::Converting, OnlineStage::Done}),
          "stages Downloading -> Converting -> Done");
    check(s.output_file == "/cache/ref.wav", "output inside out_dir");

    for (auto mode : {FakeOnlineFetcher::Mode::Fail, FakeOnlineFetcher::Mode::Private}) {
        FakeOnlineFetcher fail(mode);
        NormalizedUrl url;
        normalize_online_url(kCanonical, url);
        fail.start(url, "/cache");
        const OnlineStatus st = fail.poll();
        check(st.stage == OnlineStage::Failed && st.stderr_tail.size() <= kOnlineStderrTailBytes, "fails");
        check(st.error == (mode == FakeOnlineFetcher::Mode::Fail ? OnlineError::ToolFailed : OnlineError::Unavailable),
              "typed error");
        check(st.stderr_tail.find("youtube.com") == std::string::npos, "no URL in the error");
    }
    FakeOnlineFetcher hang(FakeOnlineFetcher::Mode::Hang);
    NormalizedUrl url;
    normalize_online_url(kCanonical, url);
    hang.start(url, "/cache");
    for (int i = 0; i < 5; ++i) check(hang.poll().stage == OnlineStage::Downloading, "hang stays put");
    hang.cancel();
    const OnlineStatus c = hang.poll();
    check(c.stage == OnlineStage::Failed && c.error == OnlineError::Cancelled, "cancel ends it as Cancelled");
}

void test_argv() {
    NormalizedUrl url;
    normalize_online_url(kCanonical, url);
    const auto argv = online_fetch_argv("/usr/bin/yt-dlp", "/cache/x", url);
    check(argv.front() == "/usr/bin/yt-dlp" && argv.back() == kCanonical, "exe first, normalised URL last");
    check(argv.size() >= 2 && argv[argv.size() - 2] == "--", "`--` right before the URL");
    bool no_playlist = false, ignore_config = false, out_in_dir = false;
    for (const auto& a : argv) {
        no_playlist = no_playlist || a == "--no-playlist";
        ignore_config = ignore_config || a == "--ignore-config";
        out_in_dir = out_in_dir || a == "/cache/x/ref.%(ext)s";
        for (const char* forbidden :
             {"--cookies", "--cookies-from-browser", "--user-agent", "--referer", "--add-header", "--exec",
              "--proxy", "--username", "--password", "--netrc"})
            check(a.rfind(forbidden, 0) != 0, "no cookies, UA, headers, exec or credentials");
    }
    check(no_playlist && ignore_config && out_in_dir, "--no-playlist, --ignore-config, output in the dir");
}

RefxReport minimal_report() {
    RefxReport r;
    r.reference = {std::string(64, 'c'), 10.0, 48000.0, 0.0};
    r.search = {0.25, 1, 0.5, 1};
    return r;
}

void test_source_amendment() {
    std::string text, error;
    RefxReport local = minimal_report();
    check(write_refx_report(local, text, error), "a report without source writes");
    check(text.find("\"source\"") == std::string::npos, "absent source is not written (old readers unchanged)");
    RefxReport back;
    check(parse_refx_report(text, back, error) && !back.source, "absent source parses as absent (= local)");

    RefxReport online = minimal_report();
    online.source = RefxSource{RefxSourceKind::OnlineLossy, RefxCodecClass::Lossy, RefxGradePolicy::LossyV1};
    check(write_refx_report(online, text, error), "an online_lossy source writes");
    check(text.find("\"online_lossy\"") != std::string::npos && text.find("\"lossy_v1\"") != std::string::npos,
          "source names kind and policy");
    check(parse_refx_report(text, back, error) && back.source && back.source->kind == RefxSourceKind::OnlineLossy &&
              back.source->codec_class == RefxCodecClass::Lossy &&
              back.source->grade_policy == RefxGradePolicy::LossyV1,
          "source round trips");
    std::string payload;
    check(build_refx_agent_payload(refx_report_json(online), payload, error), "a sourced report passes the gate");

    RefxReport unpoliced = minimal_report();
    unpoliced.source = RefxSource{RefxSourceKind::OnlineLossy, RefxCodecClass::Lossy, RefxGradePolicy::None};
    check(!write_refx_report(unpoliced, text, error), "online without lossy_v1 is refused");
    unpoliced.source = RefxSource{RefxSourceKind::Local, RefxCodecClass::Unknown, RefxGradePolicy::None};
    check(!write_refx_report(unpoliced, text, error), "unknown codec without lossy_v1 is refused");

    write_refx_report(online, text, error);
    const std::string anchor = "\"grade_policy\": \"lossy_v1\"";
    const std::size_t at = text.find(anchor);
    check(at != std::string::npos, "anchor found");
    if (at == std::string::npos) return;
    for (const char* extra : {"\"url\": \"https://www.youtube.com/watch?v=dQw4w9WgXcQ\"", "\"path\": \"/tmp/a.wav\"",
                              "\"codec\": \"opus\""}) {
        std::string mutated = text;
        mutated.insert(at, std::string(extra) + ", ");
        check(!parse_refx_report(mutated, back, error), extra);
    }
    std::string bad_kind = text;
    bad_kind.replace(bad_kind.find("online_lossy"), 12, "online_video");
    check(!parse_refx_report(bad_kind, back, error), "unknown source kind refused");

    auto v = refx_report_json(online);
    auto src = *v.find("source");
    src.set("url", sonora::json::Value::string("x"));
    v.set("source", std::move(src));
    check(!build_refx_agent_payload(v, payload, error), "the privacy gate refuses url inside source");
}

void test_schema_source() {
    std::ifstream f(REFX_SCHEMA);
    std::stringstream ss;
    ss << f.rdbuf();
    sonora::json::Value schema;
    std::string error;
    check(tonematch_json::parse_root(ss.str(), schema, "schema", error), "schema parses");
    const auto* props = schema.find("properties");
    const auto* source = props ? props->find("source") : nullptr;
    check(source != nullptr, "schema has the source property");
    if (!source) return;
    const auto* add = source->find("additionalProperties");
    check(add && add->is_bool() && !add->as_bool(), "source refuses unknown keys (url, path)");
    const auto* sp = source->find("properties");
    check(sp && sp->members().size() == 3 && sp->find("kind") && sp->find("codec_class") && sp->find("grade_policy"),
          "source has exactly kind, codec_class, grade_policy");
    if (sp)
        for (const auto& m : sp->members()) check(!refx_payload_key_forbidden(m.first), "no forbidden key in source");
    const auto* req = schema.find("required");
    bool optional = req && req->is_array();
    if (req)
        for (const auto& r : req->items()) optional = optional && r.text() != "source";
    check(optional, "source is optional at the root");
}

}  // namespace

int main() {
    test_url_accepted();
    test_url_refused();
    test_online_policy();
    test_gate_creates_nothing_when_refused();
    test_fake_fetcher_stages();
    test_argv();
    test_source_amendment();
    test_schema_source();
    if (g_failures) return 1;
    std::puts("refx online contract: ok");
    return 0;
}
