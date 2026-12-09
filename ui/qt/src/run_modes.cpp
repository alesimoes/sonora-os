// SPDX-License-Identifier: GPL-3.0-or-later
#include "run_modes.h"
#include "profile_driver.h"

#include <QImage>
#include <QTimer>
#include <cstdio>

namespace sonora::ui {

void arm_run_modes(QGuiApplication& app, const Options& opt, QQuickView& view, ShellModel& model, RunModes& state) {
    if (opt.measure_s > 0) {
        const auto frames = static_cast<std::size_t>(opt.measure_s * 240) + 64;
        state.meter = std::make_unique<FrameMeter>(frames);
        state.meter->attach(&view);
        state.meter->setCsvPath(opt.measure_csv);
        // `frames` by value: this function has returned when the timer fires.
        QTimer::singleShot(static_cast<int>(opt.warmup_s * 1000), &app, [&state, &model, &app, &opt, &view, frames]() {
            state.ticks.tick_ns.reserve(frames);
            state.ticks.interval_ns.reserve(frames);
            model.setTickStats(&state.ticks);
            state.meter->begin();
            if (!opt.profile.isEmpty()) start_profile(app, opt.profile, view, model);
        });
        QTimer::singleShot(static_cast<int>((opt.warmup_s + opt.measure_s) * 1000), &app,
                           [&]() {
                               model.setTickStats(nullptr);
                               const QString r = state.meter->report(
                                   state.ticks, opt.measure_label, opt.no_meters ? 0 : model.attachedMeters(),
                                   model.meterHz(), model.renderPath());
                               std::fputs(qPrintable(r), stdout);
                               std::fflush(stdout);
                               if (opt.screenshot.isEmpty()) app.quit();
                           });
    }
    if (!opt.screenshot.isEmpty()) {
        const double at = opt.measure_s > 0 ? opt.warmup_s + opt.measure_s + 0.2 : opt.after_s;
        QTimer::singleShot(static_cast<int>(at * 1000), &app, [&]() {
            const QImage img = view.grabWindow();
            if (img.isNull() || !img.save(opt.screenshot)) {
                std::fprintf(stderr, "sonora-ui: could not save %s\n", qPrintable(opt.screenshot));
                app.exit(1);
                return;
            }
            std::fprintf(stderr, "sonora-ui: saved %s (%dx%d)\n", qPrintable(opt.screenshot),
                         img.width(), img.height());
            app.quit();
        });
    }
}

}  // namespace sonora::ui
