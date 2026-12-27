// SPDX-License-Identifier: GPL-3.0-or-later
#include "bounce_outcome.h"

#include <QVariantMap>
#include <cmath>

namespace sonora::ui {

namespace {

QString plural(uint32_t n, const char* one, const char* many) {
    return QString::number(n) + QLatin1Char(' ') + QLatin1String(n == 1 ? one : many);
}

// 1340 -> "1 340", as the spec writes a long count.
QString grouped(uint32_t n) {
    QString digits = QString::number(n);
    for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3) digits.insert(i, QLatin1Char(' '));
    return digits;
}

// Hundredths of a dB with one decimal, "-0.0" never.
QString decibels(int32_t hundredths, bool sign = false) {
    const double db = std::lround(hundredths / 10.0) / 10.0;
    const QString text = QString::number(db == 0.0 ? 0.0 : db, 'f', 1);
    return sign && db > 0.0 ? QLatin1Char('+') + text : text;
}

// Under a tenth is what the target reads at the precision shown.
constexpr int32_t kShortWorthSaying = 10;
constexpr int32_t kSilentLufs = -7000;

QString last_component(const QString& path) {
    const int slash = path.lastIndexOf(QLatin1Char('/'));
    return slash < 0 ? path : path.mid(slash + 1);
}

}  // namespace

QString BounceOutcome::kindName(api::BounceDropoutKind kind) {
    switch (kind) {
        case api::BounceDropoutKind::Disk: return QStringLiteral("disk");
        case api::BounceDropoutKind::AudioDevice: return QStringLiteral("audio device");
        case api::BounceDropoutKind::Plugin: return QStringLiteral("plug-in");
        case api::BounceDropoutKind::Tap: return QStringLiteral("recorder buffer");
        case api::BounceDropoutKind::LateCallback: return QStringLiteral("late callback");
    }
    return QStringLiteral("audio");  // a kind this version does not know (bounce_report.h)
}

QString BounceOutcome::kindWhy(api::BounceDropoutKind kind) {
    switch (kind) {
        case api::BounceDropoutKind::Disk: return QStringLiteral("the disk did not keep up");
        case api::BounceDropoutKind::AudioDevice:
            return QStringLiteral("the audio device reported a missed buffer");
        case api::BounceDropoutKind::Plugin:
            return QStringLiteral("a plug-in block came late, was refused or was removed");
        case api::BounceDropoutKind::Tap: return QStringLiteral("the recorder's buffer was full");
        case api::BounceDropoutKind::LateCallback:
            return QStringLiteral("the backend reported a late callback");
    }
    return QStringLiteral("the audio dropped out");
}

// Whole seconds: the engine's frame is a block, not a sample-exact point.
QString BounceOutcome::timeText(uint64_t frame, uint32_t rate) {
    if (rate == 0) return QString::number(frame) + QStringLiteral(" frames");
    const uint64_t s = frame / rate;
    const uint64_t h = s / 3600;
    const uint64_t m = (s / 60) % 60;
    const uint64_t sec = s % 60;
    const auto two = [](uint64_t v) { return QStringLiteral("%1").arg(v, 2, 10, QLatin1Char('0')); };
    return h > 0 ? QString::number(h) + QLatin1Char(':') + two(m) + QLatin1Char(':') + two(sec)
                 : two(m) + QLatin1Char(':') + two(sec);
}

QString BounceOutcome::kindWord() const {
    switch (kind_) {
        case Kind::None: return QString();
        case Kind::Ok: return QStringLiteral("ok");
        case Kind::RelativeOnly: return QStringLiteral("relative");
        case Kind::Dropouts: return QStringLiteral("dropouts");
        case Kind::Stopped: return QStringLiteral("stopped");
        case Kind::Failed: return QStringLiteral("failed");
        case Kind::Cancelled: return QStringLiteral("cancelled");
        case Kind::Stems: return QStringLiteral("stems");
        case Kind::Unreadable: return QStringLiteral("unreadable");
    }
    return QString();
}

QVariantList BounceOutcome::dropouts() const {
    QVariantList out;
    for (const api::BounceDropout& d : dropouts_) {
        QVariantMap m;
        const QString time = timeText(d.frame, rate_);
        m.insert(QStringLiteral("time"), time);
        m.insert(QStringLiteral("word"), kindName(d.kind));
        m.insert(QStringLiteral("text"), time + QLatin1Char(' ') + kindName(d.kind));
        m.insert(QStringLiteral("why"), kindWhy(d.kind));
        m.insert(QStringLiteral("frame"), static_cast<qulonglong>(d.frame));
        out << m;
    }
    return out;
}

