// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match window with Kick chosen (docs/design/tone-match-drum.md):
// "tone-match-drum" after a run on a scripted analyzer, with the eight-family
// meters, the hit strips (used and left out with the reason) and the six-stage
// native chain; "tone-match-drum-ready" before it, with the inputs set and
// Match waiting. The analyzer is a fake that plays a script: the picture shows
// the window, not a measurement of any audio.
#ifdef SONORA_UI_TONE_MATCH
#include <QMetaObject>
#include <QQuickItem>

#include "screenshot_scene.h"
#include "sonora/ui_tone_match/drum_fakes.h"
#include "tone_match_controller.h"

namespace sonora::ui {
namespace {

namespace tmn = sonora::ui_tone_match;

tmn::ReferenceInfo demo_reference() {
    tmn::ReferenceInfo r;
    r.path = "/refs/reference-song.wav";
    r.name = "reference-song.wav";
    r.ok = true;
    r.length_s = 60.0;
    r.sample_rate = 48000.0;
    r.block_energy.assign(static_cast<std::size_t>(r.length_s / tmn::kBlockSeconds), 0.01);
    return r;
}

ToneMatchController* open_window(ShotContext& c) {
    QQuickItem* root = c.view.rootObject();
    if (root == nullptr) return nullptr;
    auto* controller = qobject_cast<ToneMatchController*>(root->property("toneMatch").value<QObject*>());
    auto* loader = root->findChild<QQuickItem*>(QStringLiteral("toneMatchLoader"));
    QObject* window = loader != nullptr ? loader->property("item").value<QObject*>() : nullptr;
    if (controller == nullptr || window == nullptr) {
        std::fprintf(stderr, "sonora-ui: scene: the Tone Match window is not attached\n");
        return nullptr;
    }
    QMetaObject::invokeMethod(window, "show", Q_ARG(QVariant, QVariant(c.track)));
    tmn::ToneMatchModel& base = controller->model();
    base.load_reference(demo_reference());
    base.suggest_region();
    base.use_region();
    base.set_di("/takes/Kick In.wav", 24.0);
    controller->setClass(QStringLiteral("kick"));
    return controller;
}

void run_script(ToneMatchController* controller) {
    controller->drum()->setRunnerFactory([](std::string&) -> std::unique_ptr<tmn::DrumRunner> {
        auto r = std::make_unique<tmn::FakeDrumRunner>();
        tmn::DrumProgress p;
        p.known = true;
        p.evaluation = 212;
        p.budget = 400;
        r->steps.push_back(p);
        r->outcome = tmn::drum_report_outcome(analyze::InstrumentClass::Kick, 0.6);
        return r;
    });
    controller->match();
    for (int i = 0; i < 100 && controller->drum()->running(); ++i) controller->drum()->pollNow();
}

const ShotRegistrar ready{[] {
    ShotScene s;
    s.name = QStringLiteral("tone-match-drum-ready");
    s.apply = [](ShotContext& c) { when_open(c, [](ShotContext& c) { open_window(c); }); };
    return s;
}()};

const ShotRegistrar result{[] {
    ShotScene s;
    s.name = QStringLiteral("tone-match-drum");
    s.apply = [](ShotContext& c) {
        when_open(c, [](ShotContext& c) {
            if (ToneMatchController* controller = open_window(c)) run_script(controller);
        });
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
#endif
