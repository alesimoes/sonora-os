// SPDX-License-Identifier: GPL-3.0-or-later
#include "online_ref_model.h"

namespace sonora::ui {
namespace {

constexpr int kPollMs = 200;

QString from_view(std::string_view v) { return QString::fromUtf8(v.data(), int(v.size())); }
QString qs(const std::string& s) { return QString::fromStdString(s); }

}  // namespace

OnlineRefModel::OnlineRefModel(OnlineRefsPrefsStore& prefs, analyze::OnlineFetcherFactory* factory,
                               ReferencesStore& library, RefxPanelModel& panel, OnlineRefsEnv env,
                               QObject* parent)
    : QObject(parent), prefs_(prefs), factory_(factory), library_(library), panel_(panel), env_(std::move(env)) {
    timer_.setInterval(kPollMs);
    connect(&timer_, &QTimer::timeout, this, &OnlineRefModel::poll);
    connect(&panel_, &RefxPanelModel::changed, this, &OnlineRefModel::on_panel_changed);
}

QString OnlineRefModel::noticeTitle() { return from_view(kOnlineNoticeTitle); }
QStringList OnlineRefModel::noticePoints() {
    QStringList out;
    for (std::string_view p : kOnlineNoticePoints) out << from_view(p);
    return out;
}
QString OnlineRefModel::acceptLabel() { return from_view(kOnlineNoticeAccept); }
QString OnlineRefModel::declineLabel() { return from_view(kOnlineNoticeDecline); }

bool OnlineRefModel::enabled() const {
    // An acknowledgement of an older text does not count: it asks again.
    return analyze::online_allowed(online_prefs_of(prefs_)) == analyze::OnlineError::None;
}

QString OnlineRefModel::ackLine() const {
    if (!enabled() || prefs_.ack_date().empty()) return {};
    return QStringLiteral("Notice accepted on %1.").arg(qs(prefs_.ack_date()));
}

void OnlineRefModel::setEnabled(bool on) {
    if (on == enabled()) return;
    if (!on) {
        if (busy()) cancel();
        prefs_.set_enabled(false);
    } else if (prefs_.ack_version() < analyze::kOnlineAckVersion) {
        asking_ = true;  // stays off until the operator accepts
    } else {
        prefs_.set_enabled(true);
    }
    emit changed();
}

void OnlineRefModel::confirmAck() {
    if (!asking_) return;
    asking_ = false;
    prefs_.set_ack(analyze::kOnlineAckVersion, env_.today_local ? env_.today_local() : std::string("unknown"));
    prefs_.set_enabled(true);
    emit changed();
}

void OnlineRefModel::declineAck() {
    asking_ = false;
    emit changed();
}

void OnlineRefModel::setKeepAudio(bool on) {
    prefs_.set_keep_audio(on);
    emit changed();
}

void OnlineRefModel::setYtdlpPath(const QString& path) {
    prefs_.set_ytdlp_path(path.trimmed().toStdString());
    emit changed();
}

void OnlineRefModel::setLink(const QString& text) {
    if (text == link_ || busy()) return;
    link_ = text;
    emit changed();
}

QString OnlineRefModel::state() const {
    if (!enabled()) return QStringLiteral("off");
    if (fetcher_) return stage_ == 0 ? QStringLiteral("downloading") : QStringLiteral("converting");
    if (analysing_) return QStringLiteral("analysing");
    return state_;
}

bool OnlineRefModel::linkEnabled() const { return factory_ && enabled(); }

QString OnlineRefModel::linkHint() const {
    if (!enabled()) return QStringLiteral("Turn on online references in Preferences > Assistant.");
    if (!factory_)
        return QStringLiteral("Online references need the downloader, which is not installed in this build.");
    return {};
}

bool OnlineRefModel::canFetch() const { return linkEnabled() && !busy() && !link_.trimmed().isEmpty(); }

QString OnlineRefModel::stageText() const {
    if (!fetcher_) return {};
    return stage_ == 0 ? QStringLiteral("Downloading") : QStringLiteral("Converting");
}

void OnlineRefModel::hold(const QString& text, const char* kind) {
    notice_ = text;
    notice_kind_ = QLatin1String(kind);
}

void OnlineRefModel::dismissNotice() {
    notice_.clear();
    notice_kind_.clear();
    emit changed();
}

QString OnlineRefModel::refusal_text(analyze::UrlRefusal r) {
    using R = analyze::UrlRefusal;
    switch (r) {
        case R::Empty: return QStringLiteral("Paste one video link.");
        case R::TooLong: return QStringLiteral("That link is too long to be a video link.");
        case R::ControlCharacter: return QStringLiteral("That text has spaces or control characters: paste a single link.");
        case R::Option: return QStringLiteral("That is not a link.");
        case R::InsecureScheme: return QStringLiteral("Only https links are accepted.");
        case R::BadScheme: return QStringLiteral("That is not an https link.");
        case R::BadHost: return QStringLiteral("Only links to youtube.com, music.youtube.com and youtu.be are accepted.");
        case R::Playlist: return QStringLiteral("That is a playlist. Paste the link of one video.");
        case R::Channel: return QStringLiteral("That is a channel. Paste the link of one video.");
        case R::Search: return QStringLiteral("That is a search page. Paste the link of one video.");
        case R::BadPath:
        case R::BadVideoId: return QStringLiteral("That is not the link of one video.");
        case R::None: break;
    }
    return {};
}

void OnlineRefModel::fetch() {
    if (busy()) return;
    notice_.clear();
    notice_kind_.clear();
    state_ = QStringLiteral("idle");
    if (!factory_ || !enabled()) {
        hold(linkHint(), "alarm");
        emit changed();
        return;
    }
    analyze::NormalizedUrl url;
    const analyze::UrlRefusal refusal = analyze::normalize_online_url(link_.toStdString(), url);
    if (refusal != analyze::UrlRefusal::None) {
        hold(refusal_text(refusal), "alarm");
        emit changed();
        return;
    }
    dir_ = env_.make_dir ? env_.make_dir() : std::string();
    if (dir_.empty()) {
        hold(QStringLiteral("A private working folder could not be made. Nothing was downloaded."), "alarm");
        emit changed();
        return;
    }
    analyze::OnlineFetcher* out = nullptr;
    const analyze::OnlineError e =
        analyze::open_online_fetch(online_prefs_of(prefs_), link_.toStdString(), dir_, *factory_, out);
    if (e != analyze::OnlineError::None || !out) {
        fail_with(e, {});
        return;
    }
    fetcher_ = out;
    url_ = url;
    stage_ = 0;
    percent_ = 0;
    timer_.start();
    emit changed();
}

void OnlineRefModel::fail_with(analyze::OnlineError e, const analyze::OnlineStatus& st) {
    using E = analyze::OnlineError;
    fetcher_ = nullptr;
    timer_.stop();
    percent_ = -1;
    drop_dir(true);
    state_ = e == E::Cancelled ? QStringLiteral("cancelled") : QStringLiteral("failed");
    switch (e) {
        case E::Cancelled: hold(QStringLiteral("Cancelled. Nothing was kept."), "secondary"); break;
        case E::ToolMissing:
            hold(QStringLiteral("Downloader not installed. Install with: sudo apt install yt-dlp ffmpeg "
                                "(or set its path in Preferences > Assistant)."),
                 "alarm");
            break;
        case E::ToolTooOld:
            hold(QStringLiteral("The downloader is too old. Update with: sudo apt install --only-upgrade yt-dlp "
                                "(or yt-dlp -U)."),
                 "alarm");
            break;
        case E::Unavailable:
            hold(QStringLiteral("The video is private, removed or not available in your region."), "alarm");
            break;
        case E::ToolFailed:
            hold(QStringLiteral("The downloader failed (exit %1). %2 Update with: sudo apt install --only-upgrade "
                                "yt-dlp (or yt-dlp -U).")
                     .arg(st.exit_code)
                     .arg(qs(st.stderr_tail)),
                 "alarm");
            break;
        case E::Disabled:
        case E::NotAcknowledged:
            hold(QStringLiteral("Online references are off until the notice in Preferences > Assistant is accepted."),
                 "alarm");
            break;
        case E::InvalidUrl: hold(QStringLiteral("That is not the link of one video."), "alarm"); break;
        case E::None: break;
    }
    emit changed();
}

void OnlineRefModel::poll() {
    if (!fetcher_) return;
    const analyze::OnlineStatus st = fetcher_->poll();
    if (st.stage == analyze::OnlineStage::Failed) {
        fail_with(st.error == analyze::OnlineError::None ? analyze::OnlineError::ToolFailed : st.error, st);
        return;
    }
    if (st.stage != analyze::OnlineStage::Done) {
        stage_ = st.stage == analyze::OnlineStage::Converting ? 1 : 0;
        percent_ = st.percent;
        emit changed();
        return;
    }
    fetcher_ = nullptr;
    timer_.stop();
    percent_ = -1;
    const std::uint64_t bytes = env_.file_size ? env_.file_size(st.output_file) : 0;
    if (bytes > kOnlineMaxAudioBytes) {
        drop_dir(true);
        state_ = QStringLiteral("failed");
        hold(QStringLiteral("The downloaded audio is too large (%1 MB; the limit is %2 MB). Nothing was analysed.")
                 .arg(bytes / (1024 * 1024)).arg(kOnlineMaxAudioBytes / (1024 * 1024)),
             "alarm");
        emit changed();
        return;
    }
    fetched_at_ = env_.now_utc ? env_.now_utc() : std::string();
    analysing_ = true;
    panel_.analyse_online(qs(st.output_file));
    emit changed();
}

void OnlineRefModel::cancel() {
    if (fetcher_) {
        fetcher_->cancel();
        poll();
    } else if (analysing_) {
        panel_.cancel();
    }
}

void OnlineRefModel::on_panel_changed() {
    if (analysing_ && !panel_.running()) finish_analysis();
}

void OnlineRefModel::finish_analysis() {
    analysing_ = false;
    state_ = QStringLiteral("idle");
    if (panel_.has_report()) {
        OriginNote note{panel_.report_sha256(), url_.url, fetched_at_,
                        env_.tool_version ? env_.tool_version() : std::string("yt-dlp")};
        std::string error;
        if (library_.put(note, error)) {
            note_sha_ = note.report_sha256;
            panel_.setOriginLine(QStringLiteral("Source: %1, fetched %2, %3")
                                     .arg(qs(note.url), qs(note.fetched_at), qs(note.tool)));
        } else {
            hold(QStringLiteral("The note of origin could not be saved: ") + qs(error), "alarm");
        }
    }
    drop_dir();
    emit changed();
}

void OnlineRefModel::drop_dir(bool force) {
    if (dir_.empty()) return;
    if ((force || !prefs_.keep_audio()) && env_.remove_dir) env_.remove_dir(dir_);
    dir_.clear();
}

void OnlineRefModel::forgetOrigin() {
    if (panel_.originLine().isEmpty()) return;
    std::string error;
    if (!library_.remove(note_sha_, error)) {
        hold(QStringLiteral("The note of origin could not be removed: ") + qs(error), "alarm");
        emit changed();
        return;
    }
    note_sha_.clear();
    panel_.setOriginLine(QString());
}

void OnlineRefModel::reset() {
    if (fetcher_) fetcher_->cancel();
    fetcher_ = nullptr;
    timer_.stop();
    analysing_ = false;
    drop_dir(true);
    link_.clear();
    notice_.clear();
    notice_kind_.clear();
    state_ = QStringLiteral("idle");
    percent_ = -1;
    asking_ = false;
    emit changed();
}

void OnlineRefModel::clean_leftovers() {
    if (env_.sweep) env_.sweep();
}

}  // namespace sonora::ui
