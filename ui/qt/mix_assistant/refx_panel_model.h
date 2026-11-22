// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "From reference..." panel of the Mix Assistant window (plan
// ai.reference_fx_analysis sections 1 and 6): pick a local WAV or BWF, run the
// analysis (a stage, a count, Cancel, a failure in words), read the report per
// stem with ADR-0324's grades, and apply it as the style `refx:<tag>` through
// the ordinary plan path, so the result is the visible diff and one undo.
//
// The panel measures nothing and edits nothing. The audio never leaves the
// machine and is never read here: the source runs the analyzer and hands back
// numbers. A refusal the operator must read is a held notice, not the status
// line; it stays until the next action.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <functional>
#include <memory>
#include <string>

#include "online_notice_text.h"
#include "refx_report_view.h"
#include "refx_source.h"

namespace sonora::ui {

class RefxPanelModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool open READ open WRITE setOpen NOTIFY changed)
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY changed)
    // idle | running | report | failed | cancelled
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString unavailableText READ unavailableText NOTIFY changed)
    Q_PROPERTY(QString stageText READ stageText NOTIFY changed)
    Q_PROPERTY(int percent READ percent NOTIFY changed)
    Q_PROPERTY(QVariantList stems READ stems NOTIFY changed)
    Q_PROPERTY(QStringList unreached READ unreached NOTIFY changed)
    Q_PROPERTY(QString referenceLine READ referenceLine NOTIFY changed)
    Q_PROPERTY(QString separationLine READ separationLine NOTIFY changed)
    Q_PROPERTY(bool nonCommercial READ nonCommercial NOTIFY changed)
    // The held notice: stays until the next action, never a 2.5 s line.
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    // "": none, "secondary", "alarm".
    Q_PROPERTY(QString noticeKind READ noticeKind NOTIFY changed)
    Q_PROPERTY(bool canAnalyse READ canAnalyse NOTIFY changed)
    Q_PROPERTY(bool canApply READ canApply NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    // ADR-0350: the report came from a lossy online source. The badge and the
    // warning sit beside the notes, not only in the first-use notice.
    Q_PROPERTY(bool lossySource READ lossySource NOTIFY changed)
    Q_PROPERTY(QString lossyBadge READ lossyBadge CONSTANT)
    Q_PROPERTY(QString lossyWarning READ lossyWarning CONSTANT)
    // Where the audio came from, for this panel only; never in the report.
    Q_PROPERTY(QString originLine READ originLine NOTIFY changed)

public:
    struct Hooks {
        // Hands the registered style to the planner and asks for a plan.
        // False, with `said`, when no plan could be requested.
        std::function<bool(const std::string& tag, std::string& said)> use_style;
    };

    RefxPanelModel(Hooks hooks, std::unique_ptr<RefxSource> source, QObject* parent = nullptr);

    Q_INVOKABLE void analyse();
    // Cancels a run in flight; otherwise nothing.
    // The same run on a file the online fetch produced: the report is graded
    // as a lossy source. A path chosen by hand always runs as local.
    void analyse_online(const QString& path);
    void setOriginLine(const QString& line);
    std::string report_sha256() const { return view_.reference_sha256.toStdString(); }
    bool has_report() const { return has_report_; }
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void apply();
    Q_INVOKABLE void dismissNotice();
    // One step of the run: the interface's timer calls it; tests call it directly.
    Q_INVOKABLE void poll();
    // A new session: forgets the report, the applied style and the notice.
    Q_INVOKABLE void reset();

    bool open() const { return open_; }
    void setOpen(bool on);
    QString path() const { return path_; }
    void setPath(const QString& p);
    QString state() const;
    bool available() const;
    QString unavailableText() const;
    QString stageText() const;
    int percent() const { return percent_; }
    QVariantList stems() const { return stems_; }
    QStringList unreached() const { return view_.unreached; }
    QString referenceLine() const { return view_.reference_line; }
    QString separationLine() const;
    bool nonCommercial() const { return view_.non_commercial; }
    QString notice() const { return notice_; }
    QString noticeKind() const { return notice_kind_; }
    bool canAnalyse() const { return !running_ && available() && !path_.trimmed().isEmpty(); }
    bool canApply() const { return !running_ && has_report_; }
    bool running() const { return running_; }
    bool lossySource() const { return has_report_ && (online_lossy_ || view_.lossy_source); }
    static QString lossyBadge() { return QString::fromUtf8(kLossyBadge.data(), int(kLossyBadge.size())); }
    static QString lossyWarning() { return QString::fromUtf8(kLossyWarning.data(), int(kLossyWarning.size())); }
    QString originLine() const { return origin_line_; }

signals:
    void changed();

private:
    enum class End { None, Report, Failed, Cancelled };
    void finish(const RefxOutcome& out);
    void hold(const QString& text, const char* kind);
    void clear_result();
    void begin();

    Hooks hooks_;
    std::unique_ptr<RefxSource> source_;
    QTimer timer_;
    bool open_ = false;
    QString path_;
    bool running_ = false;
    bool has_report_ = false;
    bool pending_online_ = false;
    bool online_lossy_ = false;
    QString origin_line_;
    End end_ = End::None;
    RefxProgress progress_;
    int percent_ = -1;
    std::string report_json_;
    RefxReportView view_;
    QVariantList stems_;
    QString notice_;
    QString notice_kind_;
};

}  // namespace sonora::ui
