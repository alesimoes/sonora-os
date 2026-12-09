// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-ui's command line (out of main.cpp): what the process was asked to
// be (the appliance's kiosk, a demo, a picture of a scene, a measurement),
// and the parser that fills it, refusing in words what it cannot read.
#pragma once

#include <QGuiApplication>
#include <QSize>
#include <QString>
#include <cstdint>

#include "scenes/screenshot_scene.h"

namespace sonora::ui {

struct Options {
    QString keymap;
    QString keymap_dir;
    const ShotScene* scene = nullptr;
    int tracks = 18;
    int meter_hz = 0;  // 0: 60, or 30 on a software rasteriser
    bool kiosk = false;
    QSize capture_size;  // valid: screenshot mode at this many pixels
    double measure_s = 0;
    double warmup_s = 2;
    QString measure_label;
    QString screenshot;
    double after_s = 3;
    double engine_dies_after_s = -1;
    bool no_meters = false;
    // --synthetic-session N: the fake engine with N tracks and the demo's
    // regions plus automation lanes, sends and inserts (synthetic_session.h).
    bool synthetic = false;
    // --profile NAME: what the measured interval does (profile_driver.h);
    // empty is the demo as it is. --measure-csv: where the numbers also go.
    QString profile;
    QString measure_csv;
    // The demo starts a take unless a scene, --open or a profile says no.
    bool demo_take = true;
    bool demo = false;
    bool demo_on_engine = false;
    QString window = QStringLiteral("edit");
    QString sessions_dir;
    QString engine_socket;
    bool fake_engine = false;
    QString open_file;
    // ADR-0015 §4: the most a Snapshot's MIDI chunk table, and a Load's
    // sequence files, may hold; this interface's own cap, not the engine's.
    uint64_t max_snapshot_mib = 512;
};

// False, with the reason on stderr, for a command line that cannot be run.
bool parse_options(QGuiApplication& app, Options& o);

}  // namespace sonora::ui
