// SPDX-License-Identifier: GPL-3.0-or-later
//
// Online references in the Mix Assistant (ADR-0350, plan sections 1, 3.4, 3.5
// and 6): the preference and its first-use notice, and the link line of the
// "From reference..." panel. One link, validated locally by UrlPolicy, run
// through the OnlineFetcher seam, then the downloaded file goes to the panel's
// ordinary analysis, graded as a lossy source.
//
// Off, nothing happens: the gate `open_online_fetch` is the only way to a
// process, and it is asked before anything is created. The note of origin
// goes to the local library (ReferencesStore) and to the panel's own line,
// never into the report, the agent, a preset or git. The audio is deleted
// when the run ends unless "keep the audio" is on. Everything is polled; no
// clock is read here except through the injected `now`.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "online_refs_prefs.h"
#include "online_notice_text.h"
#include "references_store.h"
#include "refx_panel_model.h"
#include "sonora/analyze/refx_online.h"

namespace sonora::ui {

// A WAV past this is refused before it is analysed: the plan's limit (Q8, 20 min
// or 200 MB), the same number as kTooLargeRefusal in ui_refx_online. The edge that runs the downloader should also stop the download
// at the same size; this is the UI's own backstop.
inline constexpr std::uint64_t kOnlineMaxAudioBytes = 200ull * 1024 * 1024;

// What the model needs from the machine, so a test uses none of it.
struct OnlineRefsEnv {
    // A fresh private (0700) scratch folder; "" when it cannot be made.
    std::function<std::string()> make_dir;
    std::function<void(const std::string&)> remove_dir;
    std::function<std::uint64_t(const std::string&)> file_size;
    std::function<std::string()> now_utc;      // "2026-11-22T19:00:00Z"
    std::function<std::string()> today_local;  // "2026-11-22"
    // "yt-dlp <version>" of the tool that ran; "yt-dlp" when unknown.
    std::function<std::string()> tool_version;
    // Removes the scratch folders a run that died left behind.
    std::function<void()> sweep;
};

class OnlineRefModel : public QObject {
    Q_OBJECT
    // --- Preferences > Assistant ---
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(bool keepAudio READ keepAudio WRITE setKeepAudio NOTIFY changed)
    Q_PROPERTY(QString ytdlpPath READ ytdlpPath WRITE setYtdlpPath NOTIFY changed)
    // The first-use notice: open while the operator has to answer it.
    Q_PROPERTY(bool askingAck READ askingAck NOTIFY changed)
    Q_PROPERTY(QString noticeTitle READ noticeTitle CONSTANT)
    Q_PROPERTY(QStringList noticePoints READ noticePoints CONSTANT)
    Q_PROPERTY(QString acceptLabel READ acceptLabel CONSTANT)
    Q_PROPERTY(QString declineLabel READ declineLabel CONSTANT)
    Q_PROPERTY(QString ackLine READ ackLine NOTIFY changed)
    // --- the link line of the panel ---
    Q_PROPERTY(QString link READ link WRITE setLink NOTIFY changed)
    // off | idle | downloading | converting | analysing | failed | cancelled
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(bool linkEnabled READ linkEnabled NOTIFY changed)
    Q_PROPERTY(QString linkHint READ linkHint NOTIFY changed)
    Q_PROPERTY(bool canFetch READ canFetch NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString stageText READ stageText NOTIFY changed)
    Q_PROPERTY(int percent READ percent NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QString noticeKind READ noticeKind NOTIFY changed)

public:
    // `factory` null: this build has no downloader bound; the line says so.
    OnlineRefModel(OnlineRefsPrefsStore& prefs, analyze::OnlineFetcherFactory* factory,
                   ReferencesStore& library, RefxPanelModel& panel, OnlineRefsEnv env,
                   QObject* parent = nullptr);

    bool enabled() const;
    // Turning it on without a current acknowledgement opens the notice and
    // leaves it off until the operator accepts.
    void setEnabled(bool on);
    bool keepAudio() const { return prefs_.keep_audio(); }
    void setKeepAudio(bool on);
    QString ytdlpPath() const { return QString::fromStdString(prefs_.ytdlp_path()); }
    void setYtdlpPath(const QString& path);
    bool askingAck() const { return asking_; }
    static QString noticeTitle();
    static QStringList noticePoints();
    static QString acceptLabel();
    static QString declineLabel();
    QString ackLine() const;

    QString link() const { return link_; }
    void setLink(const QString& text);
    QString state() const;
    bool linkEnabled() const;
    QString linkHint() const;
    bool canFetch() const;
    bool busy() const { return fetcher_ != nullptr || panel_.running(); }
    QString stageText() const;
    int percent() const { return percent_; }
    QString notice() const { return notice_; }
    QString noticeKind() const { return notice_kind_; }

    Q_INVOKABLE void confirmAck();
    Q_INVOKABLE void declineAck();
    Q_INVOKABLE void fetch();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void dismissNotice();
    // Forgets the origin note of the report on screen (and its library entry).
    Q_INVOKABLE void forgetOrigin();
    // One step: the timer calls it; tests call it directly.
    Q_INVOKABLE void poll();
    // A new session: no link, no notice, nothing running. The preference stays.
    Q_INVOKABLE void reset();
    // The scratch folder of an earlier run that died (app start).
    void clean_leftovers();

signals:
    void changed();

private slots:
    void on_panel_changed();

private:
    void hold(const QString& text, const char* kind);
    void end_fetch(const analyze::OnlineStatus& st);
    void fail_with(analyze::OnlineError e, const analyze::OnlineStatus& st);
    // `force`: a partial or refused download goes even when the audio is kept.
    void drop_dir(bool force = false);
    void finish_analysis();
    static QString refusal_text(analyze::UrlRefusal r);

    OnlineRefsPrefsStore& prefs_;
    analyze::OnlineFetcherFactory* factory_;
    ReferencesStore& library_;
    RefxPanelModel& panel_;
    OnlineRefsEnv env_;
    QTimer timer_;
    analyze::OnlineFetcher* fetcher_ = nullptr;
    analyze::NormalizedUrl url_;
    std::string dir_;
    std::string fetched_at_;
    QString link_;
    QString state_ = QStringLiteral("idle");
    bool asking_ = false;
    bool analysing_ = false;
    bool seen_panel_run_ = false;
    int stage_ = 0;  // 0 downloading, 1 converting
    int percent_ = -1;
    std::string note_sha_;
    QString notice_;
    QString notice_kind_;
};

}  // namespace sonora::ui
