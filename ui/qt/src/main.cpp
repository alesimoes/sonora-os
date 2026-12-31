// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-ui: the Qt 6 interface, a separate process from the engine
// (ADR-0007 §3). It reaches the engine through EngineAdapter on the control
// API (control_adapter.h): the real engine on its socket when one is
// listening (ui/client's SocketEngine), FakeEngine, the provider's fake with
// a synthetic signal on every input, when none is or with --fake-engine.
// The session it edits is the engine's document, replicated here
// (ReplicaDocument behind TimelineDocument, the model seam).
#include <QCommandLineParser>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QSettings>
#include <QImage>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QTimer>
#include <algorithm>
#include <functional>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>

#include "assistant_hookup.h"
#include "boot_splash.h"
#include "loading_hookup.h"
#include "startup_reveal.h"
#include "refx_process_source.h"
#include "audio_device_controls.h"
#include "audio_output_controls.h"
#include "interfaces_hookup.h"
#include "control_adapter.h"
#include "engine_wait.h"
#include "engine_tracks_link.h"
#include "panel_settings_qt.h"
#include "key_router.h"
#include "keymap_profiles.h"
#include "loudness/alarm_settings_qt.h"
#include "loudness/loudness_monitor_model.h"
#include "loudness/reference_hookup.h"
#include "measure.h"
#include "peak_source.h"
#include "ltc_sync_hookup.h"
#include "ltc_sync_model.h"
#include "missing_media_model.h"
#include "unused_media_host.h"
#include "preferences.h"
#include "qt_keys.h"
#include "refusal_page.h"
#include "insert_shortcuts.h"
#include "register_types.h"
#include "render_path.h"
#include "roll_drag.h"
#include "replica_document.h"
#include "sample_window.h"
#include "scenes/screenshot_scene.h"
#include "session_model.h"
#include "session_restore.h"
#include "instance_host.h"
#include "unsaved_offer.h"
#include "stem_split_controller.h"
#include "strip_peaks_follow.h"
#ifdef SONORA_UI_TONE_MATCH
#include "tone_match_controller.h"
#include "tone_slots_hookup.h"
#endif
#ifdef SONORA_UI_SYNC_TRACKS
#include "sync_tracks_controller.h"
#endif
#ifdef SONORA_UI_VOCAL_GLUE
#include "vocal_glue_controller.h"
#endif
#ifdef SONORA_UI_MIX_BALANCE
#include "mix_balance_bounce_host.h"
#include "mix_balance_controller.h"
#endif
#ifdef SONORA_UI_GUITAR_REBUILD
#include "guitar_rebuild_wiring.h"
#endif
#ifdef SONORA_UI_GUITAR_LAYER
#include "guitar_layer_wiring.h"
#endif
#ifdef SONORA_UI_DRUM_KIT
#include "drum_kit_wiring.h"
#endif
#ifdef SONORA_UI_ROOT_MAP
#include "root_map_controller.h"
#endif
#ifdef SONORA_UI_MASTER_ASSISTANT
#include "master_assistant_controller.h"
#endif
#ifdef SONORA_UI_FINISHER_TIPS
#include "finisher_tips_controller.h"
#endif
#if defined(SONORA_UI_MASTER_CONSOLE) && defined(SONORA_UI_MIX_BALANCE)
#include "master_console_wiring.h"
#endif
#include "agent_panel_controller.h"
#include "shell_model.h"
#include "sonora/api/plugin_files.h"
#include "sonora/api/fake_engine.h"
#include "sonora/api/render.h"
#include "sonora/client/socket_engine.h"
#include "sonora/peak_file.h"
#include "sonora/platform/ipc.h"
#include "sonora/version.h"
#include "plugin_preset_files.h"
#include "sonora/presets/disk_preset_files.h"
#include "sonora/presets/param_preset_library.h"
#include "theme.h"
#include "capture.h"
#include "timeline_document.h"
#include "about_model.h"
#include "phone_share_host.h"
#include "run_modes.h"
#include "engine_link.h"
#include "app_options.h"
#include "demo_session.h"
#include "synthetic_session.h"
#include "update_host.h"
#include "loop_browser_host.h"
#include "track_view_model.h"
#include "track_views_follow.h"
#include "track_filter_model.h"
#include "track_views.h"
#include "session_rate_switch.h"
#include "transport_model.h"
#include "window_escape.h"
// Only where ui/pitch is configured (the Linux build), as the pitch scenes.
#if __has_include("sonora/ui_pitch/pitch_panel.h")
#include "pitch_panel_hookup.h"
#define SONORA_UI_PITCH_ENTRY 1
#endif

using namespace sonora;
using namespace sonora::ui;

namespace {

// Exit status for "this display cannot run the interface". The unit lists it
// in RestartPreventExitStatus=, so the failure goes to OnFailure= (the unit
// switches to tty2; the terminal UI runs there only from ADR-0010 stage 2)
// instead of a restart loop. Keep in step with sonora-ui.service.
constexpr int kExitUnfitDisplay = 3;

struct App {
    Options opt;
    ShellModel* model = nullptr;
};

void on_render_path(const RenderPath& p, void* ctx) {
    auto* app = static_cast<App*>(ctx);
    // ADR-0006: lowering the meter rate to protect the callback is always
    // acceptable. A CPU rasteriser gets half the rate unless told otherwise.
    if (app->opt.meter_hz == 0 && p.software) app->model->setMeterHz(30);
}

// The refusal page in place of the windows, until the window is closed (not
// on the appliance, where nothing closes it). Exits 1 then: the interface
// never ran.
int show_refusal(QGuiApplication& app, const Options& opt, const QString& reason) {
    register_types();   // the page's Theme
    QQuickView view;
    view.setTitle(QStringLiteral("Sonora"));
    QString why;
    if (!load_refusal_page(view, reason, why)) {
        std::fprintf(stderr, "sonora-ui: %s\n", qPrintable(why));
        return 1;
    }
    QObject::connect(view.engine(), &QQmlEngine::quit, &app, &QCoreApplication::quit);
    // Under --kiosk the compositor's window rule maximizes us (ADR-0010 section 2);
    // asking for full screen as well would fight it.
    if (!opt.kiosk) view.resize(1280, 720);
    view.show();
    app.exec();
    return 1;
}

}  // namespace

