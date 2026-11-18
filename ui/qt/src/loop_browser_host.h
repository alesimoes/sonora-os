// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Loops panel's wiring onto the real session (ADR-0163, ADR-0260): the
// folder source and its off-thread scan, the audition over the engine link,
// the inserter over the importer, and the LoopBrowserModel on top of them.
// main() makes it with one call (attach_loop_browser) and the window gets it
// as the `loopBrowser` property; kept out of main.cpp so that file changes by
// one line.
//
// The scan runs on its own thread and only a finished list is handed to the
// interface thread, so the panel never reads a list that is being built, and
// the interface never waits on the disk. It reruns when the panel opens, when
// the Preferences loop folder changes and when another session opens.
#pragma once

#include <QObject>
#include <QTimer>
#include <atomic>
#include <memory>
#include <string>
#include <thread>

#include "loop_audition.h"
#include "loop_browser_model.h"
#include "loop_inserter.h"
#include "loop_sources.h"

class QQuickItem;

namespace sonora::ui {

class SessionModel;
class ShellModel;

class LoopBrowserHost : public QObject {
    Q_OBJECT

public:
    LoopBrowserHost(SessionModel& session, ShellModel& shell, QObject* parent = nullptr);
    ~LoopBrowserHost() override;

    LoopBrowserModel& model() { return *model_; }
    // Starts a scan of the current roots on a worker; the result lands on the
    // interface thread. A scan already running is followed by one more.
    void rescan();
    bool scanning() const { return scanning_.load(); }

private slots:
    void pollInsert();

private:
    void start_scan();
    void apply_scan(LoopScan result);

    SessionModel& session_;
    ShellModel& shell_;
    DiskLoopFileSystem fs_;
    FolderLoopSource source_;
    std::unique_ptr<EngineLoopAudition> audition_;
    std::unique_ptr<ImportLoopInserter> inserter_;
    std::unique_ptr<LoopBrowserModel> model_;
    QTimer insert_timer_;
    std::thread scan_thread_;
    std::atomic<bool> scanning_{false};
    bool rescan_again_ = false;
    std::string last_folder_;
};

// Sets the window's `loopBrowser` property; the caller keeps the result alive.
std::unique_ptr<LoopBrowserHost> attach_loop_browser(QQuickItem* root, SessionModel& session,
                                                     ShellModel& shell);

}  // namespace sonora::ui