QString BounceOutcome::listNote() const {
    if (dropouts_.size() >= count_ || kind_ != Kind::Dropouts) return QString();
    return QStringLiteral("Showing the first %1 of %2 positions.")
        .arg(grouped(static_cast<uint32_t>(dropouts_.size())), grouped(count_));
}

QString BounceOutcome::measureText() const {
    if (!hasFile() || !measure_.present) return QString();
    if (measure_.lufs <= kSilentLufs) return QStringLiteral("Too quiet to measure: the file is silent or nearly so.");
    QString text = decibels(measure_.lufs) + QStringLiteral(" LUFS, true peak ") +
                   decibels(measure_.true_peak) + QStringLiteral(" dBTP");
    if (measure_.gain != 0) {
        text += QStringLiteral(", gain ") + decibels(measure_.gain, true) + QStringLiteral(" dB");
    }
    return text;
}

QString BounceOutcome::shortText() const {
    if (!hasFile() || !measure_.present || measure_.short_by < kShortWorthSaying) return QString();
    return QStringLiteral("Target not reached: %1 dB below %2 LUFS. More gain would take the peaks past "
                          "-1 dBTP; a limiter on the Master gets there.")
        .arg(decibels(measure_.short_by), decibels(measure_.lufs + measure_.short_by));
}

BounceOutcome BounceOutcome::from_event(api::BounceState state, const std::string& text, bool stems,
                                        uint64_t files, uint32_t rate) {
    BounceOutcome o;
    o.rate_ = rate;
    o.files_ = files;
    if (state == api::BounceState::Running) return o;

    api::BounceReport report;
    std::string why;
    const bool readable = api::parse_bounce_report(text, report, why);
    if (!readable) report = api::BounceReport{text.substr(0, text.find('\n')), 0, {}, {}};
    o.relative_ = QString::fromStdString(report.line);
    o.absolute_ = QString::fromStdString(report.absolute_path);
    o.count_ = report.dropout_count;
    o.dropouts_ = report.dropouts;
    o.measure_ = report.measure;
    const QString line = o.relative_;
    const QString noun = stems ? QStringLiteral("Stems") : QStringLiteral("Bounce");

    switch (state) {
        case api::BounceState::Cancelled:
            o.kind_ = Kind::Cancelled;
            o.title_ = noun + QStringLiteral(" cancelled. Nothing was kept.");
            o.notice_ = noun + QStringLiteral(" stopped: ") + line;
            return o;
        case api::BounceState::Failed:
            if (readable && o.count_ > 0 && !o.dropouts_.empty()) {
                o.kind_ = Kind::Stopped;
                o.title_ = QStringLiteral("Bounce stopped at %1: the audio dropped out. Nothing was kept.")
                               .arg(timeText(o.dropouts_.front().frame, rate));
                o.notice_ = o.title_;
                return o;
            }
            o.kind_ = Kind::Failed;
            o.title_ = noun + QStringLiteral(" failed: ") + line;
            o.notice_ = o.title_;
            return o;
        default:
            break;  // Done and FinishedWithDropouts: a file was written
    }

    o.name_ = last_component(o.absolute_.isEmpty() ? o.relative_ : o.absolute_);
    const bool flagged = state == api::BounceState::FinishedWithDropouts || o.count_ > 0;
    if (!readable || (flagged && o.count_ == 0)) {
        // A file whose gaps we cannot count is not called clean.
        o.kind_ = Kind::Unreadable;
        o.title_ = QStringLiteral("Saved, but the bounce report could not be read: the file may have gaps.");
        o.notice_ = QStringLiteral("Bounce finished, but its report could not be read: the file may have gaps.");
        return o;
    }
    if (flagged) {
        o.kind_ = Kind::Dropouts;
        o.title_ = QStringLiteral("Saved with %1: the audio may be cut at these points.")
                       .arg(plural(o.count_, "dropout", "dropouts"));
        o.notice_ = QStringLiteral("Bounce saved with %1: not a clean file.")
                        .arg(plural(o.count_, "dropout", "dropouts"));
        return o;
    }
    if (stems) {
        o.kind_ = Kind::Stems;
        o.title_ = QString::number(files) + QStringLiteral(" files saved in ") + last_component(o.relative_);
        o.notice_ = QStringLiteral("Stems written to folder ") + line + QStringLiteral(" (") +
                    QString::number(files) + QStringLiteral(" files)");
        return o;
    }
    o.kind_ = o.absolute_.isEmpty() ? Kind::RelativeOnly : Kind::Ok;
    o.title_ = QStringLiteral("Saved: ") + o.name_;
    o.notice_ = QStringLiteral("Bounced to ") + line;
    if (!o.shortText().isEmpty()) {
        o.notice_ += QStringLiteral(", %1 dB below the loudness target").arg(decibels(o.measure_.short_by));
    }
    return o;
}

}  // namespace sonora::ui
