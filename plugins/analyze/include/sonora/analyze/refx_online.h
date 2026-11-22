// SPDX-License-Identifier: GPL-3.0-or-later
//
// The online reference seam (ADR-0350): which links are accepted and how
// they are normalised (`normalize_online_url`), whether a download may start
// at all (`online_allowed`, the only door to the process), the fixed argument
// vector of the user's own downloader, and the fetcher interface the UI edge
// implements with a child process. Pure and neutral: no network, no process,
// no platform header here; the process lives in the UI edge module.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace sonora::analyze {

// ---- UrlPolicy -------------------------------------------------------------

inline constexpr std::size_t kOnlineUrlMaxBytes = 2048;
inline constexpr std::size_t kOnlineVideoIdLength = 11;

enum class UrlRefusal {
    None,
    Empty,
    TooLong,
    ControlCharacter,
    Option,         // starts with '-': would be read as a downloader flag
    InsecureScheme, // http://
    BadScheme,      // anything but https://
    BadHost,        // userinfo, port, or a host off the fixed list
    Playlist,       // /playlist or a `list=` parameter
    Channel,        // /channel, /c/, /user/, /@name
    Search,         // /results
    BadPath,
    BadVideoId,
};

struct NormalizedUrl {
    std::string url;       // https://www.youtube.com/watch?v=<id>, nothing else
    std::string video_id;  // the only part a log may show
};

namespace online_detail {

inline bool id_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
}

inline bool is_video_id(std::string_view s) {
    if (s.size() != kOnlineVideoIdLength) return false;
    for (char c : s)
        if (!id_char(c)) return false;
    return true;
}

inline std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}

inline bool starts_with(std::string_view s, std::string_view p) { return s.substr(0, p.size()) == p; }

// Walks `a=b&c=d`; `v` must appear exactly once, `list` never.
inline UrlRefusal read_query(std::string_view q, std::string_view& v_out) {
    int v_count = 0;
    while (!q.empty()) {
        const std::size_t amp = q.find('&');
        const std::string_view pair = q.substr(0, amp);
        q = amp == std::string_view::npos ? std::string_view() : q.substr(amp + 1);
        const std::size_t eq = pair.find('=');
        const std::string_view key = pair.substr(0, eq);
        if (key == "list") return UrlRefusal::Playlist;
        if (key == "v") {
            ++v_count;
            v_out = eq == std::string_view::npos ? std::string_view() : pair.substr(eq + 1);
        }
    }
    return v_count == 1 ? UrlRefusal::None : UrlRefusal::BadVideoId;
}

inline UrlRefusal classify_path(std::string_view path) {
    if (path == "/playlist") return UrlRefusal::Playlist;
    if (path == "/results") return UrlRefusal::Search;
    if (starts_with(path, "/channel/") || starts_with(path, "/c/") || starts_with(path, "/user/") ||
        starts_with(path, "/@"))
        return UrlRefusal::Channel;
    return path == "/watch" ? UrlRefusal::None : UrlRefusal::BadPath;
}

}  // namespace online_detail

// UrlPolicy: one video link in, its canonical form out, or a refusal. Only
// https on youtube.com, www/m/music.youtube.com and youtu.be; everything after
// the id (`t`, `si`, `pp`, tracking, the fragment) is dropped.
inline UrlRefusal normalize_online_url(std::string_view in, NormalizedUrl& out) {
    using namespace online_detail;
    while (!in.empty() && in.front() == ' ') in.remove_prefix(1);
    while (!in.empty() && in.back() == ' ') in.remove_suffix(1);
    if (in.empty()) return UrlRefusal::Empty;
    if (in.size() > kOnlineUrlMaxBytes) return UrlRefusal::TooLong;
    for (char c : in)
        if (static_cast<unsigned char>(c) < 0x21 || c == 0x7f) return UrlRefusal::ControlCharacter;
    if (in.front() == '-') return UrlRefusal::Option;
    const std::string scheme_probe = lower(in.substr(0, 8));
    if (starts_with(scheme_probe, "http://")) return UrlRefusal::InsecureScheme;
    if (scheme_probe != "https://") return UrlRefusal::BadScheme;
    std::string_view rest = in.substr(8);
    rest = rest.substr(0, rest.find('#'));
    const std::size_t host_end = rest.find_first_of("/?");
    const std::string host = lower(rest.substr(0, host_end));
    const std::string_view tail = host_end == std::string_view::npos ? std::string_view() : rest.substr(host_end);
    const std::size_t q = tail.find('?');
    const std::string_view path = tail.substr(0, q);
    const std::string_view query = q == std::string_view::npos ? std::string_view() : tail.substr(q + 1);

    std::string_view id;
    if (host == "youtu.be") {
        std::string_view ignored;
        if (read_query(query, ignored) == UrlRefusal::Playlist) return UrlRefusal::Playlist;
        if (path.size() < 2 || path.find('/', 1) != std::string_view::npos) return UrlRefusal::BadPath;
        id = path.substr(1);
    } else if (host == "youtube.com" || host == "www.youtube.com" || host == "m.youtube.com" ||
               host == "music.youtube.com") {
        const UrlRefusal p = classify_path(path);
        const UrlRefusal qr = read_query(query, id);
        if (qr == UrlRefusal::Playlist || p != UrlRefusal::None) return p != UrlRefusal::None ? p : qr;
        if (qr != UrlRefusal::None) return qr;
    } else {
        return UrlRefusal::BadHost;
    }
    if (!is_video_id(id)) return UrlRefusal::BadVideoId;
    out.video_id = std::string(id);
    out.url = "https://www.youtube.com/watch?v=" + out.video_id;
    return UrlRefusal::None;
}

