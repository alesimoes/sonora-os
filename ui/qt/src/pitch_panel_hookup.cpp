// SPDX-License-Identifier: GPL-3.0-or-later
#include "pitch_panel_hookup.h"

#include <QCoreApplication>
#include <QPointer>
#include <QThread>
#include <algorithm>
#include <filesystem>
#include <system_error>
#include <unordered_map>

#include "edit_controller.h"
#include "engine_adapter.h"
#include "model_access.h"
#include "pitch_take_audio.h"
#include "pitch_tuned_tracks.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/loop_preview.h"
#include "sonora/ui_pitch/take_source.h"
#include "sonora/wav_writer.h"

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

// The region the editor acts on: the region menu's aim while it has one,
// else the selected region.
const model::Region* target_region(const EditController& ctl, uint64_t aim) {
    return aim != kNoId ? region_by_id(ctl, aim) : selected_region(ctl);
}

// The row of the region the editor acts on, or -1.
int target_track(const EditController& ctl, uint64_t aim) {
    const model::Region* r = target_region(ctl, aim);
    if (r == nullptr) return -1;
    if (aim == kNoId) return ctl.selection().track;
    const model::TrackEdit* track = nullptr;
    find_region(ctl.snapshot(), r->id, &track);
    return track != nullptr ? track_index(ctl.snapshot(), track->id) : -1;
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
                                                       std::function<std::string()> folder,
                                                       std::shared_ptr<const uint64_t> aim) {
    if (!aim) aim = std::make_shared<uint64_t>(kNoId);
    auto capture = [&edit, aim, folder = std::move(folder)](PitchCapture& cap, std::string& why) {
        const model::Region* r = target_region(edit, *aim);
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
        if (!tunable_channels(r->channels, r->name, why)) return false;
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
        cap.load = [wav = dir + "/" + take.path, start = take.start, length = take.length,
                    channels = r->channels.size()](PitchCapture& c, std::string& error) {
            return read_take_mono(wav, start, length, channels, c.mono, c.region.rate, error);
        };
        return true;
    };
    // Read at each question, not once: the engine's Hello can change.
    auto capability = [&engine] {
        const EngineInfo& info = engine.info();
        return ui_pitch::pitch_capability(info.implemented_commands, info.capabilities);
    };
    auto panel = std::make_unique<PitchPanelController>(std::move(capture), std::move(capability));
    panel->setHasRegion([&edit, aim] { return target_region(edit, *aim) != nullptr; });
    panel->setRegionKey([&edit, aim] {
        const model::Region* r = target_region(edit, *aim);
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

// Plays a rendered phrase through the engine's preview voice (ADR-0260), which
// is alone on the output and leaves the session as it is.
class PhrasePlayer {
public:
    PhrasePlayer(ShellModel& shell, std::function<void(const std::string&)> refused)
        : shell_(shell), refused_(std::move(refused)) {}
    ~PhrasePlayer() {
        std::error_code ec;
        for (int i = 0; i < kFiles; ++i) std::filesystem::remove(file(i), ec);
    }

    bool offered() const {
        const auto& caps = shell_.engineAdapter().info().capabilities;
        return std::find(caps.begin(), caps.end(), api::kCapabilityLoopPreview) != caps.end();
    }

    bool play(const std::vector<float>& mono, uint32_t rate, std::string& why) {
        if (!offered()) {
            why = "This engine cannot play a phrase on its own; Apply and press Play to hear it";
            return false;
        }
        // The engine may still be reading the last one.
        next_ = (next_ + 1) % kFiles;
        api::LoopPreviewRequest q;
        q.path = file(next_).u8string();
        WavWriter w;
        if (!w.open(q.path, rate, 1, WavWriter::Format::Float32, 0) ||
            !w.write(mono.data(), mono.size()) || !w.close()) {
            why = "The phrase could not be written to " + q.path;
            return false;
        }
        follow_replies();
        CommandContext ctx;
        ctx.argument = api::encode_loop_preview_argument(q);
        seq_ = shell_.engineAdapter().send(api::kCommandStartLoopPreview, ctx);
        playing_ = true;
        return true;
    }

    void stop() {
        if (!playing_) return;
        playing_ = false;
        shell_.engineAdapter().send(api::kCommandStopLoopPreview, CommandContext());
    }

private:
    static constexpr int kFiles = 4;

    static std::filesystem::path file(int i) {
        const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
        std::error_code ec;
        const std::filesystem::path dir =
            runtime.isEmpty() ? std::filesystem::temp_directory_path(ec)
                              : std::filesystem::u8path(runtime.toStdString());
        return dir / ("sonora-phrase-" + std::to_string(QCoreApplication::applicationPid()) + "-" +
                      std::to_string(i) + ".wav");
    }

    // The loop browser listens to the same command, and is attached after this
    // editor: joined at the first phrase, passing its replies on.
    void follow_replies() {
        if (following_) return;
        following_ = true;
        shell_.setReplyHook(
            api::kCommandStartLoopPreview,
            [previous = shell_.replyHook(api::kCommandStartLoopPreview),
             alive = std::weak_ptr<int>(alive_), this](const CommandOutcome& r) {
                if (previous) previous(r);
                if (alive.expired() || r.seq != seq_ || r.result == DispatchResult::Ok) return;
                playing_ = false;
                refused_(r.message.empty() ? "The engine would not play the phrase" : r.message);
            });
    }

    ShellModel& shell_;
    std::function<void(const std::string&)> refused_;
    std::shared_ptr<int> alive_ = std::make_shared<int>(0);
    int next_ = 0;
    uint64_t seq_ = 0;
    bool playing_ = false;
    bool following_ = false;
};

AlignSpan span_of(const ui_pitch::PitchRegion& r) {
    AlignSpan s;
    s.region = static_cast<model::Id>(r.id);
    s.position = static_cast<model::Frames>(r.position);
    s.length = static_cast<model::Frames>(r.length);
    return s;
}

PitchHost window_host(SessionModel& session, ShellModel& shell, PitchPanelController* panel) {
    PitchHost host;
    auto phrases = std::make_shared<PhrasePlayer>(
        shell, [panel](const std::string& why) { panel->listenRefused(why); });
    host.listen = [phrases](const std::vector<float>& mono, uint32_t rate, std::string& why) {
        return phrases->play(mono, rate, why);
    };
    host.hush = [phrases] { phrases->stop(); };
    host.align = [&session](const ui_pitch::PitchRegion& r) {
        return align_choices(session.controller().snapshot(), session.engineFolder().toStdString(),
                             span_of(r));
    };
    host.beats = [&session](const ui_pitch::PitchRegion& r) {
        return grid_places(session.controller().snapshot().settings, span_of(r),
                           model::kTicksPerQuarter);
    };
    host.play = [&shell](uint64_t frame) {
        shell.invokeWith(QStringLiteral("transport.locate"), -1, QString::number(frame));
        shell.invoke(QStringLiteral("transport.play"), -1);
    };
    host.stop = [&shell, phrases] {
        phrases->stop();
        shell.invoke(QStringLiteral("transport.stop"), -1);
    };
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

// Which sources are tuned copies. Each is asked of the disk once, so a redraw
// of the session costs no file system pass. Source paths are relative and two
// sessions reuse the take names, so the answers belong to one folder; they are
// also forgotten when a session opens and when a render lands.
class TunedSources {
public:
    bool has(const std::string& dir, const std::string& path) {
        if (dir != dir_) {
            known_.clear();
            dir_ = dir;
        }
        if (dir.empty()) return false;
        const auto found = known_.find(path);
        if (found != known_.end()) return found->second;
        return known_[path] = ui_pitch::is_tuned_source(dir, path);
    }
    void forget() { known_.clear(); }

private:
    std::string dir_;
    std::unordered_map<std::string, bool> known_;
};

PitchTracks window_tracks(SessionModel& session, PitchPanelController* panel, QQuickItem* root,
                          std::shared_ptr<TunedSources> sources,
                          std::shared_ptr<uint64_t> aim) {
    const TunedSource tuned = [&session, sources](const std::string& path) {
        return sources->has(session.engineFolder().toStdString(), path);
    };
    PitchTracks tracks;
    tracks.audio = [&session](int track) {
        const auto& all = session.controller().snapshot().edit->tracks;
        return track >= 0 && track < static_cast<int>(all.size()) &&
               all[static_cast<std::size_t>(track)]->kind == model::TrackKind::Audio;
    };
    tracks.region_track = [&session, aim] { return target_track(session.controller(), *aim); };
    tracks.aim = [aim](uint64_t region) { *aim = region; };
    tracks.tuned = [&session, tuned] {
        return tuned_tracks(session.controller().snapshot(), tuned);
    };
    tracks.select_tuned = [&session, tuned](int track) {
        const EditController& edit = session.controller();
        const model::Region* now = selected_region(edit);
        const model::Id selected =
            now != nullptr && edit.selection().track == track ? now->id : kNoId;
        const model::Id id = tuned_region(edit.snapshot(), track, selected, tuned);
        return id != kNoId && (id == selected || session.pickRegion(id));
    };
    tracks.open = [panel, root] { panel->open(root); };
    tracks.notice = [&session](const std::string& why) {
        emit session.heldNotice(QString::fromStdString(why));
    };
    return tracks;
}

}  // namespace

std::unique_ptr<PitchPanelController> attach_pitch_panel(QQuickItem* root, SessionModel& session,
                                                         ShellModel& shell,
                                                         CommandRegistry& local) {
    auto aim = std::make_shared<uint64_t>(kNoId);
    auto panel = make_pitch_panel(session.controller(), shell.engineAdapter(),
                                  [&session] { return session.engineFolder().toStdString(); },
                                  aim);
    panel->setSink(std::make_unique<EngineSink>(shell.engineAdapter()));
    panel->setHost(window_host(session, shell, panel.get()));
    panel->setRunner([owner = panel.get()](std::function<void()> work,
                                           std::function<void()> done) {
        run_in_a_thread(owner, std::move(work), std::move(done));
    });
    auto tuned = std::make_shared<TunedSources>();
    panel->setTracks(window_tracks(session, panel.get(), root, tuned, aim));
    QObject::connect(&session, &SessionModel::sessionOpened, panel.get(),
                     [p = panel.get(), tuned] {
                         tuned->forget();
                         p->sessionOpened();
                     });
    for (const auto changed : {&SessionModel::contentChanged, &SessionModel::engineFolderChanged}) {
        QObject::connect(&session, changed, panel.get(),
                         [p = panel.get()] { p->refreshTunedTracks(); });
    }
    // A reply that will not come must not leave the editor waiting for it.
    QObject::connect(&shell, &ShellModel::engineAliveChanged, panel.get(), [p = panel.get(), &shell] {
        if (!shell.engineAlive()) p->engineLost();
    });
    // The badge and the Undo button follow the session's history.
    QObject::connect(&session, &SessionModel::contentChanged, panel.get(), [p = panel.get()] {
        if (p->panel() != nullptr && p->panel()->isVisible()) p->refresh();
    });
    // The shell outlives the controller (main declares it first) and must not
    // call a freed one: the hook goes when the controller does, and a QPointer
    // covers the reply already in flight.
    QPointer<PitchPanelController> guarded(panel.get());
    shell.setReplyHook(ui_pitch::kSampleEditCommand, [guarded, tuned](const CommandOutcome& r) {
        if (!guarded) return;
        guarded->applyReply(r.seq, r.result == DispatchResult::Ok, r.message);
        // The render may have reached the session before its edit list did.
        tuned->forget();
        guarded->refreshTunedTracks();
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
    panel->refreshTunedTracks();
    root->setProperty("pitchPanel", QVariant::fromValue(panel.get()));
    return panel;
}

}  // namespace sonora::ui