int main(int argc, char** argv) {
    // Before the application, which would want a display the screenshot
    // script's caller does not have.
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--list-scenes") == 0) {
            for (const ShotScene& s : registered_scenes()) {
                std::printf("%s%s%s\n", qPrintable(s.name), s.args.isEmpty() ? "" : " ",
                            qPrintable(s.args));
            }
            return 0;
        }
    }
    if (const int status = sonora::ui::hand_over_main(argc, argv); status >= 0) return status;
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("sonora-ui"));
    // The Wayland app_id the compositor's window rule matches (ADR-0010 section 2).
    QGuiApplication::setDesktopFileName(QStringLiteral("sonora-ui"));
    QElapsedTimer since_start;
    since_start.start();

    App a;
    if (!parse_options(app, a.opt)) return 2;
    // The kiosk has no fallback path inside the UI: a Qt that came up on xcb
    // or offscreen means the compositor is not there, and retrying cannot
    // help. The unit goes to the terminal UI instead (ADR-0010 section 4).
    if (a.opt.kiosk && app.platformName() != QLatin1String("wayland")) {
        std::fprintf(stderr, "sonora-ui: unfit display: platform is %s, not wayland\n",
                     qPrintable(app.platformName()));
        return kExitUnfitDisplay;
    }

    // --keymap wins; else the profile chosen in the Keys menu last time;
    // else the built-in default.
    const std::string profiles_dir =
        keymap_dir(a.opt.keymap_dir.toStdString(), a.opt.keymap.toStdString(),
                   QCoreApplication::applicationDirPath().toStdString());
    const std::string remembered_at = remembered_profile_path();
    StartupProfile start =
        startup_profile(a.opt.keymap.toStdString(), remembered_at, profiles_dir);
    std::string profile = start.file;
    const std::string refusal = start.refusal;
    const KeyMap keymap = std::move(start.map);
    if (!refusal.empty()) std::fprintf(stderr, "sonora-ui: %s\n", refusal.c_str());
    std::string keymap_dir_notice;
    if (!a.opt.keymap_dir.isEmpty() && profiles_dir.empty()) {
        keymap_dir_notice = "no key map folder at " + a.opt.keymap_dir.toStdString() +
                            ": the Keys menu offers the built-in keys only";
        std::fprintf(stderr, "sonora-ui: %s\n", keymap_dir_notice.c_str());
    }

    // Up from here until the main window has drawn. Never in a picture or a
    // measurement.
    const bool splash_wanted = a.opt.scene == nullptr && a.opt.screenshot.isEmpty() &&
                               !a.opt.capture_size.isValid() && a.opt.measure_s <= 0;
    register_types();   // the splash's Theme
    BootSplash splash(splash_wanted, a.opt.kiosk, QString::fromLatin1(sonora::version::kProductName),
                      QString::fromLatin1(sonora::version::version()));
    splash.say(QStringLiteral("Connecting to the engine"), 0.05);

    // The real engine when one listens; the fake otherwise (engine_link.h).
    EngineLink engine_link_;
    if (const int status = open_engine_link(
            a.opt, engine_link_,
            [&app, &a, &splash](const QString& reason) {
                splash.hide();
                return show_refusal(app, a.opt, reason);
            },
            [&splash]() { splash.hide(); });
        status >= 0) {
        return status;
    }
    const std::unique_ptr<api::EngineControl>& backend = engine_link_.backend;
    api::testing::FakeEngine* const fake = engine_link_.fake;
    client::SocketEngine* const socket = engine_link_.socket;
    const std::string& engine_notice = engine_link_.notice;
    ControlAdapter engine(*backend);
    std::string error;
    if (!engine.connect(error)) {
        std::fprintf(stderr, "sonora-ui: %s\n", error.c_str());
        // Any other failure exits, and the unit's restart is the retry that
        // can fix it. A version refusal cannot be fixed by retrying, and an
        // exit would put the appliance on a black screen restarted for ever.
        if (socket != nullptr && socket->refused_version()) {
            splash.hide();
            return show_refusal(app, a.opt, QString::fromStdString(error));
        }
        return 1;
    }
    if (socket != nullptr) engine.setLinkError([socket]() { return socket->link_problem(); });
    if (a.opt.engine_dies_after_s >= 0) {
        if (fake != nullptr) {
            // Same clock the fake engine reads.
            const auto now = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                 std::chrono::steady_clock::now().time_since_epoch())
                                 .count();
            fake->die_at(static_cast<uint64_t>(now) +
                         static_cast<uint64_t>(a.opt.engine_dies_after_s * 1e9));
        } else {
            std::fprintf(stderr, "sonora-ui: --engine-dies-after is the fake engine's; ignored\n");
        }
    }

    // The session is the engine's document. Until its first Snapshot is
    // read (the first tick) empty tracks, one per input, stand in. With
    // --demo, synthetic regions laid out like a tracking session are sent
    // to the engine as the session to open, and the Edit window says the
    // audio is synthetic.
    const uint32_t rate = engine.info().sample_rate;
    // One per input, not one per engine track: track_count is the engine's
    // capacity (ADR-0271).
    const uint32_t start_tracks = engine.info().input_count != 0
                                      ? std::min(engine.info().input_count, engine.info().track_count)
                                      : engine.info().track_count;
    ReplicaDocument document(
        [&engine](const api::ModelRequest& r) { return engine.submitModel(r); },
        make_empty_session(start_tracks, rate));
    document.set_max_snapshot_bytes(a.opt.max_snapshot_mib << 20);
    // On the fake engine the demo has inserts too, from its scripted catalog;
    // a real engine's catalog is its own, so there the demo has none.
    sonora::model::Id demo_crash = 0;
    if (a.opt.demo) {
        std::string why;
        sonora::model::Snapshot demo = make_demo_session(start_tracks, rate);
        if (a.opt.scene != nullptr && a.opt.scene->tempo_map) add_demo_tempo_map(demo);
        add_demo_sends(demo);
        if (fake != nullptr) {
            demo_crash = add_demo_inserts(demo);
            if (a.opt.scene != nullptr && a.opt.scene->cabinet) add_demo_cabinet(demo);
            fake->script_plugin_latency(api::testing::fake_catalog()[2].id, 64);
        }
        if (a.opt.synthetic) {
            // The idle scenario is an engine with nothing patched: the fake's
            // moving tones would keep every meter, rightly, repainting each
            // tick, and the number measured would be the tones, not the idle.
            if (fake != nullptr && a.opt.profile == QStringLiteral("idle")) {
                for (uint32_t ch = 0; ch < start_tracks; ++ch) fake->script_peak(ch, 0.0f);
            }
            add_synthetic_load(demo);
            std::fprintf(stderr, "sonora-ui: synthetic session: %d tracks, digest %s\n", a.opt.tracks,
                         synthetic_digest(demo).c_str());
        }
        if (!document.reset(std::move(demo), why)) {
            std::fprintf(stderr, "sonora-ui: the demo session: %s\n", why.c_str());
        }
    }
    // The real engine writes its takes' overviews as they close and the
    // window reads them (FilePeakSource); the fake engine and the demo have
    // no audio on disk, so those stay synthetic and the window says so.
    const bool synthetic_audio = fake != nullptr || a.opt.demo;
    SyntheticPeakSource synthetic_peaks(rate, 120.0);
    SessionModel* session_for_peaks = nullptr;
    FilePeakSource file_peaks(
        [&document, &session_for_peaks](sonora::model::Id id, FilePeakSource::Located& out) {
            if (session_for_peaks == nullptr || session_for_peaks->engineFolder().isEmpty()) {
                return false;
            }
            for (const sonora::model::Source& s : document.snapshot().sources->sources) {
                if (s.id != id) continue;
                const std::string dir = session_for_peaks->engineFolder().toStdString();
                out.wav = dir + "/" + s.path;
                out.peak = sonora::peak_file_path(dir, s.path);
                out.length = s.length;
                return true;
            }
            return false;
        },
        [&session_for_peaks]() {
            if (session_for_peaks == nullptr) return;
            SessionModel* target = session_for_peaks;
            QMetaObject::invokeMethod(target, [target]() { target->peaksReady(); },
                                      Qt::QueuedConnection);
        });
    const PeakSource& peaks = synthetic_audio ? static_cast<const PeakSource&>(synthetic_peaks)
                                              : static_cast<const PeakSource&>(file_peaks);
    // The sample view's samples (ADR-0096 §2): read from the session's WAVs
    // on the source's own thread. The fake engine and the demo have no audio
    // on disk, so a sine stands in, as the synthetic overview does.
    FakeSampleSource synthetic_samples(FakeSampleSource::Shape::Sine, 96, 0.6f);
    FileSampleSource file_samples(
        [&document, &session_for_peaks](sonora::model::Id id, FileSampleSource::Located& out) {
            if (session_for_peaks == nullptr) return false;
            return FileSampleSource::locate_in(*document.snapshot().sources,
                                               session_for_peaks->engineFolder().toStdString(),
                                               id, out);
        },
        [&session_for_peaks]() {
            if (session_for_peaks == nullptr) return;
            SessionModel* target = session_for_peaks;
            QMetaObject::invokeMethod(target, [target]() { target->peaksReady(); },
                                      Qt::QueuedConnection);
        });
    SessionModel session(document, peaks, synthetic_audio);
    session_for_peaks = &session;
    session.controller().set_sample_source(
        synthetic_audio ? static_cast<const SampleSource*>(&synthetic_samples) : &file_samples);
    if (!a.opt.sessions_dir.isEmpty()) session.setSessionsDir(a.opt.sessions_dir);
    session.setPreferencesFile(default_preferences_file());
    session.setNativeFileDialogAllowed(!a.opt.kiosk);
    document.on_refused = [&session](const std::string& why) {
        emit session.notice(QString::fromStdString(why));
    };
    engine.setFolderSink([&session](const std::string& folder, bool untitled) {
        session.setEngineFolder(QString::fromStdString(folder), untitled);
    });
    // Setup > Preferences' engine rows (ADR-0204): what the engine reports,
    // and the sets it is asked for. The fake engine has no settings path, so
    // there the rows say so instead of waiting for an answer.
    EngineSettingsControls engine_settings;
    engine_settings.set_sender([&engine](const api::EngineSettingsSet& set) {
        return engine.send_settings(set);
    });
    engine.setSettingsSink([&engine_settings, &session](const api::EngineSettingsReport& report) {
        engine_settings.on_report(report);
        // Sessions saved in the record folder are found by File > Open.
        session.setRecordFolder(QString::fromStdString(report.settings.record_folder));
    });
    // Setup > Preferences > Audio device (ADR-0248): the engine's devices,
    // and the one it is asked to move the stream to.
    AudioDeviceControls audio_devices;
    audio_devices.set_link(
        [&engine](const std::string& command, const std::string& argument) {
            CommandContext ctx;
            ctx.argument = argument;
            return engine.send(command, ctx);
        },
        [&engine]() {
            const auto& caps = engine.info().capabilities;
            return std::find(caps.begin(), caps.end(), api::kCapabilityAudioDevice) != caps.end();
        });
    AudioOutputControls audio_output;
    audio_output.set_link(
        [&engine](const std::string& command, const std::string& argument) {
            CommandContext ctx;
            ctx.argument = argument;
            return engine.send(command, ctx);
        },
        [&engine]() {
            const auto& caps = engine.info().capabilities;
            return std::find(caps.begin(), caps.end(), api::kCapabilityAudioOutput) != caps.end();
        });
    // Set once the Mix models exist: the device's outputs and names changed.
    std::function<void()> device_changed;
    engine.setDeviceSink([&audio_devices, &audio_output, &device_changed](const api::EngineEvent& e) {
        std::string why;
        api::AudioOutputReport output;
        if (api::from_event(e, output, why)) {
            audio_output.on_report(output);
            return;
        }
        api::AudioDeviceReport report;
        if (api::from_event(e, report, why)) {
            audio_devices.on_report(report);
            audio_output.on_devices(report);
        }
        if (device_changed) device_changed();
    });
    // Setup > Sync (ADR-0124 amendment of 2026-11-15): LTC chase and
    // generate. The engine's LtcSync event is the authority; the window's
    // picks go out as sync.ltc.set.
    LtcSyncModel ltc_sync;
    wire_ltc_sync(ltc_sync, engine);
    engine.setModelSink([&document, &session](const std::vector<api::ModelUpdate>& updates,
                                              const std::vector<api::CommandReply>& replies) {
        if (document.receive(updates, replies)) session.documentUpdated();
    });
    document.on_load_abandoned = [&session](const std::string& refused, bool later_load) {
        if (refused.empty()) {
            session.openWasLost();
        } else {
            session.openWasRefused(QString::fromStdString(refused), later_load);
        }
    };
    // Fader rides are heard through ParameterChange and saved at release.
    // The fake engine plays nothing, and the Mix window says so.
    MixModel mixer(
        session,
        [&engine](uint32_t track, sonora::api::ParamId param, float value,
                  sonora::api::Gesture gesture) {
            engine.send_track_param(track, param, value, gesture);
        },
        [&engine]() { return engine.info().track_count; }, fake == nullptr);
    InsertModel inserts(document, session);
    QSettingsPanelSettings panel_settings;
    inserts.setPanelSettings(&panel_settings);
    sonora::presets::DiskPresetFiles preset_files;
    sonora::presets::ParamPresetLibrary plugin_presets(factory_param_presets, user_param_preset_root(), preset_files);
    inserts.setPresetLibrary(&plugin_presets);
    SendModel sends(document, session);
    device_changed = [&sends]() { sends.deviceChanged(); };
    sends.setLiveSender([&engine](bool aux, model::Id id, float linear) {
        if (aux) engine.send_aux_gain(id, linear);
        else engine.send_send_level(id, linear);
    });
    sends.setAuxToucher([&engine](model::Id bus, float linear, api::Gesture gesture) {
        engine.send_aux_gain(bus, linear, gesture);
    });
    mixer.setBusSender(
        [&engine](sonora::model::Id id, float linear) { engine.send_aux_gain(id, linear); });
    inserts.controller().set_param_sender(
        [&engine](sonora::model::Id insert, const std::string& key, float value) {
            engine.send_plugin_parameter(insert, key, value);
        });
    if (socket != nullptr) {
        engine.watchConnection(
            [socket]() { return socket->connected() ? socket->greetings() : 0; },
            [&document, &session, &inserts](bool up) {
                // A new connection replays the faults that still stand.
                if (up) inserts.onLinkReplaced();
                if (document.set_link(up)) session.documentUpdated();
            });
    }

    KeyRouter router(keymap, engine.info().implemented_commands,
                     [&engine](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     });
    // app.quit is the interface's own under ADR-0007 §3/§5: it closes this
    // process and nothing else. The engine, and any take, carry on; on the
    // appliance the UI's unit starts it again. Whether it should instead
    // close the session or power the machine off is not decided here.
    router.local().install("app.quit", [](const CommandContext&) {
        QTimer::singleShot(0, qApp, &QCoreApplication::quit);
        return true;
    });
    session.installCommands(router.local());
    InsertShortcuts insert_shortcuts(inserts, session);
    insert_shortcuts.installCommands(router.local());
    // Where the counters are, read from the same session and the same
    // insertion point as SessionModel's.
    TransportModel transport(
        [&session]() -> const sonora::model::SessionSettings& {
            return session.controller().snapshot().settings;
        },
        [&session]() { return session.controller().selection().insertion; });
    transport.installCommands(router.local());
    router.setSelection([&session]() { return session.selectedTrackForCommands(); });
    router.setRefusal([&session](const std::string& command) { return session.commandRefusal(command); });
    // Pro Tools plays a timeline selection, with pre- and post-roll.
    router.setPlayRange([&session]() {
        const auto& sel = session.controller().selection();
        return play_range_argument(sel.start, sel.end);
    });
    const std::vector<std::string> notices =
        router.prepare(qt_device_chords(qt_scan_codes_are_xkb(QGuiApplication::platformName())));

    ShellModel model(engine, router);
    follow_strip_peaks(session, model);
    a.model = &model;
    router.setRecordPunchesSelection([&session, &transport, &model]() {
        TransportSnapshot t;
        const auto& sel = session.controller().selection();
        return !transport.quickPunch() && sel.end > sel.start && model.readTransport(t) &&
               t.state == TransportMode::Stopped;
    });
    // Play starts at the insertion point the counter shows; Return moves it.
    router.setPlayFrom([&session, &model]() -> int64_t {
        TransportSnapshot t;
        if (!model.readTransport(t) || t.state != TransportMode::Stopped) return -1;
        const int64_t at = session.controller().selection().insertion;
        return static_cast<int64_t>(t.playhead_frames) == at ? -1 : at;
    });
    router.setLocated([&session](int64_t frame) { session.controller().set_insertion(frame); });
    QObject::connect(&session, &SessionModel::openNotice, &model, &ShellModel::setOpenNotice);
    // On stderr too: a session launched from a terminal or a script has no
    // one at the notice, and the engine's refusal comes after the open.
    QObject::connect(&session, &SessionModel::openNotice, &session, [](const QString& text) {
        if (!text.isEmpty()) std::fprintf(stderr, "sonora-ui: %s\n", qPrintable(text));
    });
    link_engine_tracks(model, session, engine);
    QObject::connect(&session, &SessionModel::heldNotice, &model, &ShellModel::addNotice);
    // The Out chooser lists the device's own outputs, by its own names (ADR-0273).
    sends.setDevice([&model]() { return model.deviceOutputInfo(); });
    session.setDevice([&model]() { return model.deviceOutputInfo(); });
    QObject::connect(&model, &ShellModel::engineFormatChanged, &sends, &SendModel::deviceChanged);
    QObject::connect(&model, &ShellModel::engineAliveChanged, &sends, &SendModel::deviceChanged);
    QObject::connect(&model, &ShellModel::sessionFolder, &session, &SessionModel::setEngineFolder);
    // Setup > I/O Setup: the inputs the engine says are connected, the
    // outputs it opened, and this machine's names for them.
    IoSetupModel io(document, session);
    io.setEngine(
        [&model]() {
            TransportSnapshot t;
            return model.readTransport(t) ? static_cast<int>(t.inputs_connected) : -1;
        },
        [&model]() { return model.deviceOutputs(); }, [&model]() { return model.recording(); },
        [&model](int index) {
            const QList<bool> armed = model.armed();
            return index >= 0 && index < armed.size() && armed[index];
        });
    io.setNamesFile(io_names_path());
    // A channel not renamed shows the label of a known interface ("ADAT 1"),
    // which follows the device the engine reports in use.
    io.setDevice([&audio_devices]() { return audio_devices.report().current; });
    QObject::connect(&audio_devices, &AudioDeviceControls::changed, &io, &IoSetupModel::refresh);
    link_transport(model, session, transport);
    link_marker_locate(model, session);
    link_rate_switch(model, session);
    session.setLayoutsFile(default_layouts_file());
    session.setMarkerViewsFile(a.opt.demo ? QString() : default_marker_views_file());
    // Quick Swipe follows the key map the operator comes from (ADR-0031 §3):
    // on under Logic's, off under Pro Tools'; a toggle holds until the profile changes.
    QObject::connect(&model, &ShellModel::keymapChanged, &session,
                     [&model, &session, last = QString()]() mutable {
                         const QString now = model.profileName();
                         if (now == last) return;
                         last = now;
                         session.controller().set_quick_swipe(
                             now.contains(QStringLiteral("Logic"), Qt::CaseInsensitive));
                     });
    // The plug-in manager (ADR-0065): its commands go the way a key's do, so
    // a refusal reaches the status line; favourites stay in this process.
    FileFavouritesStore favourites_store(default_favourites_file());
    PluginFavourites favourites(favourites_store);
    PluginManagerModel plugin_manager(
        favourites,
        {[&model](const std::string& command, const std::string& argument) {
             model.invokeWith(QString::fromStdString(command), -1, QString::fromStdString(argument));
         },
         [&model](const std::string& command) { return model.implemented(QString::fromStdString(command)); }});
    {
        std::string why;
        if (!favourites.load(why)) {
            const QString text = QStringLiteral("Plug-in favourites were not read: ") + QString::fromStdString(why);
            model.addNotice(text);
            plugin_manager.hold(text);
        }
    }
    // Track heights and Show/Hide Tracks (ADR-0106): per machine, by session id.
    // A demo keeps its views in memory: a picture must not write the machine's file.
    TrackViews track_store(a.opt.demo ? std::string() : TrackViews::default_path());
    TrackViewModel track_views(
        track_store,
        {[&session]() { return session.controller().snapshot().settings.session_id; },
         [&session]() {
             return static_cast<int>(session.controller().snapshot().edit->tracks.size());
         },
         [&session](int i) -> std::uint64_t {
             const auto& ts = session.controller().snapshot().edit->tracks;
             return i >= 0 && static_cast<std::size_t>(i) < ts.size() ? ts[static_cast<std::size_t>(i)]->id : 0;
         },
         [&session](int i) -> std::string {
             const auto& ts = session.controller().snapshot().edit->tracks;
             return i >= 0 && static_cast<std::size_t>(i) < ts.size() ? ts[static_cast<std::size_t>(i)]->name : std::string();
         },
         [&model](int i) {
             const QList<bool> armed = model.armed();
             return model.engineAlive() && i >= 0 && i < armed.size() && armed[i];
         },
         [&session]() { return session.controller().chosen_tracks(); },
         [&session]() { return session.controller().view().track_height; },
         [&session]() { return session.controller().view().height; },
         [&session](int row) { session.controller().scroll_to_row(row); }});
    track_views.installCommands(router.local());
    session.controller().set_row_policy(&track_views);
    follow_session(track_views, session, model);
    session.setStripViews(&track_store);
    // A marker recall that ticks Track layout (ADR-0137): hide exactly the
    // stored tracks, show the rest. An armed track refuses to hide and stays.
    session.setMarkerTrackHider([&session, &track_views](const std::vector<std::uint64_t>& hidden) {
        const auto& ts = session.controller().snapshot().edit->tracks;
        for (std::size_t i = 0; i < ts.size(); ++i) {
            const int index = static_cast<int>(i);
            std::string why;
            if (std::find(hidden.begin(), hidden.end(), ts[i]->id) != hidden.end()) {
                track_views.hide(index, why);
            } else {
                track_views.show(index);
            }
        }
    });
    QObject::connect(&track_views, &TrackViewModel::heldNotice, &model, &ShellModel::addNotice);
    {
        std::string why;
        if (!track_store.load(why)) {
            model.addNotice(QStringLiteral("Track views were not read: ") + QString::fromStdString(why));
        }
    }
    // Made once the main window is up (attach_loading); null until then.
    std::unique_ptr<LoadingModel> loading;
    ShellModel::PluginSinks plugin_sinks;
    // The catalog can arrive before the card exists, so its state is kept.
    uint64_t catalog_generation = 1;
    plugin_sinks.catalog = [&inserts, &plugin_manager, &session, &loading,
                            &catalog_generation](const api::PluginCatalog& c) {
        catalog_generation = c.generation;
        if (loading) loading->onCatalog(c.generation);
        inserts.onCatalog(c);
        session.setBounceCatalog(c);
        plugin_manager.onCatalog(c);
    };
    plugin_sinks.fault = [&inserts](uint64_t insert, const std::string& text) {
        inserts.onFault(insert, text);
    };
    plugin_sinks.frame = [&inserts, &loading](const EngineFrame& f, bool alive) {
        inserts.onFrame(f, alive);
        if (loading) loading->onFrame(f, alive);
    };
    plugin_sinks.telemetry = [&inserts](const api::PluginTelemetry& t) { inserts.onTelemetry(t); };
    plugin_sinks.editor = [&inserts](const EngineEvent& e) { inserts.onEditorEvent(e); };
    model.setPluginSinks(std::move(plugin_sinks));
    inserts.setEditorLink(
        [&engine](const std::string& c, const CommandContext& ctx) { return engine.send(c, ctx); },
        [&engine]() {
            const auto& caps = engine.info().capabilities;
            return std::find(caps.begin(), caps.end(), api::kCapabilityPluginEditor) != caps.end();
        });
    inserts.setGraphLink(
        [&engine](const std::string& c, const CommandContext& ctx) { return engine.send(c, ctx); },
        [&engine]() {
            const auto& caps = engine.info().capabilities;
            return std::find(caps.begin(), caps.end(), api::kCapabilityPluginGraphs) != caps.end();
        });
    // The trim panel's target file (ADR-0345): plugin.file.get / set, offered
    // only when the engine announced plugin.files.
    {
        TrimFiles::Link link;
        link.available = [&engine]() {
            const auto& caps = engine.info().capabilities;
            return std::find(caps.begin(), caps.end(), api::kCapabilityPluginFiles) != caps.end();
        };
        link.send = [&engine](const std::string& c, const std::string& argument) {
            CommandContext ctx;
            ctx.argument = argument;
            return engine.send(c, ctx);
        };
        inserts.setTrimLink(std::move(link));
        const auto reply = [&inserts](const CommandOutcome& r) {
            inserts.onTrimReply(r.seq, r.result == DispatchResult::Ok, r.message);
        };
        model.setReplyHook(api::kCommandPluginFileGet, reply);
        model.setReplyHook(api::kCommandPluginFileSet, reply);
    }
    // First run, or the interface gone: with no device in use and some to
    // pick from, Preferences opens once on its own, at the device row.
    bool device_prompted = false;
    QObject::connect(&audio_devices, &AudioDeviceControls::changed, &audio_devices,
                     [&audio_devices, &session, &model, &device_prompted]() {
                         if (device_prompted || !audio_devices.needsChoice()) return;
                         device_prompted = true;
                         if (!session.preferencesOpen()) {
                             model.invoke(QStringLiteral("window.preferences"), -1);
                         }
                     });
    // New Tracks (ADR-0274) sizes its input rule by the device in use; a pick
    // in Preferences offers one mono track per input it adds, never makes them.
    session.setCaptureChannels([&audio_devices]() { return audio_devices.captureChannels(); });
    QObject::connect(&audio_devices, &AudioDeviceControls::deviceSwitched, &session,
                     &SessionModel::offerInputs);
    LoudnessModel loudness(
        // A sent command answers later, on the status line; invokeWith
        // returns true only for the interface's own, so it says nothing here.
        [&model](const QString& argument) {
            model.invokeWith(QStringLiteral("meters.reset"), -1, argument);
            return true;
        },
        [&model]() { return model.implemented(QStringLiteral("meters.reset")); });
    // AS Loudness (ADR-0354): the monitor window's model. The window being
    // open is the engine's tap being on; the alarm thresholds are the user's.
    QSettingsAlarmStore loudness_alarm_store;
    LoudnessMonitorModel::Hooks monitor_hooks;
    monitor_hooks.send_source = [&engine](MonitorKind kind, uint64_t id) {
        return engine.send_monitor_source(kind, id);
    };
    monitor_hooks.send_reset = [&engine]() { return engine.send_monitor_reset(); };
    monitor_hooks.fetch_scope = [&engine](ScopeCopy& out) { return engine.read_scope(out); };
    monitor_hooks.clock_ms = []() {
        return static_cast<int64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                        std::chrono::steady_clock::now().time_since_epoch())
                                        .count());
    };
    monitor_hooks.store = &loudness_alarm_store;
    LoudnessMonitorModel loudness_monitor(std::move(monitor_hooks));
    model.setLoudnessSink([&loudness, &loudness_monitor](const EngineFrame& f, bool alive) {
        loudness.onFrame(f, alive);
        loudness_monitor.onFrame(f, alive);
    });
    // The engine's refusals of the monitor's commands, held on its window.
    engine.setMonitorReplySink([&loudness_monitor](const std::string& command, bool ok, const std::string& message) {
        loudness_monitor.onCommandReply(command, ok, message);
    });
    QObject::connect(&session, &SessionModel::sessionOpened, &loudness, &LoudnessModel::sessionOpened);
    // The click's strip (ADR-0355): reads the replica's settings, sends the
    // three click commands, and lists the device's outputs as the Out buttons do.
    ClickModel click_strip(ClickModel::Hooks{
        [&model](const QString& command, const QString& argument) {
            model.invokeWith(command, -1, argument);
            return true;
        },
        [&model](const QString& command) { return model.implemented(command); },
        [&document]() -> const sonora::model::ClickBus& { return document.snapshot().settings.click; },
        [&model]() { return model.deviceOutputInfo(); },
        [&session](const QString& why) { session.reportRouting(false, why.toStdString()); }});
    QObject::connect(&session, &SessionModel::mixChanged, &click_strip, &ClickModel::refresh);
    QObject::connect(&model, &ShellModel::engineFormatChanged, &click_strip, &ClickModel::refresh);
    QObject::connect(&model, &ShellModel::engineAliveChanged, &click_strip, &ClickModel::refresh);
    QObject::connect(&session, &SessionModel::sessionOpened, &loudness_monitor,
                     &LoudnessMonitorModel::sessionOpened);
    QObject::connect(&session, &SessionModel::contentChanged, &loudness_monitor,
                     [&session, &loudness_monitor]() { loudness_monitor.setTrackNames(session.trackNames()); });
    loudness_monitor.setTrackNames(session.trackNames());
    // Its Reference view (ADR-0419): references, the live curve, the difference.
    const sonora::ui::ReferenceView reference_view(engine, model, session, loudness_monitor);
    // Missing audio files (ADR-0301): the engine's standing set, the Notifications
    // entries with Locate and Skip, and the hatched clips in the Edit window.
    MissingMediaModel missing_media(MissingMediaModel::Hooks{
        [&document](const sonora::model::Operation& op, std::string& why) {
            return document.submit(op, why);
        },
        [&session] { return session.engineFolder(); },
        [&model] { return model.recording(); }});
    engine.setMissingMediaSink(
        [&missing_media](const api::EngineEvent& e) { missing_media.on_event(e); });
    session.setMissingSources(&missing_media.sourceIds());
    QObject::connect(&missing_media, &MissingMediaModel::sourcesChanged, &session,
                     [&session] { session.missingSourcesChanged(); });
    QObject::connect(&session, &SessionModel::sessionOpened, &missing_media,
                     &MissingMediaModel::reset);
    // Setup > Interfaces (ADR-0289): two or more audio interfaces.
    InterfacesModel interfaces;
    wire_interfaces(interfaces, engine, session, model);
    // Setup > Mix Assistant and Settings > Assistant (ADR-0307): native plans, and
    // Claude only when the operator turned it on and stored a key.
    AssistantDeps assistant_deps = default_assistant_deps();
    // From reference... (ADR-0349): the analyzer as a child process and the
    // style registered over the engine link; without the binary the panel
    // says it is not installed.
    if (const std::string refx_exe = find_refx_analyzer(); !refx_exe.empty())
        assistant_deps.refx = std::make_unique<ProcessRefxSource>(
            refx_exe, [&engine](const std::string& command, const std::string& argument) {
                CommandContext ctx;
                ctx.argument = argument;
                return engine.send(command, ctx);
            });
    AssistantUi assistant_ui(engine, session, model, std::move(assistant_deps));
    session.setWindow(a.opt.window);
    if (!engine_notice.empty()) model.addNotice(QString::fromStdString(engine_notice));
    if (!keymap_dir_notice.empty()) model.addNotice(QString::fromStdString(keymap_dir_notice));
    // A switch in the Keys menu replaces these; the engine's stay.
    QStringList keymap_notices;
    if (!refusal.empty()) keymap_notices << QString::fromStdString(refusal);
    QStringList essentials_notices;
    for (const auto& n : notices) {
        std::fprintf(stderr, "sonora-ui: key map \"%s\": %s\n", keymap.name().c_str(), n.c_str());
        essentials_notices << QString::fromStdString(n);
    }
    model.setKeymapNotices(keymap_notices, essentials_notices);
    {
        std::vector<ProfileEntry> entries = list_profiles(profiles_dir, profile);
        // The built-in keys are listed as keymaps/default.json when that
        // file is there; it is the same map (test_keymap holds them equal).
        if (profile.empty()) {
            for (const ProfileEntry& e : entries) {
                if (e.error.empty() && e.name == KeyMap::built_in_default().name()) profile = e.file;
            }
        }
        model.setProfiles(std::move(entries), profile,
                          [remembered_at, profiles_dir](const std::string& file, std::string& why) {
                              return remember_profile(remembered_at, profiles_dir, file, why);
                          });
    }

    QQuickView view;
    view.setTitle(QStringLiteral("Sonora"));
    // On the desktop the bar draws the window controls (ADR-0250). The kiosk
    // compositor maximizes the window itself and gets no flag, so no close
    // button; a capture's frame is not part of the picture either way.
    if (!a.opt.kiosk) view.setFlags(view.flags() | Qt::FramelessWindowHint);
    view.setColor(QColor::fromRgba(theme::kWindow));
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&model)},
                               {QStringLiteral("session"), QVariant::fromValue(&session)},
                               {QStringLiteral("inserts"), QVariant::fromValue(&inserts)},
                               {QStringLiteral("sends"), QVariant::fromValue(&sends)},
                               {QStringLiteral("loudness"), QVariant::fromValue(&loudness)},
                               {QStringLiteral("clickModel"), QVariant::fromValue(&click_strip)},
                               {QStringLiteral("loudnessMonitor"), QVariant::fromValue(&loudness_monitor)},
                               {QStringLiteral("mixer"), QVariant::fromValue(&mixer)}});
    QObject::connect(view.engine(), &QQmlEngine::quit, &app, &QCoreApplication::quit);
    probe_render_path(&view, &model, on_render_path, &a);
    // A context property, not a Main.qml property: only the plugin chooser
    // reaches it, and it opens the manager over itself.
    view.rootContext()->setContextProperty(QStringLiteral("pluginManager"), &plugin_manager);
    view.rootContext()->setContextProperty(QStringLiteral("insertShortcuts"), &insert_shortcuts);
    view.rootContext()->setContextProperty(QStringLiteral("trackViews"), &track_views);
    // The strip filters (ADR-0371), read by every channel strip and header.
    TrackFilterModel track_filters(session);
    view.rootContext()->setContextProperty(QStringLiteral("trackFilters"), &track_filters);
    view.rootContext()->setContextProperty(QStringLiteral("engineSettings"), &engine_settings);
    view.rootContext()->setContextProperty(QStringLiteral("audioDevices"), &audio_devices);
    view.rootContext()->setContextProperty(QStringLiteral("audioOutput"), &audio_output);
    view.rootContext()->setContextProperty(QStringLiteral("interfaces"), &interfaces);
    view.rootContext()->setContextProperty(QStringLiteral("ltcSync"), &ltc_sync);
    view.rootContext()->setContextProperty(QStringLiteral("missingMedia"), &missing_media);
    // The Mix Agent panel (ADR-0337): present only on an engine that announces agent.control.
    sonora::ui::AgentPanelController agent_panel;
    sonora::ui::attach_agent_panel(view.rootContext(), agent_panel, engine);
    sonora::ui::attach_agent_ui_relay(engine, &model, [&model](const std::string& c, int t, const std::string& a) {
        return model.invokeWith(QString::fromStdString(c), t, QString::fromStdString(a));
    });
    assistant_ui.expose(view.rootContext());
    sonora::ui::RollDrag roll_drag;
    view.rootContext()->setContextProperty(QStringLiteral("rollDrag"), &roll_drag);
    splash.say(QStringLiteral("Building the window"), 0.15);
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    if (view.status() == QQuickView::Error) {
        for (const auto& e : view.errors()) {
            std::fprintf(stderr, "sonora-ui: %s\n", qPrintable(e.toString()));
        }
        return 1;
    }
    view.rootObject()->setProperty("transport", QVariant::fromValue(&transport));
    view.rootObject()->setProperty("io", QVariant::fromValue(&io));
    // Split into stems (ADR-0223) on the real session: its selected region,
    // its folder and the undoable importer.
    sonora::stems::WavStemWriter stem_writer;
    sonora::ui::StemSplitController stem_split(
        stem_writer, sonora::ui_stems::default_separator_factory(),
        sonora::ui::session_stem_capture(session.controller(), [&session] {
            return session.engineFolder().toStdString();
        }));
    stem_split.setHasRegion(
        [&session] { return sonora::ui::session_has_region(session.controller()); });
    view.rootObject()->setProperty("stemSplit", QVariant::fromValue(&stem_split));
