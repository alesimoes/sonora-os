// SPDX-License-Identifier: GPL-3.0-or-later
#include "foreign_import_model.h"

#include <QDir>
#include <QFileInfo>
#include <chrono>
#include <cstdio>
#include <exception>

#include "session_files.h"

namespace sonora::ui {
namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

QString plural(int n, const char* one, const char* many) {
    return QString::number(n) + QLatin1Char(' ') + QLatin1String(n == 1 ? one : many);
}

QString missing_note(const interchange::FormatSupport& f) {
    return q(f.label) + QStringLiteral("s need ") + q(f.missing) +
           QStringLiteral(", which this build does not include; ") + q(f.how_to_enable);
}

}  // namespace

std::vector<interchange::FormatSupport> InterchangeConverter::support() {
    return interchange::foreign_format_support();
}

bool InterchangeConverter::convert(const std::string& in, const std::string& dest,
                                   interchange::ForeignImportResult& out,
                                   const interchange::ForeignProgress& progress) {
    return interchange::import_foreign(in, dest, out, progress);
}

bool InterchangeConverter::scan_missing(const std::string& in, std::vector<std::string>& missing,
                                        std::string& error) {
    return interchange::scan_foreign_missing_media(in, missing, error);
}

ForeignImportModel::ForeignImportModel(ForeignConverter& converter, Hooks hooks, QObject* parent)
    : QObject(parent), converter_(converter), hooks_(std::move(hooks)) {
    support_ = converter_.support();
    timer_.setInterval(50);
    connect(&timer_, &QTimer::timeout, this, [this] { poll(); });
}

ForeignImportModel::~ForeignImportModel() {
    // The worker holds the model's counters: let it finish before they go.
    if (job_.valid()) job_.wait();
}

QVariantList ForeignImportModel::formats() const {
    QVariantList out;
    for (const interchange::FormatSupport& f : support_) {
        QVariantMap m;
        m["extension"] = q(f.extension);
        m["label"] = q(f.label);
        m["available"] = f.available;
        m["note"] = f.available ? QString() : missing_note(f);
        out.push_back(m);
    }
    return out;
}

QVariantList ForeignImportModel::places() const {
    QVariantList out;
    const auto add = [&](const QString& name, const QString& path) {
        if (path.isEmpty() || !QFileInfo(path).isDir()) return;
        QVariantMap m;
        m["name"] = name;
        m["path"] = QDir::cleanPath(path);
        out.push_back(m);
    };
    add(QStringLiteral("Home"), QDir::homePath());
    if (hooks_.sessions_dir) add(QStringLiteral("Sessions"), hooks_.sessions_dir());
    // USB sticks and cards: where a session arrives from on a machine with no
    // network and no desktop.
    for (const QString& base : {QStringLiteral("/media"), QStringLiteral("/run/media")}) {
        for (const QFileInfo& f : QDir(base).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            if (base == QStringLiteral("/run/media")) {
                for (const QFileInfo& g :
                     QDir(f.absoluteFilePath()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
                    add(g.fileName(), g.absoluteFilePath());
            } else {
                add(f.fileName(), f.absoluteFilePath());
            }
        }
    }
    return out;
}

QString ForeignImportModel::destination() const {
    if (name_.isEmpty() || !hooks_.sessions_dir) return QString();
    return session_file_path(hooks_.sessions_dir(), name_);
}

QString ForeignImportModel::nameProblem() const {
    // Once imported the name is the session just made, not a collision.
    if (done_) return QString();
    if (name_.trimmed().isEmpty()) return QStringLiteral("Name the new session.");
    const std::string bad = session_name_problem(name_);
    if (!bad.empty()) return q(bad);
    const QString dir = hooks_.sessions_dir ? hooks_.sessions_dir() : QString();
    const std::string too_long = session_path_problem(dir, name_);
    if (!too_long.empty()) return q(too_long);
    if (QFileInfo::exists(QDir(dir).filePath(name_)))
        return QStringLiteral("A session called \"") + name_ + QStringLiteral("\" already exists.");
    return QString();
}

QString ForeignImportModel::sourceProblem() const {
    if (source_.isEmpty()) return QString();
    const interchange::FormatSupport* f = interchange::foreign_format_for(support_, source_.toStdString());
    if (!f) return QStringLiteral("Not a .ptx, .aaf, .omf or .mid file.");
    return f->available ? QString() : missing_note(*f);
}

bool ForeignImportModel::canImport() const {
    return !running_ && !done_ && !source_.isEmpty() && sourceProblem().isEmpty() && nameProblem().isEmpty();
}

void ForeignImportModel::setDiscard(bool on) {
    if (discard_ == on) return;
    discard_ = on;
    emit sourceChanged();
}

void ForeignImportModel::setName(const QString& name) {
    if (running_ || name == name_) return;
    name_ = name;
    name_edited_ = true;
    emit sourceChanged();
}

int ForeignImportModel::progress() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return total_count_ > 0 ? done_count_ * 100 / total_count_ : -1;
}

QString ForeignImportModel::stage() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return q(stage_);
}

