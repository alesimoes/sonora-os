// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/reference_hookup.h"

#include <QFileInfo>
#include <QObject>
#include <filesystem>
#include <system_error>

#include "control_adapter.h"
#include "loudness/balance_model.h"
#include "loudness/loudness_monitor_model.h"
#include "session_model.h"
#include "shell_model.h"

namespace sonora::ui {

namespace {

bool file_exists(const std::string& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(std::filesystem::u8path(path), ec);
}

// The folder of the session file; empty for a session not yet in one.
QString folder_of(const SessionModel& session) {
    const QString file = session.sessionFile();
    return file.isEmpty() ? QString() : QFileInfo(file).absolutePath();
}

}  // namespace

struct ReferenceView::Parts {
    Parts(ControlAdapter& engine, ShellModel& shell, SessionModel& session)
        : library({analyse_reference, file_exists, [&shell] { return shell.recording(); }, &runner}),
          folder(library),
          model({[&engine](bool on) { return engine.send_balance_analysis(on); },
                 [&engine] { return engine.send_balance_reset(); },
                 [&shell] { return shell.engineAlive(); },
                 [&engine] { return static_cast<double>(engine.info().sample_rate); }},
                library, folder) {
        engine.setBalanceSink([this](const api::BalanceSpectra& s) { model.onSpectra(s); });
        engine.setBalanceReplySink(
            [this](bool ok, const std::string& message) { model.onCommandReply(ok, message); });
        QObject::connect(&shell, &ShellModel::engineAliveChanged, &model,
                         [this, &shell] { model.onEngineAlive(shell.engineAlive()); });
        QObject::connect(&session, &SessionModel::sessionOpened, &model,
                         [this, &session] { model.sessionOpened(folder_of(session)); });
        QObject::connect(&session, &SessionModel::savedAs, &model,
                         [this, &session] { model.sessionSavedAs(folder_of(session)); });
        QObject::connect(&session, &SessionModel::engineFolderChanged, &model,
                         [this, &session] { model.engineFolderChanged(session.engineFolder()); });
        model.sessionOpened(folder_of(session));
        model.engineFolderChanged(session.engineFolder());
    }

    ThreadJobRunner runner;   // first: its thread stops after the library is gone
    ReferenceLibrary library;
    ReferenceSession folder;
    BalanceModel model;
};

ReferenceView::ReferenceView(ControlAdapter& engine, ShellModel& shell, SessionModel& session,
                             LoudnessMonitorModel& monitor)
    : parts_(std::make_unique<Parts>(engine, shell, session)) {
    monitor.setReference(&parts_->model);
}

ReferenceView::~ReferenceView() = default;

}  // namespace sonora::ui
