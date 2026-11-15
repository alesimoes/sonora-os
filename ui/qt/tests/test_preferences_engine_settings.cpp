// SPDX-License-Identifier: GPL-3.0-or-later
//
// Preferences bound to engine_settings: controls follow the Report; a refused
// value shows the engine's reason and keeps the old one.
#include <cstdio>
#include <QCoreApplication>

#include "preferences.h"
#include "sonora/api/fake_engine_settings.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define CHECK(cond)                                                            \
    do {                                                                       \
        if (!(cond)) {                                                         \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                          \
        }                                                                      \
    } while (0)

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    EngineSettingsControls m;
    api::FakeEngineSettings fake;
    m.set_sender([&](const api::EngineSettingsSet& s) {
        m.on_report(fake.set(s));
    });
    m.on_report(fake.report());
    CHECK(m.settings().automatch_ms == 250);
    CHECK(m.set("automatch", "400"));
    CHECK(m.settings().automatch_ms == 400 && m.refusal().isEmpty());
    CHECK(m.set("automatch", "5"));   // sent, engine refuses
    CHECK(m.settings().automatch_ms == 400);
    CHECK(m.refusal().contains("AutoMatch"));
    CHECK(!m.set("buffer", "abc"));
    CHECK(m.settings().buffer_frames == 0 && !m.refusal().isEmpty());
    return 0;
}