void ForeignImportModel::setRefusal(const QString& why) {
    if (refusal_ == why) return;
    refusal_ = why;
    // The panel is gone when someone reads the logs: the full reason goes
    // there too, never only on screen.
    if (!why.isEmpty()) std::fprintf(stderr, "sonora-ui: import: %s\n", why.toLocal8Bit().constData());
    emit refusalChanged();
}

void ForeignImportModel::show() {
    if (running_) return;
    setRefusal(QString());
    source_.clear();
    name_.clear();
    name_edited_ = false;
    discard_ = false;
    awaiting_ = false;
    missing_.clear();
    done_ = opened_ = false;
    summary_.clear();
    report_.clear();
    converted_file_.clear();
    native_ = hooks_.native_dialog && hooks_.native_dialog();
    folder_ = startFolder();
    list();
    emit browseChanged();
    emit sourceChanged();
    emit resultChanged();
}

QString ForeignImportModel::startFolder() const {
    const QString kept = hooks_.remembered_folder ? hooks_.remembered_folder() : QString();
    if (!kept.isEmpty() && QFileInfo(kept).isDir()) return QDir::cleanPath(kept);
    const QString sessions = QDir::home().filePath(QStringLiteral("Sessions"));
    return QDir::cleanPath(QFileInfo(sessions).isDir() ? sessions : QDir::homePath());
}

QStringList ForeignImportModel::nameFilters() const {
    QStringList all, each;
    for (const interchange::FormatSupport& f : support_) {
        all << QLatin1Char('*') + q(f.extension);
        each << q(f.label) + QStringLiteral("s (*") + q(f.extension) + QLatin1Char(')');
    }
    return QStringList{QStringLiteral("Sessions (") + all.join(QLatin1Char(' ')) + QLatin1Char(')')} + each;
}

QString ForeignImportModel::sourceFormat() const {
    const interchange::FormatSupport* f =
        source_.isEmpty() ? nullptr : interchange::foreign_format_for(support_, source_.toStdString());
    return f ? q(f->label) : QString();
}

void ForeignImportModel::clearSource() {
    if (running_) return;
    source_.clear();
    done_ = opened_ = false;
    report_.clear();
    summary_.clear();
    setRefusal(QString());
    emit sourceChanged();
    emit resultChanged();
}

void ForeignImportModel::open(const QString& folder) {
    if (running_ || !QFileInfo(folder).isDir()) return;
    folder_ = QDir::cleanPath(folder);
    list();
    emit browseChanged();
}

void ForeignImportModel::up() {
    QDir d(folder_);
    if (running_ || !d.cdUp()) return;
    open(d.absolutePath());
}

void ForeignImportModel::choose(const QString& file) {
    if (running_ || !QFileInfo(file).isFile()) return;
    source_ = QFileInfo(file).absoluteFilePath();
    if (hooks_.remember_folder) hooks_.remember_folder(QFileInfo(file).absolutePath());
    awaiting_ = false;
    missing_.clear();
    scanned_missing_.clear();
    emit decisionChanged();
    done_ = opened_ = false;
    report_.clear();
    summary_.clear();
    if (!name_edited_ || name_.isEmpty()) {
        const QString dir = hooks_.sessions_dir ? hooks_.sessions_dir() : QString();
        name_ = unused_session_name(dir, QFileInfo(file).completeBaseName());
        name_edited_ = false;
    }
    // An unreadable choice is said at once, held, not when Import is pressed.
    setRefusal(sourceProblem());
    emit sourceChanged();
    emit resultChanged();
}

void ForeignImportModel::list() {
    entries_.clear();
    const QDir dir(folder_);
    for (const QFileInfo& f : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) {
        QVariantMap m;
        m["name"] = f.fileName();
        m["path"] = f.absoluteFilePath();
        m["dir"] = true;
        m["usable"] = true;
        m["detail"] = QString();
        entries_.push_back(m);
    }
    for (const QFileInfo& f : dir.entryInfoList(QDir::Files, QDir::Name | QDir::IgnoreCase)) {
        const interchange::FormatSupport* fmt =
            interchange::foreign_format_for(support_, f.fileName().toStdString());
        if (!fmt) continue;  // only the formats this panel exists for
        QVariantMap m;
        m["name"] = f.fileName();
        m["path"] = f.absoluteFilePath();
        m["dir"] = false;
        m["usable"] = fmt->available;
        m["detail"] = fmt->available ? q(fmt->label) : QStringLiteral("needs ") + q(fmt->missing);
        entries_.push_back(m);
    }
}

