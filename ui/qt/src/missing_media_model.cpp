// SPDX-License-Identifier: GPL-3.0-or-later
#include "missing_media_model.h"

#include <algorithm>
#include <filesystem>
#include <system_error>

#include <QVariantMap>

#include "sonora/model/relink_source.h"

namespace sonora::ui {

namespace fs = std::filesystem;

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

std::string file_name(const std::string& path) {
    const std::size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

}  // namespace

MissingMediaModel::MissingMediaModel(Hooks hooks, QObject* parent)
    : QObject(parent), hooks_(std::move(hooks)) {}

QString MissingMediaModel::text_of(const api::MissingSource& s) {
    QString t = QStringLiteral("Missing: ") + q(file_name(s.path)) + QStringLiteral(" (") +
                (s.clips == 1 ? QStringLiteral("1 clip") : QString::number(s.clips) + QStringLiteral(" clips")) +
                QLatin1Char(')');
    if (!s.reason.empty()) t += QStringLiteral(", ") + q(s.reason);
    return t + QStringLiteral(", expected at ") + q(s.path);
}

const api::MissingSource* MissingMediaModel::find(uint64_t id) const {
    const auto it = std::find_if(sources_.begin(), sources_.end(),
                                 [id](const api::MissingSource& s) { return s.source_id == id; });
    return it == sources_.end() ? nullptr : &*it;
}

std::vector<const api::MissingSource*> MissingMediaModel::listed(bool skipped) const {
    std::vector<const api::MissingSource*> out;
    for (const api::MissingSource& s : sources_) {
        if ((skipped_.count(s.source_id) != 0) == skipped) out.push_back(&s);
    }
    return out;
}

QStringList MissingMediaModel::summarise(bool skipped) const {
    const auto mine = listed(skipped);
    QStringList out;
    if (mine.size() > static_cast<std::size_t>(kIndividualMax)) {
        out << (skipped ? QString::number(mine.size()) + QStringLiteral(" missing audio files skipped")
                        : QString::number(mine.size()) + QStringLiteral(" audio files are missing"));
    } else {
        for (const api::MissingSource* s : mine) out << text_of(*s);
    }
    // The engine's list stopped short of the whole: say so rather than let
    // the count look complete.
    if (!skipped && total_ > sources_.size()) {
        out << QString::number(total_ - sources_.size()) + QStringLiteral(" more audio files are missing");
    }
    return out;
}

QVariantList MissingMediaModel::entries() const {
    QVariantList out;
    for (const api::MissingSource& s : sources_) {
        QVariantMap m;
        m.insert(QStringLiteral("sourceId"), static_cast<double>(s.source_id));
        m.insert(QStringLiteral("name"), q(file_name(s.path)));
        m.insert(QStringLiteral("text"), text_of(s));
        m.insert(QStringLiteral("path"), q(s.path));
        m.insert(QStringLiteral("reason"), q(s.reason));
        m.insert(QStringLiteral("clips"), static_cast<int>(s.clips));
        m.insert(QStringLiteral("skipped"), skipped_.count(s.source_id) != 0);
        out << m;
    }
    return out;
}

QString MissingMediaModel::undoText() const {
    return undo_.empty() ? QString() : QStringLiteral("Undo Locate ") + q(undo_.back().name);
}

QString MissingMediaModel::locatingName() const {
    const api::MissingSource* s = find(locating_);
    return s == nullptr ? QString() : q(file_name(s->path));
}

bool MissingMediaModel::refuse(const QString& why) {
    refusal_ = why;
    emit changed();
    return false;
}

void MissingMediaModel::on_event(const api::EngineEvent& e) {
    api::MissingMedia m;
    std::string why;
    if (!api::from_event(e, m, why)) {
        refuse(QStringLiteral("The engine's report of missing audio files was not understood: ") +
               q(why) + QStringLiteral(". The list shown may be out of date."));
        return;
    }
    const bool same = m == api::MissingMedia{sources_, total_};
    if (same) return;
    sources_ = std::move(m.sources);
    total_ = m.total;
    const std::set<model::Id> before = ids_;
    ids_.clear();
    for (const api::MissingSource& s : sources_) ids_.insert(s.source_id);
    // A file that came back and went again is a new fault: it warns again.
    for (auto it = skipped_.begin(); it != skipped_.end();) {
        it = ids_.count(*it) != 0 ? std::next(it) : skipped_.erase(it);
    }
    const bool list_changed = locating_ != 0 && ids_.count(locating_) == 0;
    if (list_changed) locating_ = 0;
    emit changed();
    if (list_changed) emit listChanged();
    if (ids_ != before) emit sourcesChanged();
}

void MissingMediaModel::reset() {
    skipped_.clear();
    undo_.clear();
    refusal_.clear();
    locating_ = 0;
    list_open_ = false;
    emit changed();
    emit listChanged();
}

bool MissingMediaModel::send(model::Id source, const std::string& path, std::string& why) {
    if (!hooks_.submit) {
        why = "there is no engine to send it to";
        return false;
    }
    model::RelinkSource op;
    op.source = source;
    op.path = path;
    return hooks_.submit(op, why);
}

bool MissingMediaModel::locate(double source, const QString& file) {
    refusal_.clear();
    const auto id = static_cast<uint64_t>(source);
    const api::MissingSource* s = find(id);
    if (s == nullptr) return refuse(QStringLiteral("That audio file is not missing any more."));
    if (hooks_.recording && hooks_.recording()) return refuse(q(api::missing_media_relink_recording()));
    const std::string folder = hooks_.session_folder ? hooks_.session_folder().toStdString() : "";
    std::string rel, why;
    bool copied = false;
    if (!relink_path_for(folder, file.toStdString(), rel, copied, why)) return refuse(q(why));
    Located done{id, s->path, file_name(s->path)};
    if (!send(id, rel, why)) {
        // The copy was for a relink that did not happen: leave no stray file.
        if (copied) {
            std::error_code ec;
            fs::remove(fs::path(folder) / rel, ec);
        }
        return refuse(QStringLiteral("The session refused the Locate: ") + q(why));
    }
    undo_.push_back(std::move(done));
    emit changed();
    return true;
}

bool MissingMediaModel::undoLocate() {
    refusal_.clear();
    if (undo_.empty()) return refuse(QStringLiteral("There is no Locate to undo."));
    if (hooks_.recording && hooks_.recording()) return refuse(q(api::missing_media_relink_recording()));
    std::string why;
    if (!send(undo_.back().source, undo_.back().was, why)) {
        return refuse(QStringLiteral("The session refused to take the Locate back: ") + q(why));
    }
    undo_.pop_back();
    emit changed();
    return true;
}

void MissingMediaModel::skip(double source) {
    if (find(static_cast<uint64_t>(source)) == nullptr) return;
    skipped_.insert(static_cast<uint64_t>(source));
    emit changed();
}

void MissingMediaModel::locateText(const QString& text) {
    for (const api::MissingSource& s : sources_) {
        if (text_of(s) == text) return beginLocate(static_cast<double>(s.source_id));
    }
    setListOpen(true);  // a summary line: the list has them all
}

void MissingMediaModel::skipText(const QString& text) {
    for (const api::MissingSource& s : sources_) {
        if (text_of(s) == text) return skip(static_cast<double>(s.source_id));
    }
    for (const api::MissingSource* s : listed(false)) skipped_.insert(s->source_id);
    emit changed();
}

void MissingMediaModel::setListOpen(bool on) {
    if (list_open_ == on && (on || locating_ == 0)) return;
    list_open_ = on;
    if (!on) locating_ = 0;
    emit listChanged();
}

void MissingMediaModel::beginLocate(double source) {
    const auto id = static_cast<uint64_t>(source);
    if (find(id) == nullptr) return;
    refusal_.clear();
    locating_ = id;
    list_open_ = true;
    const QString session = hooks_.session_folder ? hooks_.session_folder() : QString();
    std::error_code ec;
    const fs::path audio = fs::path(session.toStdString()) / "Audio Files";
    browse_dir_ = fs::is_directory(audio, ec) ? audio.string()
                  : !session.isEmpty()        ? session.toStdString()
                                              : std::string("/");
    emit changed();
    emit listChanged();
}

void MissingMediaModel::cancelLocate() {
    if (locating_ == 0) return;
    locating_ = 0;
    emit listChanged();
}

void MissingMediaModel::browse(const QString& dir) {
    std::error_code ec;
    if (!fs::is_directory(dir.toStdString(), ec)) return;
    browse_dir_ = dir.toStdString();
    emit listChanged();
}

void MissingMediaModel::browseUp() {
    const fs::path parent = fs::path(browse_dir_).parent_path();
    if (parent.empty() || parent == fs::path(browse_dir_)) return;
    browse_dir_ = parent.string();
    emit listChanged();
}

QVariantList MissingMediaModel::browseEntries() const {
    QVariantList out;
    for (const BrowseItem& it : browse_audio(browse_dir_)) {
        QVariantMap m;
        m.insert(QStringLiteral("path"), q(it.path));
        m.insert(QStringLiteral("name"), q(it.name));
        m.insert(QStringLiteral("directory"), it.directory);
        out << m;
    }
    return out;
}

bool MissingMediaModel::chooseFile(const QString& file) {
    if (locating_ == 0) return false;
    if (!locate(static_cast<double>(locating_), file)) return false;
    locating_ = 0;
    emit listChanged();
    return true;
}

}  // namespace sonora::ui