#ifdef SONORA_UI_TONE_MATCH
    // Tone Match (ADR-0309): the insert menu opens it; the analyzer runs as a
    // separate process, polled from the interface thread.
    const auto tone_match = sonora::ui::attach_tone_match(
        view.rootObject(), inserts.controller(), [&session] { return session.engineFolder().toStdString(); });
    // Apply's model reaches the plugin as its "model" file slot (ADR-0345).
    // plugin.file.set has one reply hook: the trim panel's is asked first.
    {
        sonora::ui_tone_match::ModelSlotApply::Link link;
        link.available = [&engine]() {
            const auto& caps = engine.info().capabilities;
            return std::find(caps.begin(), caps.end(), api::kCapabilityPluginFiles) != caps.end();
        };
        link.send = [&engine](uint64_t insert, const std::string& slot, const std::string& path) {
            api::PluginFileSet m;
            m.insert = insert;
            m.slot = slot;
            m.path = path;
            CommandContext ctx;
            ctx.argument = api::encode_plugin_file_set(m);
            return engine.send(api::kCommandPluginFileSet, ctx);
        };
        auto* neural = tone_match->neural();
        neural->setFileLink(std::move(link));
        model.setReplyHook(api::kCommandPluginFileSet, [&inserts, neural](const CommandOutcome& r) {
            const bool ok = r.result == DispatchResult::Ok;
            if (!inserts.onTrimReply(r.seq, ok, r.message)) neural->onFileReply(r.seq, ok, r.message);
        });
    }
    // The tone library in an amp or cabinet panel and the missing-model dialog
    // (tone_slots_hookup.h). They share the plugin.file reply hooks: a set
    // reply neither they nor the trim panel sent is Tone Match's Apply.
    const auto tone_slots = sonora::ui::wire_tone_slots(
        engine, model, session, inserts, view.rootContext(),
        [neural = tone_match->neural()](uint64_t seq, bool ok, const std::string& message) {
            neural->onFileReply(seq, ok, message);
        });