// ---- OnlinePolicy ----------------------------------------------------------

// The text of the first-use acknowledgement (terms, rights, lossy quality).
// Bump it when that text changes: an older acknowledgement asks again.
inline constexpr int kOnlineAckVersion = 1;

// Preferences `online_references.*` (ADR-0350 §1, plan §3.5); a missing key
// is its default here.
struct OnlinePrefs {
    bool enabled = false;
    int ack_version = 0;
    bool keep_audio = false;
    std::string ytdlp_path;  // overrides PATH; SONORA_YTDLP overrides this
};

enum class OnlineError {
    None,
    Disabled,
    NotAcknowledged,
    ToolMissing,
    ToolTooOld,
    InvalidUrl,
    Unavailable,  // private, removed, region-blocked
    Cancelled,
    ToolFailed,   // exit code + stderr tail, never the URL
};

// The only door to the downloader process: the caller creates none unless
// this says None.
inline OnlineError online_allowed(const OnlinePrefs& prefs, int current_ack = kOnlineAckVersion) {
    if (!prefs.enabled) return OnlineError::Disabled;
    if (prefs.ack_version < current_ack) return OnlineError::NotAcknowledged;
    return OnlineError::None;
}

// The downloader's fixed argument vector (never a shell line): no playlist,
// no user config (it could turn on cookies or a proxy), audio only, output
// in `out_dir`, `--` before the link. Nothing else is ever added: no
// cookies, user agent, referer, headers or `--exec`.
inline std::vector<std::string> online_fetch_argv(const std::string& exe, const std::string& out_dir,
                                                  const NormalizedUrl& url) {
    return {exe,
            "--no-playlist",
            "-f",
            "bestaudio",
            "-x",
            "--audio-format",
            "wav",
            "--ignore-config",
            "--no-write-thumbnail",
            "--no-write-subs",
            "-o",
            out_dir + "/ref.%(ext)s",
            "--progress",
            "--newline",
            "--",
            url.url};
}

// ---- Fetcher seam ----------------------------------------------------------

enum class OnlineStage { Idle, Downloading, Converting, Done, Failed };

struct OnlineStatus {
    OnlineStage stage = OnlineStage::Idle;
    int percent = 0;  // 0..100 within the stage
    OnlineError error = OnlineError::None;
    int exit_code = 0;
    std::string stderr_tail;  // last 200 bytes at most, for ToolFailed
    std::string output_file;  // set at Done, inside the out_dir given to start()
};

inline constexpr std::size_t kOnlineStderrTailBytes = 200;

// One download. The UI edge implements it with a child process in its own
// group; progress is polled, never waited on.
class OnlineFetcher {
public:
    virtual ~OnlineFetcher() = default;
    virtual OnlineError start(const NormalizedUrl& url, const std::string& out_dir) = 0;
    virtual OnlineStatus poll() = 0;
    virtual void cancel() = 0;
};

// Creates the fetcher (the process edge in the app, a fake in tests). Called
// only after online_allowed() said None: see open_online_fetch().
class OnlineFetcherFactory {
public:
    virtual ~OnlineFetcherFactory() = default;
    virtual OnlineFetcher* create() = 0;  // owned by the factory
};

// The whole gate in one call: policy, then the link, then the process.
// Refused at any step, nothing is created.
inline OnlineError open_online_fetch(const OnlinePrefs& prefs, std::string_view link, const std::string& out_dir,
                                     OnlineFetcherFactory& factory, OnlineFetcher*& out,
                                     int current_ack = kOnlineAckVersion) {
    out = nullptr;
    const OnlineError allowed = online_allowed(prefs, current_ack);
    if (allowed != OnlineError::None) return allowed;
    NormalizedUrl url;
    if (normalize_online_url(link, url) != UrlRefusal::None) return OnlineError::InvalidUrl;
    OnlineFetcher* f = factory.create();
    if (!f) return OnlineError::ToolMissing;
    const OnlineError started = f->start(url, out_dir);
    if (started == OnlineError::None) out = f;
    return started;
}

}  // namespace sonora::analyze
