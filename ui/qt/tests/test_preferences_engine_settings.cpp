// SPDX-License-Identifier: GPL-3.0-or-later
//
// Preferences bound to engine_settings: controls follow the Report; a refused
// value shows the engine's reason and keeps the old one.
#include <cstdio>
#include <QCoreApplication>

#include "peak_source.h"
#include "session_model.h"
#include "timeline_document.h"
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
    ModelDocument doc(make_empty_session(4, 48000));
    SyntheticPeakSource peaks(48000, 120.0);
    SessionModel m(doc, peaks, true);
    api::FakeEngineSettings fake;
    m.setSettingsSender([&](const api::EngineSettingsSet& s) {
        m.onSettingsReport(fake.set(s));
    });
    m.onSettingsReport(fake.report());
    CHECK(m.engAutomatchMs() == 250);
    CHECK(m.setEngineSetting("automatch", "400"));
    CHECK(m.engAutomatchMs() == 400 && m.engSettingsRefusal().isEmpty());
    CHECK(m.setEngineSetting("automatch", "5"));   // sent, engine refuses
    CHECK(m.engAutomatchMs() == 400);
    CHECK(m.engSettingsRefusal().contains("AutoMatch"));
    CHECK(!m.setEngineSetting("buffer", "abc"));
    CHECK(m.engBufferFrames() == 0 && !m.engSettingsRefusal().isEmpty());
    return 0;
}