#endif
#ifdef SONORA_UI_MIX_BALANCE
    // Mix Balance (ADR-0315): the Mix window opens it; each track's pre-fader
    // render is the engine's offline bounce (the host, declared first so it
    // outlives the window), the analyzer a separate process, both polled from
    // the interface thread.
    sonora::ui::MixBalanceBounceHost mix_balance_bounces(engine, model,
                                                         [&session] { return session.engineFolder().toStdString(); });
    const auto mix_balance = sonora::ui::attach_mix_balance(
        view.rootObject(), inserts.controller(),
        [&mix_balance_bounces](std::string& why) { return mix_balance_bounces.make(why); });
#endif
#ifdef SONORA_UI_GUITAR_REBUILD
    // Guitar Rebuild (ADR-0379): a strip's insert menu opens it.
    sonora::ui::GuitarRebuildWiring guitar_wiring;
    guitar_wiring.engine_folder = [&session] { return session.engineFolder().toStdString(); };
    guitar_wiring.undo_depth = [&document] { return document.history().undo_depth(); };
    guitar_wiring.undo = [&document](std::string& why) { return document.undo(why); };
#ifdef SONORA_UI_MIX_BALANCE
    guitar_wiring.make_bus = [&mix_balance_bounces](std::string& why) { return mix_balance_bounces.make_bus(why); };
