// SPDX-License-Identifier: GPL-3.0-or-later
//
// ShellModel's bounce result (ADR-0306): the paths the window shows and opens,
// Bounce again, the stop-on-dropout choice and the clipboard. The words of the
// result are BounceOutcome's; the checks on a path before it reaches the
// desktop are bounce_reveal.h's.
#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>

#include "bounce_reveal.h"
#include "shell_model.h"
#include "sonora/api/bounce_report.h"

namespace sonora::ui {

bool ShellModel::bounceDropoutsAvailable() const {
    const auto& caps = engine_.info().capabilities;
    return std::find(caps.begin(), caps.end(), api::kCapabilityBounceDropouts) != caps.end();
}

void ShellModel::setBounceStopOnDropout(bool on) {
    if (on == bounce_stop_on_dropout_) return;
    bounce_stop_on_dropout_ = on;
    emit bounceChanged();
}

// Only a real-time bounce can drop out, and only an engine with the
// capability reads the word: the contract refuses it elsewhere.
std::string ShellModel::bounceArgument(api::BounceOptions& o, bool real_time) {
    o.stop_on_dropout = bounce_stop_on_dropout_ && real_time && bounceDropoutsAvailable();
    last_bounce_argument_ = api::format_bounce_argument(o);
    return last_bounce_argument_;
}

void ShellModel::setSessionRoot(const QString& folder) {
    if (folder == session_root_) return;
    // A result of another session names files this one cannot reveal.
    if (!session_root_.isEmpty() && !bounceRunning()) {
        bounce_outcome_ = BounceOutcome();
        last_bounce_argument_.clear();
        bounce_open_note_.clear();
        bounce_copied_ = false;
    }
    session_root_ = folder;
    emit bounceChanged();
}

QString ShellModel::bounceResultFolder() const {
    using Kind = BounceOutcome::Kind;
    switch (bounce_outcome_.kind()) {
        case Kind::Ok:
        case Kind::Dropouts: {
            const QString file = bounce_outcome_.absolutePath();
            const int slash = file.lastIndexOf(QLatin1Char('/'));
            return slash > 0 ? file.left(slash) : QString();
        }
        case Kind::Stems:
            // The wire gives the folder relative to the session (Q3): joined
            // with the session folder this shell knows, never guessed.
            return session_root_.isEmpty() ? QString()
                                           : session_root_ + QLatin1Char('/') + bounce_outcome_.relativePath();
        default:
            return QString();
    }
}

QString ShellModel::bounceFilesFolder() const {
    if (session_root_.isEmpty()) return QString();
    QString path = session_root_ + QStringLiteral("/Bounced Files");
    const QString home = QDir::homePath();
    if (!home.isEmpty() && home != QLatin1String("/") && path.startsWith(home + QLatin1Char('/'))) {
        path = QLatin1Char('~') + path.mid(home.size());
    }
    return path;
}

QString ShellModel::bounceResultPath() const {
    return bounce_outcome_.kind() == BounceOutcome::Kind::Stems ? bounceResultFolder()
                                                                : bounce_outcome_.absolutePath();
}

bool ShellModel::bounceCanAgain() const {
    using Kind = BounceOutcome::Kind;
    const Kind k = bounce_outcome_.kind();
    return !bounce_is_stems_ && !bounceRunning() && !last_bounce_argument_.empty() &&
           (k == Kind::Dropouts || k == Kind::Stopped || k == Kind::Failed || k == Kind::Unreadable);
}

void ShellModel::bounceAgain() {
    if (!bounceCanAgain()) return;
    holdBounceRefusal(QString());
    holdOpenNote(QString());
    CommandContext ctx;
    ctx.argument = last_bounce_argument_;
    const RouteResult r = router_.invoke("mix.bounce", ctx);
    report(r);
    if (r.kind != RouteResult::Kind::Sent && !r.message.empty()) {
        holdBounceRefusal(QString::fromStdString(r.message));
    }
}

void ShellModel::holdOpenNote(const QString& note, bool copied) {
    if (note == bounce_open_note_ && copied == bounce_copied_) return;
    bounce_open_note_ = note;
    bounce_copied_ = copied;
    emit bounceChanged();
}

void ShellModel::copyToClipboard(const QString& text) {
    if (text.isEmpty()) return;
    if (QClipboard* clip = QGuiApplication::clipboard()) clip->setText(text);
    holdOpenNote(bounce_open_note_, true);
}

// No file manager is a thing the operator is told, with the path kept to hand.
bool ShellModel::revealPath(const QString& folder) {
    const RevealCheck c = check_reveal(session_root_, folder, RevealWhat::Folder);
    if (!c.ok) {
        holdOpenNote(c.why);
        return false;
    }
    const bool opened = open_folder_ ? open_folder_(c.path) : open_folder_in_file_manager(c.path);
    if (opened) {
        holdOpenNote(QString());
        return true;
    }
    copyToClipboard(c.path);
    holdOpenNote(QStringLiteral("No file manager on this system. Path copied."), true);
    return false;
}

// Q1 of the Bounce window spec: the file is shown selected, never run. Without
// a file-manager service the folder is opened instead and the note says so.
bool ShellModel::revealFile(const QString& file) {
    const RevealCheck c = check_reveal(session_root_, file, RevealWhat::File);
    if (!c.ok) {
        holdOpenNote(c.why);
        return false;
    }
    if (show_file_ ? show_file_(c.path) : show_file_in_file_manager(c.path)) {
        holdOpenNote(QString());
        return true;
    }
    const QString folder = QFileInfo(c.path).absolutePath();
    if (open_folder_ ? open_folder_(folder) : open_folder_in_file_manager(folder)) {
        holdOpenNote(QStringLiteral("Opened the folder: the file is in it."));
        return true;
    }
    copyToClipboard(c.path);
    holdOpenNote(QStringLiteral("No file manager on this system. Path copied."), true);
    return false;
}

}  // namespace sonora::ui
