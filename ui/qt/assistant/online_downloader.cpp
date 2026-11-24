// SPDX-License-Identifier: GPL-3.0-or-later
#include "online_downloader.h"

#include "assistant_hookup.h"
#include "online_ref_model.h"

namespace sonora::ui {

namespace rfo = ui_refx_online;

rfo::FetcherOptions default_fetcher_options() {
    rfo::FetcherOptions o;
    o.max_bytes = static_cast<long long>(kOnlineMaxAudioBytes);
    o.max_duration_s = rfo::kOnlineMaxDurationS;
    return o;
}

OnlineDownloader::OnlineDownloader(const OnlineRefsPrefsStore& prefs, rfo::FetcherOptions options,
                                   int probe_max_polls)
    : prefs_(prefs), options_(std::move(options)), probe_max_polls_(probe_max_polls) {}

OnlineDownloader::~OnlineDownloader() = default;

analyze::OnlineFetcher* OnlineDownloader::create() {
    analyze::OnlinePrefs p;
    p.enabled = prefs_.enabled();
    p.ack_version = prefs_.ack_version();
    p.keep_audio = prefs_.keep_audio();
    p.ytdlp_path = prefs_.ytdlp_path();
    // open_online_fetch() already asked; asked again so no other caller can
    // start the downloader with the preference off.
    if (analyze::online_allowed(p) != analyze::OnlineError::None) return nullptr;
    std::string exe, why;
    if (rfo::resolve_ytdlp(rfo::tool_lookup_from_environment(p), exe, why) != analyze::OnlineError::None)
        return nullptr;
    fetcher_ = std::make_unique<rfo::ProcessOnlineFetcher>(exe, options_);
    ++created_;
    // The version is read beside the download and asked for only when the
    // analysis ends, long after `--version` has returned; never waited on.
    probe_ = std::make_unique<rfo::ToolProbe>(probe_max_polls_);
    std::string error;
    if (!probe_dir_.isValid() || !probe_->start(exe, probe_dir_.path().toStdString(), error)) probe_.reset();
    return fetcher_.get();
}

std::string OnlineDownloader::tool_version() {
    if (!probe_) return "yt-dlp";
    const rfo::ToolProbe::State s = probe_->poll();
    if (s == rfo::ToolProbe::State::Ok || s == rfo::ToolProbe::State::TooOld) return "yt-dlp " + probe_->version();
    return "yt-dlp";
}

void bind_online_downloader(AssistantDeps& deps, OnlineDownloader& downloader) {
    deps.online_factory = &downloader;
    deps.online_env.tool_version = [&downloader] { return downloader.tool_version(); };
}

}  // namespace sonora::ui
