// SPDX-License-Identifier: GPL-3.0-or-later
#include "unused_media_model.h"

namespace sonora::ui {

UnusedMediaModel::UnusedMediaModel(UnusedMediaLink link, QObject* parent)
    : QObject(parent), link_(std::move(link)), rows_(this) {}

QString UnusedMediaModel::status() const {
    if (step_ == Step::Remove) return QStringLiteral("Moving to the session trash…");
    if (step_ == Step::Page) {
        return QStringLiteral("Reading the list: %1 of %2")
            .arg(report_.entries.size())
            .arg(expected_);
    }
    if (step_ == Step::Scan) return QStringLiteral("Looking for unused audio…");
    if (report_.token != 0 && count() == 0) return QStringLiteral("No unused audio was found.");
    return {};
}

QString UnusedMediaModel::totalText() const {
    if (count() == 0) return {};
    return QStringLiteral("%1 of %2 ticked: %3 of %4")
        .arg(rows_.tickedCount())
        .arg(media_files_text(static_cast<uint64_t>(count())),
             media_size_text(rows_.tickedBytes()), media_size_text(report_.total_bytes));
}

QString UnusedMediaModel::overflowText() const {
    QString t;
    if (report_.more > 0) {
        t = QStringLiteral("Not listed and left on disk: %1 more. Scan again after moving these.")
                .arg(media_files_text(report_.more));
    }
    if (report_.unlisted > 0) {
        if (!t.isEmpty()) t += QLatin1Char(' ');
        t += media_files_text(report_.unlisted) +
             QStringLiteral(" with a name that cannot be shown: left on disk, never moved.");
    }
    return t;
}

bool UnusedMediaModel::openDialog() {
    const bool recording = link_.recording && link_.recording();
    if (!available() || recording) {
        if (link_.notice) {
            link_.notice(recording ? QStringLiteral("Remove Unused Audio: stop recording first.")
                                   : QStringLiteral("Remove Unused Audio: this engine cannot do "
                                                    "it."));
        }
        return false;
    }
    open_ = true;
    // A move still running keeps the dialog; its reply fills it.
    if (step_ == Step::Remove) {
        emit changed();
    } else {
        rescan();
    }
    return true;
}

void UnusedMediaModel::clearList() {
    report_ = api::UnusedMediaReport{};
    expected_ = 0;
    rows_.reset({});
}

void UnusedMediaModel::hold(const QString& why, bool also_notice) {
    refusal_ = why;
    if ((also_notice || !open_) && link_.notice) {
        link_.notice(QStringLiteral("Remove Unused Audio: ") + why);
    }
}

void UnusedMediaModel::send(Step step, const char* command, const std::string& argument) {
    pending_ = link_.send ? link_.send(command, argument) : 0;
    step_ = pending_ != 0 ? step : Step::Idle;
    if (pending_ == 0) hold(QStringLiteral("The engine could not be reached."), false);
}

void UnusedMediaModel::rescan() {
    if (step_ == Step::Remove) return;
    refusal_.clear();
    result_.clear();
    clearList();
    send(Step::Scan, api::kCommandScanUnusedMedia, {});
    emit changed();
}

void UnusedMediaModel::close() {
    if (!open_) return;
    open_ = false;
    // A scan or a page is dropped with the dialog; a move is not, and says
    // what it did as a notice.
    if (step_ != Step::Remove) {
        pending_ = 0;
        step_ = Step::Idle;
        clearList();
        refusal_.clear();
        result_.clear();
    }
    emit changed();
}

void UnusedMediaModel::toggle(int row) {
    if (busy()) return;
    rows_.toggle(row);
    emit changed();
}

void UnusedMediaModel::setAll(bool ticked) {
    if (busy()) return;
    rows_.setAll(ticked);
    emit changed();
}

void UnusedMediaModel::moveTicked() {
    if (busy() || report_.token == 0 || rows_.tickedCount() == 0) return;
    refusal_.clear();
    api::UnusedMediaRemove m;
    m.token = report_.token;
    m.ranges = rows_.tickedRanges();
    const std::string fault = api::validate_unused_media_remove(m);
    if (fault.empty()) {
        send(Step::Remove, api::kCommandRemoveUnusedMedia, api::encode_unused_media_remove(m));
    } else {
        hold(QString::fromStdString(fault), false);
    }
    emit changed();
}

void UnusedMediaModel::onReply(const CommandOutcome& r) {
    if (pending_ == 0 || r.seq != pending_) return;
    pending_ = 0;
    if (step_ == Step::Remove) {
        takeRemoved(r);
    } else {
        takePage(r);
    }
    emit changed();
}

void UnusedMediaModel::takePage(const CommandOutcome& r) {
    step_ = Step::Idle;
    if (r.result != DispatchResult::Ok) {
        clearList();
        hold(media_refusal_text(r), false);
        return;
    }
    api::UnusedMediaPage page;
    std::string why;
    bool read = api::decode_unused_media_page(r.message, page, why);
    if (read && page.refusal != api::UnusedMediaRefusal::None) {
        clearList();
        api::UnusedMediaRefusalInfo info;
        info.reason = page.refusal;
        info.file = page.refused_file;
        hold(QString::fromStdString(api::unused_media_refusal_words(info)), false);
        return;
    }
    read = read && api::append_unused_media_page(report_, page, why);
    if (!read) {
        clearList();
        hold(QStringLiteral("The engine's list was not understood: ") + QString::fromStdString(why),
             false);
        return;
    }
    expected_ = page.count;
    if (report_.entries.size() >= expected_) {
        rows_.reset(report_.entries);
        return;
    }
    // A page that adds nothing would be asked for again for ever.
    if (page.entries.empty()) {
        clearList();
        hold(QStringLiteral("The engine's list did not arrive whole. Scan again."), false);
        return;
    }
    api::UnusedMediaPageRequest q;
    q.token = report_.token;
    q.from = report_.entries.size();
    send(Step::Page, api::kCommandUnusedMediaPage, api::encode_unused_media_page_request(q));
}

void UnusedMediaModel::takeRemoved(const CommandOutcome& r) {
    step_ = Step::Idle;
    if (r.result != DispatchResult::Ok) {
        uint32_t why = 0;
        const QString words = media_refusal_text(r, &why);
        const bool part_way = why == static_cast<uint32_t>(api::UnusedMediaRefusal::IoError);
        // A spent or stale token: these rows can no longer be moved.
        if (part_way || why == static_cast<uint32_t>(api::UnusedMediaRefusal::StaleToken)) {
            clearList();
        }
        hold(part_way ? words + QStringLiteral(" Files already moved are in Session Trash.") : words,
             part_way);
        // The engine refuses a stale token when the session or a listed
        // file changed: the list shown is stale too, so it is read again,
        // the notice kept above it.
        if (open_ && why == static_cast<uint32_t>(api::UnusedMediaRefusal::StaleToken)) {
            send(Step::Scan, api::kCommandScanUnusedMedia, {});
        }
        return;
    }
    api::UnusedMediaRemoved done;
    std::string unread;
    clearList();
    if (!api::decode_unused_media_removed(r.message, done, unread)) {
        hold(QStringLiteral("The files were moved, but the engine's answer was not understood. "
                            "Look in Session Trash."),
             true);
        return;
    }
    result_ = QStringLiteral("Moved %1 (%2) to the session trash, batch %3. No disk space is freed "
                             "until the trash is emptied.")
                  .arg(media_files_text(done.files), media_size_text(done.bytes),
                       QString::fromStdString(done.batch));
    if (!open_ && link_.notice) link_.notice(result_);
}

void UnusedMediaModel::reset() {
    open_ = false;
    pending_ = 0;
    step_ = Step::Idle;
    clearList();
    refusal_.clear();
    result_.clear();
    emit changed();
}

void UnusedMediaModel::refreshAvailability() {
    if (!available() && open_) reset();
    emit availabilityChanged();
}

}  // namespace sonora::ui