#endif
    const auto guitar_rebuild = sonora::ui::wire_guitar_rebuild(view.rootObject(), inserts.controller(), engine,
                                                                model, std::move(guitar_wiring));
#endif
#ifdef SONORA_UI_GUITAR_LAYER
    // AS Guitar Layer (ADR-0381): a strip's insert menu opens it.
    sonora::ui::GuitarLayerWiring layer_wiring;
    layer_wiring.engine_folder = [&session] { return session.engineFolder().toStdString(); };
    layer_wiring.undo_depth = [&document] { return document.history().undo_depth(); };
    layer_wiring.undo = [&document](std::string& why) { return document.undo(why); };
#ifdef SONORA_UI_MIX_BALANCE
    layer_wiring.make_bus = [&mix_balance_bounces](std::string& why) { return mix_balance_bounces.make_bus(why); };
#endif
    const auto guitar_layer = sonora::ui::wire_guitar_layer(view.rootObject(), inserts.controller(), engine, model,
                                                            std::move(layer_wiring));
#endif
#ifdef SONORA_UI_ROOT_MAP
    // AS Root's note map (ADR-0413): the plug-in's panel and its slot's menu open it.
    const auto root_map = sonora::ui::attach_root_map(view.rootObject(), inserts.controller(),
                                                      [&session] { return session.engineFolder().toStdString(); });