bool ForeignImportModel::startImport() { return begin(false); }

bool ForeignImportModel::skipMissing() { return awaiting_ && begin(true); }

void ForeignImportModel::stopImport() {
    if (running_ || !awaiting_) return;
    awaiting_ = false;
    missing_.clear();
    emit decisionChanged();
}

bool ForeignImportModel::begin(bool skip_missing) {
    if (running_) return false;
    setRefusal(QString());
    if (hooks_.recording && hooks_.recording()) {
        setRefusal(QStringLiteral("Stop recording before importing a session."));
        return false;
    }
    if (source_.isEmpty()) {
        setRefusal(QStringLiteral("Choose a .ptx, .aaf, .omf or .mid file first."));
        return false;
    }
    for (const QString& why : {sourceProblem(), nameProblem()}) {
        if (!why.isEmpty()) {
            setRefusal(why);
            return false;
        }
    }
    awaiting_ = false;
    missing_.clear();
    scanned_missing_.clear();
    emit decisionChanged();
    done_ = opened_ = false;
    report_.clear();
    summary_.clear();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stage_ = "Starting";
        done_count_ = total_count_ = 0;
    }
    const std::string in = source_.toStdString();
    const std::string dest = destination().toStdString();
    running_ = true;
    result_ = {};
    job_ = std::async(std::launch::async, [this, in, dest, skip_missing] {
        // A throw would surface in job_.get() on the UI thread and end the
        // application: it becomes the held reason instead.
        try {
            if (!skip_missing) {
                std::string why;
                if (!converter_.scan_missing(in, scanned_missing_, why)) {
                    result_.error = why;
                    return false;
                }
                if (!scanned_missing_.empty()) return true;  // the operator decides first
            }
            return converter_.convert(in, dest, result_, [this](const std::string& stage, int done, int total) {
                std::lock_guard<std::mutex> lock(mutex_);
                stage_ = stage;
                done_count_ = done;
                total_count_ = total;
            });
        } catch (const std::exception& e) {
            result_.error = std::string("unexpected error: ") + e.what();
        } catch (...) {
            result_.error = "unexpected error";
        }
        return false;
    });
    emit busyChanged();
    emit sourceChanged();
    emit resultChanged();
    timer_.start();
    return true;
}

void ForeignImportModel::poll() {
    if (!running_) return;
    emit progressChanged();
    if (job_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) conclude();
}

bool ForeignImportModel::finishNow() {
    if (!running_) return false;
    job_.wait();
    conclude();
    return true;
}

void ForeignImportModel::conclude() {
    timer_.stop();
    const bool ok = job_.get();
    running_ = false;
    emit busyChanged();
    if (!ok) {
        setRefusal(QStringLiteral("Import failed: ") + source_ + QStringLiteral(": ") +
                   (result_.error.empty() ? QStringLiteral("the converter gave no reason")
                                          : q(result_.error)));
        emit sourceChanged();
        return;
    }
    if (!scanned_missing_.empty()) {
        for (const std::string& n : scanned_missing_) missing_ << q(n);
        scanned_missing_.clear();
        awaiting_ = true;
        emit decisionChanged();
        emit sourceChanged();
        return;
    }
    const interchange::ForeignSummary& s = result_.summary;
    summary_ = plural(s.tracks, "track", "tracks") + QStringLiteral(", ") + plural(s.clips, "clip", "clips") +
               QStringLiteral(" (") + plural(s.clips_with_fades, "with fades", "with fades") +
               QStringLiteral(", ") + plural(s.clips_with_gain, "with gain", "with gain") + QLatin1Char(')');
    for (const std::string& d : result_.report.dropped) report_ << QStringLiteral("Dropped: ") + q(d);
    for (const std::string& a : result_.report.approximated) report_ << QStringLiteral("Approximated: ") + q(a);
    if (report_.isEmpty()) report_ << QStringLiteral("Nothing was dropped or approximated.");
    converted_file_ = q(result_.session_file);
    done_ = true;
    emit resultChanged();
    emit sourceChanged();
    open_result();
}

bool ForeignImportModel::open_result() {
    std::string why;
    if (!hooks_.open_session || !hooks_.open_session(converted_file_, discard_, why)) {
        setRefusal(QStringLiteral("Converted to ") + converted_file_ + QStringLiteral(", but not opened: ") +
                   (why.empty() ? QStringLiteral("no engine to open it in") : q(why)));
        return false;
    }
    opened_ = true;
    emit resultChanged();
    emit imported(converted_file_);
    return true;
}

bool ForeignImportModel::openImported() {
    if (running_ || !done_ || opened_) return false;
    setRefusal(QString());
    return open_result();
}

}  // namespace sonora::ui
