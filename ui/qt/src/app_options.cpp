// SPDX-License-Identifier: GPL-3.0-or-later
#include "app_options.h"

#include <QCommandLineParser>
#include <cstdio>

#include "capture.h"
#include "profile_driver.h"

namespace sonora::ui {

bool parse_options(QGuiApplication& app, Options& o) {
    QCommandLineParser p;
    p.setApplicationDescription(QStringLiteral("SonoraOS interface"));
    p.addHelpOption();
    const QCommandLineOption keymap({QStringLiteral("keymap")},
                                    QStringLiteral("Key map profile (JSON)."),
                                    QStringLiteral("path"));
    const QCommandLineOption keymap_dir_opt(
        {QStringLiteral("keymap-dir")},
        QStringLiteral("Folder of key map profiles the Keys menu offers (default "
                       "$SONORA_KEYMAP_DIR, else --keymap's folder, else "
                       "share/sonora/keymaps)."),
        QStringLiteral("path"));
    const QCommandLineOption scene({QStringLiteral("scene")},
                                   QStringLiteral("With --demo, set up this screenshot scene "
                                                  "(ui/qt/src/scenes/)."),
                                   QStringLiteral("name"));
    const QCommandLineOption list_scenes(
        {QStringLiteral("list-scenes")},
        QStringLiteral("Print each scene's name and its other arguments, and exit."));
    const QCommandLineOption synthetic(
        {QStringLiteral("synthetic-session")},
        QStringLiteral("Profiling session: --demo --fake-engine with n tracks, three automation lanes, "
                       "sends and inserts on each. Deterministic."),
        QStringLiteral("n"));
    const QCommandLineOption profile(
        {QStringLiteral("profile")},
        QStringLiteral("What --measure exercises: idle, play-edit, play-mix, drag, scroll or zoom."),
        QStringLiteral("scenario"));
    const QCommandLineOption measure_csv({QStringLiteral("measure-csv")},
                                         QStringLiteral("Also write the --measure numbers to this CSV file."),
                                         QStringLiteral("path"));
    // Answered before the application exists (instance_link.h); here for --help.
    const QCommandLineOption hand_over(
        {QStringLiteral("hand-over")},
        QStringLiteral("Give this session to the window already open beside --engine-socket, and exit: "
                       "0 when it took it."),
        QStringLiteral("file"));
    p.addOptions({hand_over, keymap_dir_opt, scene, list_scenes, synthetic, profile, measure_csv});
    const QCommandLineOption tracks({QStringLiteral("tracks")},
                                    QStringLiteral("Tracks the fake engine offers (default 18)."),
                                    QStringLiteral("n"));
    const QCommandLineOption hz({QStringLiteral("meter-hz")},
                                QStringLiteral("Meter rate; default 60, 30 on a software rasteriser."),
                                QStringLiteral("hz"));
    const QCommandLineOption kiosk({QStringLiteral("kiosk")},
                                   QStringLiteral("As under the kiosk compositor: no fixed size; the compositor maximizes the window."));
    const QCommandLineOption capture(
        {QStringLiteral("capture-size")},
        QStringLiteral("Screenshot mode: a window of WxH pixels (under QT_SCALE_FACTOR), "
                       "without the software-rendering banner."),
        QStringLiteral("WxH"));
    const QCommandLineOption measure({QStringLiteral("measure")},
                                     QStringLiteral("Measure for N seconds after warm-up, print, exit."),
                                     QStringLiteral("seconds"));
    const QCommandLineOption label({QStringLiteral("measure-label")},
                                   QStringLiteral("Label printed with the measurement."),
                                   QStringLiteral("text"));
    const QCommandLineOption shot({QStringLiteral("screenshot")},
                                  QStringLiteral("Save the window to a PNG and exit."),
                                  QStringLiteral("path"));
    const QCommandLineOption after({QStringLiteral("after")},
                                   QStringLiteral("Seconds before --screenshot (default 3)."),
                                   QStringLiteral("seconds"));
    const QCommandLineOption dies({QStringLiteral("engine-dies-after")},
                                  QStringLiteral("Stop the fake engine's heartbeat after N s."),
                                  QStringLiteral("seconds"));
    const QCommandLineOption nometers({QStringLiteral("no-meters")},
                                      QStringLiteral("Hide the meters (baseline for --measure)."));
    const QCommandLineOption demo({QStringLiteral("demo")},
                                  QStringLiteral("Open a demo session of synthetic regions, arm "
                                                 "tracks 1-8 and start a take, through the same "
                                                 "commands their keys send."));
    const QCommandLineOption demo_on_engine(
        {QStringLiteral("demo-on-engine")},
        QStringLiteral("Implies --demo, and loads the demo onto the engine at --engine-socket "
                       "(required) instead of the built-in fake. That Load REPLACES the engine's "
                       "session: use it only on a throwaway engine."));
    const QCommandLineOption window({QStringLiteral("window")},
                                    QStringLiteral("Window to open on: edit (default) or mix."),
                                    QStringLiteral("name"));
    const QCommandLineOption sessions({QStringLiteral("sessions-dir")},
                                      QStringLiteral("Folder File > Save and Open use "
                                                     "(default $SONORA_SESSIONS_DIR, else ~/Sessions)."),
                                      QStringLiteral("path"));
    const QCommandLineOption socket({QStringLiteral("engine-socket")},
                                    QStringLiteral("The engine's control socket (default "
                                                   "$XDG_RUNTIME_DIR/sonora/engine.sock)."),
                                    QStringLiteral("path"));
    const QCommandLineOption fake({QStringLiteral("fake-engine")},
                                  QStringLiteral("Run on the built-in fake engine even when a real "
                                                 "one is listening."));
    const QCommandLineOption open({QStringLiteral("open")},
                                  QStringLiteral("Open this session file once the window is up, "
                                                 "as File > Open does (with --demo, instead of "
                                                 "starting a take)."),
                                  QStringLiteral("file"));
    const QCommandLineOption max_snapshot(
        {QStringLiteral("max-snapshot-mib")},
        QStringLiteral("The most MIDI a session the engine sends, or one File > Open sends it, "
                       "may hold, in MiB (default 512)."),
        QStringLiteral("mib"));
    p.addOptions({keymap, tracks, hz, kiosk, capture, measure, label, shot, after, dies, nometers, demo,
                  demo_on_engine, window, sessions, socket, fake, open, max_snapshot});
    p.process(app);

    o.keymap = p.value(keymap);
    o.keymap_dir = p.value(keymap_dir_opt);
    if (p.isSet(tracks)) o.tracks = p.value(tracks).toInt();
    if (p.isSet(hz)) o.meter_hz = p.value(hz).toInt();
    o.kiosk = p.isSet(kiosk);
    if (p.isSet(capture) && !parse_capture_size(p.value(capture), o.capture_size)) {
        std::fprintf(stderr, "sonora-ui: --capture-size must be WxH, 640x360 or more\n");
        return false;
    }
    if (p.isSet(measure)) o.measure_s = p.value(measure).toDouble();
    o.measure_label = p.value(label);
    o.screenshot = p.value(shot);
    if (p.isSet(after)) o.after_s = p.value(after).toDouble();
    if (p.isSet(dies)) o.engine_dies_after_s = p.value(dies).toDouble();
    o.no_meters = p.isSet(nometers);
    o.demo_on_engine = p.isSet(demo_on_engine);
    o.demo = p.isSet(demo) || o.demo_on_engine;
    if (o.demo_on_engine && !p.isSet(socket)) {
        std::fprintf(stderr, "sonora-ui: --demo-on-engine needs --engine-socket, the throwaway "
                             "engine to load the demo onto; it never picks the default one\n");
        return false;
    }
    if (p.isSet(synthetic)) {
        bool ok = false;
        o.tracks = p.value(synthetic).toInt(&ok);
        if (!ok) {
            std::fprintf(stderr, "sonora-ui: --synthetic-session needs a track count\n");
            return false;
        }
        o.synthetic = o.demo = true;
    }
    o.measure_csv = p.value(measure_csv);
    o.profile = p.value(profile);
    if (!o.profile.isEmpty()) {
        if (!is_profile_scenario(o.profile)) {
            std::fprintf(stderr, "sonora-ui: --profile %s: no such scenario\n", qPrintable(o.profile));
            return false;
        }
        if (!o.demo) {
            std::fprintf(stderr, "sonora-ui: --profile needs --demo or --synthetic-session\n");
            return false;
        }
        o.demo_take = false;
        if (o.profile == QStringLiteral("play-mix") && !p.isSet(window)) o.window = QStringLiteral("mix");
    }
    if (p.isSet(window)) o.window = p.value(window);
    o.sessions_dir = p.value(sessions);
    o.engine_socket = p.value(socket);
    o.fake_engine = p.isSet(fake) || o.synthetic;
    o.open_file = p.value(open);
    if (p.isSet(scene)) {
        o.scene = find_scene(p.value(scene));
        if (o.scene == nullptr) {
            std::fprintf(stderr, "sonora-ui: no scene %s; --list-scenes lists them\n",
                         qPrintable(p.value(scene)));
            return false;
        }
        if (!o.demo) {
            std::fprintf(stderr, "sonora-ui: --scene needs --demo\n");
            return false;
        }
        if (!p.isSet(window)) o.window = o.scene->window;
    }
    if (p.isSet(max_snapshot)) {
        bool ok = false;
        o.max_snapshot_mib = p.value(max_snapshot).toULongLong(&ok);
        if (!ok || o.max_snapshot_mib == 0) {
            std::fprintf(stderr, "sonora-ui: --max-snapshot-mib must be a positive number\n");
            return false;
        }
    }
    if (o.window != QStringLiteral("edit") && o.window != QStringLiteral("mix")) {
        std::fprintf(stderr, "sonora-ui: --window must be edit or mix\n");
        return false;
    }
    if (o.tracks < 1 || o.tracks > 64) {
        std::fprintf(stderr, "sonora-ui: --tracks must be 1..64\n");
        return false;
    }
    return true;
}

}  // namespace sonora::ui