#endif
#ifdef SONORA_UI_MASTER_ASSISTANT
    // Master Assistant (ADR-0318): the Master strip's insert menu opens it; the
    // Bounce window reads its loudness rule through the same object.
    const auto master_assistant = sonora::ui::attach_master_assistant(view.rootObject(), inserts.controller());
#endif
#ifdef SONORA_UI_FINISHER_TIPS
    // The Finisher's tips (plugins/analyze finisher_tips): read from the inserts' telemetry, twice a second.
    const auto finisher_tips = sonora::ui::attach_finisher_tips(view.rootObject(), inserts.controller());
#endif
#if defined(SONORA_UI_MASTER_CONSOLE) && defined(SONORA_UI_MIX_BALANCE)
    // The Master button of AS Mastering (ADR-0389 section 10), on its faceplate.
    const auto master_console = sonora::ui::wire_master_console(
        engine, model, session, inserts, view.rootContext(),
        [&mix_balance_bounces](std::string& why) { return mix_balance_bounces.make_before(why); });
#endif
#ifdef SONORA_UI_VOCAL_GLUE
    // Vocal Glue (ADR-0312/0313): the insert menu opens it; the analyzer runs as a
    // separate process, polled from the interface thread. No preview player is
    // wired: Preview is off in the window and says so.
    sonora::ui::VocalGlueController::Hooks vocal_glue_hooks;
    vocal_glue_hooks.session_folder = [&session] { return session.engineFolder().toStdString(); };
    const auto vocal_glue = sonora::ui::attach_vocal_glue(view.rootObject(), inserts.controller(),
                                                          session.controller(), std::move(vocal_glue_hooks));
