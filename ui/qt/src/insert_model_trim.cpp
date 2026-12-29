// SPDX-License-Identifier: GPL-3.0-or-later
//
// The trim faceplate's side of the insert model (ADR-0345): its view, the
// saturation history that feeds the warning, and the target file. The
// panel never decides a file is set: it asks the engine and shows what the
// engine answered.
#include <QString>
#include <QUrl>

#include <chrono>

#include "insert_model.h"
#include "session_model.h"
#include "trim_learn.h"
#include "trim_view.h"

namespace sonora::ui {

namespace {

uint64_t steady_ns() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

}  // namespace

void InsertModel::resetTrimHistory() {
    trim_history_.reset();
    trim_history_insert_ = kNoId;
}

void InsertModel::refreshTrim(bool push) {
    const api::PluginInfo* p = panel_insert_ == kNoId ? nullptr : ctl_.plugin_of(panel_insert_);
    QVariantMap view;
    if (p != nullptr && trim_layout_usable(*p)) {
        if (trim_history_insert_ != panel_insert_) {
            trim_history_.reset();
            trim_history_insert_ = panel_insert_;
        }
        const TrimValueOf of = [this](const api::PluginParam& each) { return valueOf(each); };
        const uint64_t now = now_ns_ ? now_ns_() : steady_ns();
        const api::PluginTelemetry* frame = ctl_.telemetry(panel_insert_, now);
        if (push && frame != nullptr) trim_push_history(*p, of, *frame, trim_history_);
        if (trim_files_) trim_files_->request(panel_insert_);
        TrimInputs in;
        in.value_of = of;
        in.frame = frame;
        in.history = &trim_history_;
        in.track_name = ctl_.strip_name(panel_track_);
        if (trim_files_) {
            in.file = trim_files_->slot(panel_insert_, p->layout.trim.target_slot);
            in.file_busy = trim_files_->busy(panel_insert_);
            in.file_error = trim_files_->error(panel_insert_);
        }
        view = trim_view(*p, in);
    } else if (trim_history_insert_ != kNoId) {
        resetTrimHistory();
    }
    if (view == panel_trim_) return;
    panel_trim_ = view;
    emit trimChanged();
}

void InsertModel::setTrimLink(TrimFiles::Link link) {
    const auto hold = [this](const std::string& text) { emit session_.heldNotice(QString::fromStdString(text)); };
    link.hold = hold;
    trim_files_ = std::make_unique<TrimFiles>(std::move(link));
    drum_kit_.setFiles(trim_files_.get());
}

bool InsertModel::onTrimReply(uint64_t seq, bool ok, const std::string& message) {
    if (!trim_files_ || !trim_files_->on_reply(seq, ok, message)) return false;
    if (trim_files_->take_changed()) refreshTrim(false);
    drum_kit_.replied();
    return true;
}

void InsertModel::trimChooseFile(const QString& path) {
    const api::PluginInfo* p = panel_insert_ == kNoId ? nullptr : ctl_.plugin_of(panel_insert_);
    if (p == nullptr || !trim_files_ || !trim_layout_usable(*p)) return;
    // The dialog hands a file: URL, percent-encoded ("My%20Mix"): the engine
    // needs the path on disk. A plain path passes as it is.
    const QString local = path.startsWith(QStringLiteral("file:")) ? QUrl(path).toLocalFile() : path;
    trim_files_->choose(panel_insert_, p->layout.trim.target_slot, local.toStdString());
    refreshTrim(false);
}

void InsertModel::trimClearFile() { trimChooseFile(QString()); }

void InsertModel::trimLearn() { writeLearn(false); }

void InsertModel::trimUnlock() { writeLearn(true); }

// One gesture: one undo step for the whole press.
void InsertModel::writeLearn(bool off) {
    const api::PluginInfo* p = panel_insert_ == kNoId ? nullptr : ctl_.plugin_of(panel_insert_);
    if (p == nullptr || !trim_layout_usable(*p)) return;
    const api::PluginFileSlotInfo* file =
        trim_files_ ? trim_files_->slot(panel_insert_, p->layout.trim.target_slot) : nullptr;
    const TrimValueOf of = [this](const api::PluginParam& each) { return valueOf(each); };
    const auto writes = trim_learn_writes(*p, of, file != nullptr && !file->path.empty(), off);
    std::string why;
    bool ok = ctl_.param_begin(panel_insert_, why);
    for (const auto& [key, value] : writes) ok = ok && ctl_.param_set(panel_insert_, key, value, why);
    ok = ctl_.param_end(why) && ok;
    report(ok, why);
    refreshPanel();
}

}  // namespace sonora::ui
