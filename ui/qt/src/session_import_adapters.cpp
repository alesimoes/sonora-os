// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_import_adapters.h"

#include <QDir>
#include <QFileInfo>

#include "session_files.h"

namespace sonora::ui {

bool DiskImportPlanner::open_source(const std::string& folder, std::string& error) {
    open_ = false;
    const QString dir = QString::fromStdString(folder);
    const QString file = QDir(dir).filePath(QFileInfo(dir).fileName() + QStringLiteral(".sonora"));
    std::string bytes;
    source_ = {};
    if (!read_session_file(file, bytes, source_, error)) return false;
    open_ = true;
    return true;
}

std::vector<session_files::ImportableTrack> DiskImportPlanner::tracks() {
    if (!open_) return {};
    return session_files::list_importable_tracks(source_.snapshot);
}

bool DiskImportPlanner::plan(const session_files::SessionImportRequest& request,
                             session_files::ImportPlan& plan, session_files::ImportRefusal& refusal) {
    if (!open_) return false;
    session_files::SessionImportRequest r = request;
    r.source_format_version = source_.file_version;
    r.source_readable = [](const std::string& p) {
        return QFileInfo(QString::fromStdString(p)).isReadable();
    };
    return session_files::plan_session_import(ctl_.document().snapshot(), source_.snapshot, r, plan,
                                              refusal);
}

session_files::CopyOutcome DiskImportCopier::copy(const session_files::ImportPlan& plan,
                                                  const std::atomic<bool>& cancel,
                                                  const session_files::CopyProgressFn& progress,
                                                  session_files::CopyReport& report,
                                                  const std::string& destination) {
    return session_files::perform_copies(plan, destination, cancel, progress, report);
}

bool ControllerImportApplier::apply(const model::Compound& ops) {
    std::string why;
    return ctl_.apply_import(ops, why);
}

}  // namespace sonora::ui