#endif
#ifdef SONORA_UI_SYNC_TRACKS
    // Sync Tracks (ADR-0353): Edit > Sync Tracks; the analyser runs as a separate process.
    sonora::ui::SyncTracksController::Hooks sync_tracks_hooks;
    sync_tracks_hooks.session_folder = [&session] { return session.engineFolder().toStdString(); };
    sync_tracks_hooks.load_feel = [](sonora::ui_sync_tracks::SyncFeel& f) {
        const QSettings store(QStringLiteral("Sonora"), QStringLiteral("sonora-ui"));
        if (!store.contains(QStringLiteral("syncTracks/toleranceMs"))) return false;
        f.tolerance_ms = store.value(QStringLiteral("syncTracks/toleranceMs")).toDouble();
        f.strength = store.value(QStringLiteral("syncTracks/strength")).toDouble();
        f.scan_ms = store.value(QStringLiteral("syncTracks/scanMs"), 50.0).toDouble();
        f.max_lag_ms = store.value(QStringLiteral("syncTracks/maxLagMs"), 120.0).toDouble();
        return true;
    };
    sync_tracks_hooks.save_feel = [](const sonora::ui_sync_tracks::SyncFeel& f) {
        QSettings store(QStringLiteral("Sonora"), QStringLiteral("sonora-ui"));
        store.setValue(QStringLiteral("syncTracks/toleranceMs"), f.tolerance_ms);
        store.setValue(QStringLiteral("syncTracks/strength"), f.strength);
        store.setValue(QStringLiteral("syncTracks/scanMs"), f.scan_ms);
        store.setValue(QStringLiteral("syncTracks/maxLagMs"), f.max_lag_ms);
    };
    const auto sync_tracks = sonora::ui::attach_sync_tracks(view.rootObject(), session.controller(),
                                                            std::move(sync_tracks_hooks));
    session.setSyncTracksAvailable(true);
