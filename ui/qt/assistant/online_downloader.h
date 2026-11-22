// SPDX-License-Identifier: GPL-3.0-or-later
//
// The app's binding of online references (ADR-0350) to the user's own
// downloader: the fetcher factory the Mix Assistant panel holds, resolving
// yt-dlp from SONORA_YTDLP, then Preferences > Assistant, then PATH, each
// time a link is fetched (the path may change while the app runs). Nothing
// is spawned unless the preference is on and its notice accepted.
#pragma once

#include <QTemporaryDir>
#include <memory>
#include <string>

#include "online_refs_prefs.h"
#include "sonora/analyze/refx_online.h"
#include "sonora/ui_refx_online/online_tool.h"
#include "sonora/ui_refx_online/process_online_fetcher.h"

namespace sonora::ui {

struct AssistantDeps;

// The download stops at the size the panel accepts and at 20 minutes of audio.
ui_refx_online::FetcherOptions default_fetcher_options();

class OnlineDownloader final : public analyze::OnlineFetcherFactory {
public:
    explicit OnlineDownloader(const OnlineRefsPrefsStore& prefs,
                              ui_refx_online::FetcherOptions options = default_fetcher_options(),
                              int probe_max_polls = ui_refx_online::kProbeMaxPolls);
    ~OnlineDownloader() override;

    analyze::OnlineFetcher* create() override;
    // "yt-dlp <version>" of the tool the last fetch ran; "yt-dlp" when unknown.
    std::string tool_version();
    // Tests: how many downloader processes were asked for.
    int created() const { return created_; }

private:
    const OnlineRefsPrefsStore& prefs_;
    ui_refx_online::FetcherOptions options_;
    int probe_max_polls_;
    std::unique_ptr<ui_refx_online::ProcessOnlineFetcher> fetcher_;
    std::unique_ptr<ui_refx_online::ToolProbe> probe_;
    QTemporaryDir probe_dir_;
    int created_ = 0;
};

// Points `deps` at `downloader` (which outlives the AssistantUi built from
// them) and fills the tool's version for the note of origin.
void bind_online_downloader(AssistantDeps& deps, OnlineDownloader& downloader);

}  // namespace sonora::ui
