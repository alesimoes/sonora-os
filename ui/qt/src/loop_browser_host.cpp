// SPDX-License-Identifier: GPL-3.0-or-later
#include "loop_browser_host.h"

#include <QDir>
#include <QMetaObject>
#include <QQuickItem>
#include <algorithm>

#include "engine_adapter.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/loop_preview.h"
#include "time_format.h"

namespace sonora::ui {

LoopBrowserHost::LoopBrowserHost(SessionModel& session, ShellModel& shell, QObject* parent)
    : QObject(parent), session_(session), shell_(shell) {
    EditController& ctl = session_.controller();
    // The model is made last; these reach it through the pointer, which is set
    // before any of them can run.
    const auto hold = [this](const std::string& why) {
        if (model_) model_->hold(QString::fromStdString(why));
    };

    EngineLoopAudition::Link link;
    link.available = [this] {
        const auto& caps = shell_.engineAdapter().info().capabilities;
        return std::find(caps.begin(), caps.end(), api::kCapabilityLoopPreview) != caps.end();
    };
    link.send = [this](const std::string& command, const std::string& argument) {
        CommandContext ctx;
        ctx.argument = argument;
        return shell_.engineAdapter().send(command, ctx);
    };
    link.held = hold;
    audition_ = std::make_unique<EngineLoopAudition>(std::move(link));

    ImportLoopInserter::Hooks hooks;
    hooks.session_folder = [this] { return session_.engineFolder().toStdString(); };
    hooks.recording = [this] { return shell_.recording(); };
    hooks.session_bpm = [&ctl] {
        return static_cast<double>(tempo_at(ctl.selection().insertion, ctl.snapshot().settings).bpm);
    };
    hooks.held = hold;
    hooks.stretch_send = [this](const std::string& command, const std::string& argument) {
        CommandContext ctx;
        ctx.argument = argument;
        shell_.engineAdapter().send(command, ctx);
    };
    hooks.capabilities = [this] { return &shell_.engineAdapter().info().capabilities; };
    inserter_ = std::make_unique<ImportLoopInserter>(ctl, std::move(hooks));

    LoopBrowserModel::Context context;
    context.session_bpm = [&ctl] {
        return static_cast<double>(tempo_at(ctl.selection().insertion, ctl.snapshot().settings).bpm);
    };
    // Only an audio track can take a loop; anything else is "no track": a new one.
    context.target_track = [&ctl] {
        const int t = ctl.selection().track;
        const auto& tracks = ctl.snapshot().edit->tracks;
        const bool audio = t >= 0 && t < static_cast<int>(tracks.size()) &&
                           tracks[static_cast<std::size_t>(t)]->kind == model::TrackKind::Audio;
        return audio ? t : -1;
    };
    context.insert_position = [&ctl] { return static_cast<std::uint64_t>(ctl.selection().insertion); };
    model_ = std::make_unique<LoopBrowserModel>(source_, *audition_, *inserter_, std::move(context));

    // The engine answers a start after it has decoded the file; a refusal is
    // its own words, held. The panel's rows follow the audition's state.
    shell_.setReplyHook(api::kCommandStartLoopPreview, [this](const CommandOutcome& r) {
        audition_->onReply(r.seq, r.result == DispatchResult::Ok, r.message);
        model_->hold(QString());
    });
    connect(&shell_, &ShellModel::loopPreviewEnded, this, [this](quint32 why, const QString& path) {
        audition_->onEnded(why, path.toStdString());
        model_->hold(QString());
    });

    insert_timer_.setInterval(50);
    connect(&insert_timer_, &QTimer::timeout, this, &LoopBrowserHost::pollInsert);
    insert_timer_.start();

    connect(&session_, &SessionModel::loopsOpenChanged, this, [this] {
        if (session_.loopsOpen()) rescan();
    });
    connect(&session_, &SessionModel::sessionOpened, this, [this] { rescan(); });
    connect(&session_, &SessionModel::preferencesChanged, this, [this] {
        const std::string now = session_.prefLoopFolder().toStdString();
        if (now == last_folder_) return;
        last_folder_ = now;
        rescan();
    });
    last_folder_ = session_.prefLoopFolder().toStdString();
    rescan();
}

LoopBrowserHost::~LoopBrowserHost() {
    shell_.clearReplyHook(api::kCommandStartLoopPreview);
    if (scan_thread_.joinable()) scan_thread_.join();
}

void LoopBrowserHost::rescan() {
    if (scanning_.load()) {
        rescan_again_ = true;
        return;
    }
    start_scan();
}

void LoopBrowserHost::start_scan() {
    if (scan_thread_.joinable()) scan_thread_.join();
    rescan_again_ = false;
    scanning_.store(true);
    const auto roots = FolderLoopSource::roots_for(session_.prefLoopFolder().toStdString(),
                                                   session_.engineFolder().toStdString(),
                                                   QDir::homePath().toStdString());
    scan_thread_ = std::thread([this, roots] {
        LoopScan result = FolderLoopSource::scan(roots, fs_);
        // Posted, never called: the list changes on the interface thread only.
        QMetaObject::invokeMethod(
            this, [this, r = std::move(result)]() mutable { apply_scan(std::move(r)); },
            Qt::QueuedConnection);
    });
}

void LoopBrowserHost::apply_scan(LoopScan result) {
    scanning_.store(false);
    source_.set(std::move(result.entries));
    model_->reload();
    if (!result.problems.empty()) model_->hold(QString::fromStdString(result.problems.front()));
    if (rescan_again_) start_scan();
}

void LoopBrowserHost::pollInsert() {
    if (inserter_->poll()) {
        session_.resync();
        model_->hold(QString());
    }
}

std::unique_ptr<LoopBrowserHost> attach_loop_browser(QQuickItem* root, SessionModel& session,
                                                     ShellModel& shell) {
    auto host = std::make_unique<LoopBrowserHost>(session, shell);
    root->setProperty("loopBrowser", QVariant::fromValue(static_cast<QObject*>(&host->model())));
    return host;
}

}  // namespace sonora::ui
