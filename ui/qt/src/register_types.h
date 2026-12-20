// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QQuickView>
#include <QtQml>

#include "about_model.h"
#include "bass_mono_curve_item.h"
#include "goniometer_item.h"
#include "insert_model.h"
#include "click_strip_model.h"
#include "loudness/loudness_monitor_model.h"
#include "loudness/monitor_source_model.h"
#include "loudness_model.h"
#include "io_setup_model.h"
#include "icon_item.h"
#include "meter_item.h"
#include "meter_scale_object.h"
#include "mix_model.h"
#include "notification_feed.h"
#include "plugin_help_model.h"
#include "plugin_manager_model.h"
#include "scene_item.h"
#include "send_model.h"
#include "session_model.h"
#include "stereo_lock_math.h"
#include "stereo_lock_meter_item.h"
#include "shell_model.h"
#include "step_sequencer_model.h"
#include "theme_object.h"
#include "transport_model.h"
#include "transport_varispeed.h"

namespace sonora::ui {

// Destroys the QML scene while the models it reads are still alive. Models
// that die first leave every binding reading a null, one TypeError each.
inline void release_scene(QQuickView& view) { view.setSource(QUrl()); }

// The `Sonora` QML module: the scene-graph items (meter, timeline, ruler),
// the two models as types QML can name but not create (there is exactly one
// of each, made in main()), and the Theme singleton.
// Once per process: the kiosk's wait page needs the Theme before the shell.
inline void register_types() {
    static bool registered = false;
    if (registered) return;
    registered = true;
    qmlRegisterType<MeterItem>("Sonora", 1, 0, "Meter");
    qmlRegisterType<IconItem>("Sonora", 1, 0, "Icon");
    qmlRegisterType<GoniometerItem>("Sonora", 1, 0, "Goniometer");
    qmlRegisterType<BassMonoCurveItem>("Sonora", 1, 0, "BassMonoCurve");
    qmlRegisterType<StereoLockMeterItem>("Sonora", 1, 0, "StereoLockMeter");
    qmlRegisterType<StereoLockMath>("Sonora", 1, 0, "StereoLockMath");
    qmlRegisterType<TimelineItem>("Sonora", 1, 0, "Timeline");
    qmlRegisterType<RulerItem>("Sonora", 1, 0, "Ruler");
    qmlRegisterType<MarkerRulerItem>("Sonora", 1, 0, "MarkerRuler");
    qmlRegisterType<ConductorRulerItem>("Sonora", 1, 0, "ConductorRuler");
    qmlRegisterUncreatableType<TransportModel>("Sonora", 1, 0, "TransportModel",
                                               QStringLiteral("made once, in main()"));
    qmlRegisterUncreatableType<ShellModel>("Sonora", 1, 0, "ShellModel",
                                           QStringLiteral("made once, in main()"));
    qmlRegisterUncreatableType<SessionModel>("Sonora", 1, 0, "SessionModel",
                                             QStringLiteral("made once, in main()"));
    qmlRegisterUncreatableType<InsertModel>("Sonora", 1, 0, "InsertModel",
                                            QStringLiteral("made once, in main()"));
    qmlRegisterUncreatableType<MixModel>("Sonora", 1, 0, "MixModel",
                                         QStringLiteral("made once, in main()"));
    qmlRegisterUncreatableType<ClickModel>("Sonora", 1, 0, "ClickModel",
                                           QStringLiteral("made once, in main()"));
    qmlRegisterUncreatableType<LoudnessModel>("Sonora", 1, 0, "LoudnessModel",
                                              QStringLiteral("made once, in main()"));
    qmlRegisterUncreatableType<LoudnessMonitorModel>("Sonora", 1, 0, "LoudnessMonitorModel",
                                                     QStringLiteral("made once, in main()"));
    qmlRegisterUncreatableType<MonitorSourceModel>("Sonora", 1, 0, "MonitorSourceModel",
                                                   QStringLiteral("made once, in main()"));
    qmlRegisterUncreatableType<IoSetupModel>("Sonora", 1, 0, "IoSetupModel",
                                             QStringLiteral("made once, in main()"));
    qmlRegisterUncreatableType<PluginManagerModel>("Sonora", 1, 0, "PluginManagerModel",
                                                   QStringLiteral("made once, in main()"));
    qmlRegisterUncreatableType<SendModel>("Sonora", 1, 0, "SendModel",
                                          QStringLiteral("made once, in main()"));
    qmlRegisterType<AboutModel>("Sonora", 1, 0, "AboutModel");
    qmlRegisterType<PluginHelpModel>("Sonora", 1, 0, "PluginHelp");
    qmlRegisterType<TransportVarispeed>("Sonora", 1, 0, "TransportVarispeed");
    qmlRegisterType<NotificationFeed>("Sonora", 1, 0, "NotificationFeed");
    qmlRegisterType<StepSequencerModel>("Sonora", 1, 0, "StepSequencerModel");
    qmlRegisterSingletonType<MeterScale>("Sonora", 1, 0, "MeterScale",
                                         [](QQmlEngine*, QJSEngine*) -> QObject* {
                                             return new MeterScale;
                                         });
    qmlRegisterSingletonType<ThemeObject>("Sonora", 1, 0, "Theme",
                                          [](QQmlEngine*, QJSEngine*) -> QObject* {
                                              return new ThemeObject;
                                          });
}

}  // namespace sonora::ui