#endif
#ifdef SONORA_UI_PITCH_ENTRY
    const auto pitch_panel = sonora::ui::attach_pitch_panel(view.rootObject(), session, model, router.local());
#endif
    const auto loop_browser = sonora::ui::attach_loop_browser(view.rootObject(), session, model);
#ifdef SONORA_UI_DRUM_KIT
    // The Drum Kit Maker (ADR-0400): File > Drum Kits, AS Drum Trigger's menu
    // and panel. After the loop browser: it chains the preview's reply hook.
    const auto drum_kit = sonora::ui::wire_drum_kit(view.rootObject(), view.rootContext(), engine, model, session,
                                                    inserts);
    session.setDrumKitsAvailable(true);
#endif
    sonora::ui::AboutHost about_host(view.rootObject(), model);
    sonora::ui::PhoneShareHost phone_share_host(view.rootObject(), a.opt.engine_socket);
    sonora::ui::UnusedMediaHost unused_media_host(view.rootObject(), model, session, router.local());
    // Off and silent until the first-run question is answered (ADR-0344).
    sonora::ui::UpdateHost update_host(view.rootObject(), model, session);
    if (a.opt.no_meters) model.hideMeters();
    model.routeKeysFrom(&view);
    model.setHoldCancel([&mixer]() { return mixer.cancelHold(); });
    model.setEscapeDismiss([&inserts, &view]() {
        return sonora::ui::dismiss_window(view.rootObject()) || inserts.dismissTopmost();
    });
    // One line, for the boot-time check (ADR-0010 migration, stage 1).
    QObject::connect(&view, &QQuickWindow::frameSwapped, &view,
                     [&since_start]() {
                         std::fprintf(stderr, "sonora-ui: first frame after %lld ms\n",
                                      static_cast<long long>(since_start.elapsed()));
                         std::fflush(stderr);
                     },
                     Qt::SingleShotConnection);
    model.start(a.opt.meter_hz > 0 ? a.opt.meter_hz : 60);
    QObject::connect(&view, &QQuickWindow::frameSwapped, &view, [&splash]() { splash.hide(); },
                     Qt::SingleShotConnection);
    // The splash stays until the session is up (startup_reveal.h). The kiosk's
    // window is the compositor's to place, and a demo draws into it at once.
    const bool reveal_later = splash_wanted && !a.opt.kiosk && !a.opt.demo;

    if (a.opt.capture_size.isValid()) {
        const bool keep = a.opt.scene != nullptr && a.opt.scene->software_banner;
        model.setCaptureMode(!keep);
        view.resize(capture_window_size(a.opt.capture_size,
                                        qEnvironmentVariable("QT_SCALE_FACTOR", "1").toDouble()));
        view.show();
    } else {
        // Under --kiosk no full-screen request: the compositor's window rule
        // for app_id sonora-ui maximizes us (ADR-0010 section 2).
        if (!a.opt.kiosk) view.resize(1280, 720);
        if (!reveal_later) view.show();
    }

    if (a.opt.demo) {
        start_demo(app, a.opt, ShotContext{session, model, inserts, sends, transport, view}, fake, demo_crash);
    }
    // An untitled session autosaved and never saved, offered once the launch
    // has settled which session is open.
    QSettingsDismissedOffers dismissed_offers;
    UnsavedOffer unsaved_offer(session, dismissed_offers);
    view.rootObject()->setProperty("unsavedOffer", QVariant::fromValue(static_cast<QObject*>(&unsaved_offer)));
    const bool operators_sessions = fake == nullptr && !a.opt.demo;

    // After the demo has set its view, so what is shown is the file's.
    std::unique_ptr<RequestedOpen> requested;
    if (!a.opt.open_file.isEmpty()) {
        requested = std::make_unique<RequestedOpen>(
            session, a.opt.open_file,
            // The fake engine announces no session folder.
            [&document, &session, fake]() {
                return document.synced() && (fake != nullptr || !session.engineFolder().isEmpty());
            },
            [&model, &unsaved_offer, operators_sessions]() {
                model.invoke(QStringLiteral("zoom.fit_session"), -1);
                if (operators_sessions) unsaved_offer.look();
            });
        QTimer::singleShot(400, requested.get(), [&requested]() {
            if (requested->attempt() == LaunchOutcome::Waiting) requested->start_polling(100, 300);
        });
    }

    // ADR-0303: remember the last named session, and open it again at launch
    // (as of its newer autosave) when the engine is a fresh one. Never on
    // the fake engine or the demo, which are not the operator's sessions.
    QSettingsLastSession last_session_store;
    std::unique_ptr<SessionLaunch> launch;
    std::unique_ptr<InstanceHost> instance;
    if (operators_sessions) {
        launch = std::make_unique<SessionLaunch>(
            session, last_session_store,
            [&document, &session]() { return document.synced() && !session.engineFolder().isEmpty(); });
        QObject::connect(launch.get(), &SessionLaunch::decided, &unsaved_offer, &UnsavedOffer::look);
        if (a.opt.open_file.isEmpty() && a.opt.screenshot.isEmpty()) launch->start_polling(100, 100);
        // A double click on a session from here on opens it in this window.
        instance = std::make_unique<InstanceHost>(view, session, a.opt.engine_socket);
    }

    if (splash_wanted) {
        loading = attach_loading(
            view, {document, session,
                   [&requested, &launch, open_file = !a.opt.open_file.isEmpty()]() {
                       if (open_file) return requested && requested->outcome() == LaunchOutcome::Waiting;
                       return launch && launch->outcome() == LaunchOutcome::Waiting;
                   },
                   socket != nullptr});
        loading->onCatalog(catalog_generation);
    }
    std::unique_ptr<StartupReveal> reveal;
    if (reveal_later) {
        reveal = std::make_unique<StartupReveal>(
            *loading, StartupReveal::Hooks{
                          [&splash](const QString& stage, double at) { splash.report(stage, at); },
                          [&model]() { return !model.recoveryOffer().isEmpty(); },
                          [&view]() { view.showMaximized(); }});
        splash.on_click(reveal.get(), [&reveal]() { reveal->skip(); });
        // A load that never ends must not leave the application unreachable.
        QTimer::singleShot(90000, reveal.get(), &StartupReveal::skip);
    }

    RunModes run_modes;
    arm_run_modes(app, a.opt, view, model, run_modes);
    const int rc = app.exec();
    // The models above are destroyed before `view`; the QML still reading them
    // would then report a TypeError for every binding on each. Tear the scene
    // down while they are alive.
    release_scene(view);
    return rc;
}
