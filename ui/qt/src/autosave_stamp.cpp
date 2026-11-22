// SPDX-License-Identifier: GPL-3.0-or-later
#include "autosave_stamp.h"

#include <QDateTime>
#include <QTimer>

namespace sonora::ui {

AutosaveStamp::AutosaveStamp(FileSource file, WrittenMs written_ms, int poll_ms, QObject* parent)
    : QObject(parent), file_(std::move(file)), written_ms_(std::move(written_ms)) {
    if (poll_ms <= 0) return;
    timer_ = new QTimer(this);
    timer_->setInterval(poll_ms);
    connect(timer_, &QTimer::timeout, this, &AutosaveStamp::refresh);
    timer_->start();
}

QString AutosaveStamp::format(uint64_t ms) {
    if (ms == 0) return {};
    return QStringLiteral("saved ") +
           QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(ms)).toString(QStringLiteral("HH:mm"));
}

void AutosaveStamp::set_text(const QString& t) {
    if (t == text_) return;
    text_ = t;
    emit textChanged();
}

void AutosaveStamp::refresh() {
    const QString file = file_();
    if (file.isEmpty()) {
        shown_file_.clear();
        set_text({});
        return;
    }
    const uint64_t written = written_ms_(file);
    if (file != shown_file_) {
        // A session just shown: what is on disk was written before it.
        shown_file_ = file;
        baseline_ms_ = written;
        set_text({});
        return;
    }
    set_text(written > baseline_ms_ ? format(written) : QString());
}

}  // namespace sonora::ui
