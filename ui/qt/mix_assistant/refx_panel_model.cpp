// SPDX-License-Identifier: GPL-3.0-or-later
#include "refx_panel_model.h"

#include <QFileInfo>

namespace sonora::ui {
namespace {

// The timer only drives poll(); it is never what a state depends on.
constexpr int kPollMs = 200;

bool readable_extension(const QString& path) {
    const QString ext = QFileInfo(path.trimmed()).suffix().toLower();
    return ext == QLatin1String("wav") || ext == QLatin1String("bwf");
}

}  // namespace

RefxPanelModel::RefxPanelModel(Hooks hooks, std::unique_ptr<RefxSource> source, QObject* parent)
    : QObject(parent), hooks_(std::move(hooks)), source_(std::move(source)) {
    timer_.setInterval(kPollMs);
    connect(&timer_, &QTimer::timeout, this, &RefxPanelModel::poll);
}

void RefxPanelModel::setOpen(bool on) {
    if (on == open_) return;
    open_ = on;
    emit changed();
}

void RefxPanelModel::setPath(const QString& p) {
    if (p == path_ || running_) return;
    path_ = p;
    emit changed();
}

QString RefxPanelModel::state() const {
    if (running_) return QStringLiteral("running");
    if (has_report_) return QStringLiteral("report");
    if (end_ == End::Failed) return QStringLiteral("failed");
    if (end_ == End::Cancelled) return QStringLiteral("cancelled");
    return QStringLiteral("idle");
}

bool RefxPanelModel::available() const {
    std::string why;
    return source_->available(why);
}

QString RefxPanelModel::unavailableText() const {
    std::string why;
    return source_->available(why) ? QString() : QString::fromStdString(why);
}

QString RefxPanelModel::stageText() const {
    switch (progress_.stage) {
        case RefxProgress::Stage::Starting: return QStringLiteral("Starting");
        case RefxProgress::Stage::Separating: return QStringLiteral("Separating");
        case RefxProgress::Stage::Measuring: return QStringLiteral("Measuring");
        case RefxProgress::Stage::Matching: return QStringLiteral("Matching");
    }
    return {};
}

QString RefxPanelModel::separationLine() const {
    if (view_.separation_model.isEmpty()) return QStringLiteral("Classical separation");
    return QStringLiteral("Separated with %1").arg(view_.separation_model);
}

void RefxPanelModel::hold(const QString& text, const char* kind) {
    notice_ = text;
    notice_kind_ = QLatin1String(kind);
}

void RefxPanelModel::clear_result() {
    has_report_ = false;
    end_ = End::None;
    report_json_.clear();
    view_ = RefxReportView{};
    stems_.clear();
    percent_ = -1;
    progress_ = RefxProgress{};
    online_lossy_ = false;
    origin_line_.clear();
}

void RefxPanelModel::analyse() {
    pending_online_ = false;
    begin();
}

void RefxPanelModel::analyse_online(const QString& path) {
    if (running_) return;
    path_ = path;
    pending_online_ = true;
    begin();
}

void RefxPanelModel::setOriginLine(const QString& line) {
    if (line == origin_line_) return;
    origin_line_ = line;
    emit changed();
}

void RefxPanelModel::begin() {
    if (running_) return;
    std::string why;
    if (!source_->available(why)) {
        hold(QString::fromStdString(why), "alarm");
        emit changed();
        return;
    }
    if (path_.trimmed().isEmpty() || !readable_extension(path_)) {
        hold(QStringLiteral("Choose a WAV or BWF file. Convert other formats first."), "alarm");
        emit changed();
        return;
    }
    clear_result();
    online_lossy_ = pending_online_;
    notice_.clear();
    notice_kind_.clear();
    std::string error;
    source_->set_online(online_lossy_);
    if (!source_->start(path_.trimmed().toStdString(), error)) {
        end_ = End::Failed;
        hold(QString::fromStdString(error), "alarm");
        emit changed();
        return;
    }
    running_ = true;
    timer_.start();
    emit changed();
}

void RefxPanelModel::cancel() {
    if (!running_) return;
    source_->cancel();
    poll();
}

void RefxPanelModel::poll() {
    if (!running_) return;
    RefxProgress progress;
    RefxOutcome out;
    if (!source_->poll(progress, out)) {
        progress_ = progress;
        percent_ = progress.percent;
        emit changed();
        return;
    }
    finish(out);
}

void RefxPanelModel::finish(const RefxOutcome& out) {
    running_ = false;
    timer_.stop();
    percent_ = -1;
    if (out.kind == RefxOutcome::Kind::Cancelled) {
        end_ = End::Cancelled;
        hold(QStringLiteral("The analysis was cancelled. Nothing was changed."), "secondary");
    } else if (out.kind == RefxOutcome::Kind::Failed) {
        end_ = End::Failed;
        hold(out.message.empty() ? QStringLiteral("The analysis failed without a message.")
                                 : QString::fromStdString(out.message),
             "alarm");
    } else {
        QString error;
        RefxReportView view;
        if (!parse_refx_view(QByteArray::fromStdString(out.report_json), view, error)) {
            end_ = End::Failed;
            hold(error, "alarm");
        } else {
            view_ = view;
            stems_ = refx_stems_variant(view);
            report_json_ = out.report_json;
            has_report_ = true;
            end_ = End::Report;
        }
    }
    emit changed();
}

void RefxPanelModel::apply() {
    if (!canApply()) return;
    std::string tag;
    std::string error;
    if (!source_->register_style(report_json_, tag, error)) {
        hold(QStringLiteral("The style was not registered: ") + QString::fromStdString(error), "alarm");
        emit changed();
        return;
    }
    std::string said;
    if (!hooks_.use_style || !hooks_.use_style(tag, said)) {
        hold(QStringLiteral("Style refx:%1 is registered but no plan was asked for: %2")
                 .arg(QString::fromStdString(tag), QString::fromStdString(said)),
             "alarm");
        emit changed();
        return;
    }
    hold(QStringLiteral("Style refx:%1 sent to the planner. The steps appear below; "
                        "Apply there is one undo.")
             .arg(QString::fromStdString(tag)),
         "secondary");
    emit changed();
}

void RefxPanelModel::dismissNotice() {
    notice_.clear();
    notice_kind_.clear();
    emit changed();
}

void RefxPanelModel::reset() {
    if (running_) source_->cancel();
    running_ = false;
    timer_.stop();
    clear_result();
    notice_.clear();
    notice_kind_.clear();
    emit changed();
}

}  // namespace sonora::ui
