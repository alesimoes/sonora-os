// SPDX-License-Identifier: GPL-3.0-or-later
#include "pitch_panel_hookup.h"

#include <QPointer>
#include <QThread>

#include "edit_controller.h"
#include "engine_adapter.h"
#include "model_access.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/ui_pitch/take_source.h"
#include "sonora/wav_reader.h"

namespace sonora::ui {
namespace {

const model::Region* selected_region(const EditController& ctl) {
    const Selection& sel = ctl.selection();
    if (sel.region == kNoId || sel.track < 0) return nullptr;
    const auto& tracks = ctl.snapshot().edit->tracks;
    if (sel.track >= static_cast<int>(tracks.size())) return nullptr;
    const model::Playlist* p = active_playlist(tracks[static_cast<std::size_t>(sel.track)].get());
    if (p == nullptr) return nullptr;
    for (const model::Region& r : p->regions) {
        if (r.id == sel.region) return &r;
    }
    return nullptr;
}

const model::Region* region_by_id(const EditController& ctl, uint64_t id) {
    for (const auto& track : ctl.snapshot().edit->tracks) {
        const model::Playlist* p = active_playlist(track.get());
        if (p == nullptr) continue;
        for (const model::Region& r : p->regions) {
            if (static_cast<uint64_t>(r.id) == id) return &r;
        }
    }
    return nullptr;
}

bool read_mono(const std::string& wav, const ui_pitch::TakeSource& take, PitchCapture& out,
               std::string& why) {
    WavReader reader;
    if (!reader.open(wav, why)) return false;
    const int ch = reader.channels();
    const auto start = static_cast<int64_t>(take.start);
    const auto length = static_cast<int64_t>(take.length);
    if (ch == 0 || length <= 0 || start + length > static_cast<int64_t>(reader.frames())) {
        why = "The region's audio file is shorter than the region";
        return false;
    }
    std::vector<float> inter(static_cast<std::size_t>(length) * ch);
    if (reader.read(start, length, inter.data()) < 0) {
        why = "Could not read the region's audio file";
        return false;
    }
    out.mono.assign(static_cast<std::size_t>(length), 0.0f);
    for (std::size_t f = 0; f < out.mono.size(); ++f) {
        float sum = 0.0f;
        for (int c = 0; c < ch; ++c) sum += inter[f * ch + c];
        out.mono[f] = sum / float(ch);
    }
    out.region.rate = reader.sample_rate();
    return true;
}

// The session key (ADR-0247) wins over what the analysis would guess.
void use_session_key(const model::SessionKey& key, pitch::AnalysisConfig& config) {
    if (!key.set) return;
    config.has_session_key = true;
    config.session_key.tonic = key.tonic;
    config.session_key.minor = key.mode == model::KeyMode::Minor;
    config.session_key.confidence = 1.0;
    config.session_key.from_session = true;
}

}  // namespace

std::unique_ptr<PitchPanelController> make_pitch_panel(EditController& edit, EngineAdapter& engine,
                                                       std::function<std::string()> folder) {
    auto capture = [&edit, folder = std::move(folder)](PitchCapture& cap, std::string& why) {
        const model::Region* r = selected_region(edit);
        if (r == nullptr || r->channels.empty()) {
            why = "Select a region to edit its pitch";
            return false;
        }
        const std::string dir = folder ? folder() : std::string();
        const model::Source* src = edit.snapshot().sources->find(r->channels[0].source);
        if (dir.empty() || src == nullptr) {
            why = "Open a session with recorded audio to edit its pitch";
            return false;
        }
        cap.region.id = r->id;
        cap.region.position = static_cast<uint64_t>(r->position);
        cap.region.length = static_cast<uint64_t>(r->length);
        cap.region.name = r->name;
        use_session_key(edit.snapshot().settings.key, cap.config);
        // A tuned region is analysed on its original, with its saved notes.
        ui_pitch::TakeSource take;
        if (!ui_pitch::resolve_take(dir, src->path, static_cast<uint64_t>(r->source_offset),
                                    static_cast<uint64_t>(r->length), take, why)) {
            return false;
        }
        cap.saved = take.saved;
        cap.tuned = take.tuned;
        return read_mono(dir + "/" + take.path, take, cap, why);
    };
    // Read at each question, not once: the engine's Hello can change.
    auto capability = [&engine] {
        const EngineInfo& info = engine.info();
        return ui_pitch::pitch_capability(info.implemented_commands, info.capabilities);
    };
    auto panel = std::make_unique<PitchPanelController>(std::move(capture), std::move(capability));
    panel->setHasRegion([&edit] { return selected_region(edit) != nullptr; });
    panel->setRegionKey([&edit] {
        const model::Region* r = selected_region(edit);
        if (r == nullptr) return uint64_t{0};
        uint64_t k = static_cast<uint64_t>(r->id);
        for (const int64_t v : {static_cast<int64_t>(r->position), static_cast<int64_t>(r->length),
                                static_cast<int64_t>(r->source_offset)}) {
            k = k * 1099511628211ULL + static_cast<uint64_t>(v);
        }
        if (!r->channels.empty()) {
            k = k * 1099511628211ULL + static_cast<uint64_t>(r->channels[0].source);
        }
        return k;
    });
    return panel;
}

namespace {

// Apply's render goes out as a sample.edit command on the engine link; the
// answer comes back through the shell's reply hook, not a second poll.
class EngineSink final : public ui_pitch::PitchCommandSink {
public:
    explicit EngineSink(EngineAdapter& engine) : engine_(engine) {}
    uint64_t send(const std::string& command, const std::string& argument,
                  std::string&) override {
        CommandContext ctx;
        ctx.argument = argument;
        return engine_.send(command, ctx);
    }

private:
    EngineAdapter& engine_;
};

// A long take takes seconds to analyse: on its own thread, so the meters and
// the engine link keep running.
void run_in_a_thread(PitchPanelController* owner, std::function<void()> work,
                     std::function<void()> done) {
    QThread* thread = QThread::create(std::move(work));
    thread->setParent(owner);
    QObject::connect(thread, &QThread::finished, owner, [thread, done = std::move(done)] {
        done();
        thread->deleteLater();
    });
    thread->start();
}

PitchHost window_host(SessionModel& session, ShellModel& shell) {
    PitchHost host;
    host.play = [&shell](uint64_t frame) {
        shell.invokeWith(QStringLiteral("transport.locate"), -1, QString::number(frame));
        shell.invoke(QStringLiteral("transport.play"), -1);
    };
    host.stop = [&shell] { shell.invoke(QStringLiteral("transport.stop"), -1); };
    host.undo = [&shell] { shell.invoke(QStringLiteral("edit.undo"), -1); };
    host.undo_text = [&session] { return session.undoText().toStdString(); };
    host.can_undo = [&session] { return session.canUndo(); };
    host.tuned = [&session](uint64_t id) {
        const EditController& edit = session.controller();
        const model::Region* r = region_by_id(edit, id);
        if (r == nullptr || r->channels.empty()) return false;
        const model::Source* src = edit.snapshot().sources->find(r->channels[0].source);
        const std::string dir = session.engineFolder().toStdString();
        return src != nullptr && !dir.empty() && ui_pitch::is_tuned_source(dir, src->path);
    };
    return host;
}

}  // namespace

std::unique_ptr<PitchPanelController> attach_pitch_panel(QQuickItem* root, SessionModel& session,
                                                         ShellModel& shell,
                                                         CommandRegistry& local) {
    auto panel = make_pitch_panel(session.controller(), shell.engineAdapter(),
                                  [&session] { return session.engineFolder().toStdString(); });
    panel->setSink(std::make_unique<EngineSink>(shell.engineAdapter()));
    panel->setHost(window_host(session, shell));
    panel->setRunner([owner = panel.get()](std::function<void()> work,
                                           std::function<void()> done) {
        run_in_a_thread(owner, std::move(work), std::move(done));
    });
    QObject::connect(&session, &SessionModel::sessionOpened, panel.get(),
                     [p = panel.get()] { p->sessionOpened(); });
    // The badge and the Undo button follow the session's history.
    QObject::connect(&session, &SessionModel::contentChanged, panel.get(), [p = panel.get()] {
        if (p->panel() != nullptr && p->panel()->isVisible()) p->refresh();
    });
    // The shell outlives the controller (main declares it first) and must not
    // call a freed one: the hook goes when the controller does, and a QPointer
    // covers the reply already in flight.
    QPointer<PitchPanelController> guarded(panel.get());
    shell.setReplyHook(ui_pitch::kSampleEditCommand, [guarded](const CommandOutcome& r) {
        if (guarded) guarded->applyReply(r.seq, r.result == DispatchResult::Ok, r.message);
    });
    shell.setPanelCommand([guarded](const std::string& command) {
        return guarded && guarded->claimCommand(command);
    });
    QObject::connect(panel.get(), &QObject::destroyed, [&shell] {
        shell.clearReplyHook(ui_pitch::kSampleEditCommand);
        shell.setPanelCommand({});
    });
    // pitch.edit is the menu's entry: refused, with the reason the menu's
    // tooltip shows, unless a pitched region is selected.
    local.install("pitch.edit", ExplainingHandler([guarded, root](const CommandContext&,
                                                                  std::string& why) {
                      if (!guarded) return false;
                      if (!guarded->canOpen()) {
                          why = guarded->disabledReason().toStdString();
                          return false;
                      }
                      return guarded->open(root);
                  }));
    root->setProperty("pitchPanel", QVariant::fromValue(panel.get()));
    return panel;
}

}  // namespace sonora::ui
