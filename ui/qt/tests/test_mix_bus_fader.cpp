// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reproduction, not a fix (plan mixer.bus_fader_vu, slice A2): the owner says
// the bus fader and the bus VU do not work. A real mouse press-move-release
// (QTest on the window, not an invokable call) on the aux strip's fader
// (`auxFader0`, AuxStrip.qml) and on the Master's (`busFader`, ChannelStrip
// track -1) must
//   - reach the engine: the live AuxGain steps and the SetBusMix at the
//     release, the SetMonitorBus of the Master;
//   - move the meters from the peaks the engine publishes (`auxMeterL0/R0`,
//     `busMeterL/R`);
//   - have no meter or scale drawn over the fader's hit area (H2);
//   - not refuse a ride without saying so (H3).
// The fake engine publishes no aux peak, so a thin adapter in front of it
// serves the aux peaks this test scripts and forwards everything else.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "insert_model.h"
#include "key_router.h"
#include "meter_item.h"
#include "mix_model.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "send_model.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "timeline_document.h"
#include "track_views_wiring.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

// ControlAdapter's own peaks, except the aux ones, which the test scripts.
class AuxPeakTap final : public EngineAdapter {
public:
    explicit AuxPeakTap(ControlAdapter& in) : in_(in) {}
    float aux[4][2] = {};

    bool connect(std::string& e) override { return in_.connect(e); }
    const EngineInfo& info() const override { return in_.info(); }
    uint64_t send(const std::string& c, const CommandContext& x) override { return in_.send(c, x); }
    void poll(std::vector<CommandOutcome>& r) override { in_.poll(r); }
    void take_events(std::vector<EngineEvent>& o) override { in_.take_events(o); }
    void frame(EngineFrame& o) const override { in_.frame(o); }
    float take_peak(uint32_t i) override { return in_.take_peak(i); }
    float take_bus_peak(uint32_t s) override { return in_.take_bus_peak(s); }
    float take_post_peak(uint32_t i, uint32_t s) override { return in_.take_post_peak(i, s); }
    float take_aux_peak(uint32_t b, uint32_t s) override {
        if (b >= 4 || s >= 2) return 0.0f;
        const float p = aux[b][s];
        aux[b][s] = 0.0f;
        return p;
    }
    bool engine_alive(uint64_t n) const override { return in_.engine_alive(n); }
    uint64_t send_track_param(uint32_t t, api::ParamId p, float v, api::Gesture g) override {
        return in_.send_track_param(t, p, v, g);
    }
    uint64_t send_send_level(uint64_t s, float l) override { return in_.send_send_level(s, l); }
    uint64_t send_aux_gain(uint64_t b, float l, api::Gesture g) override {
        return in_.send_aux_gain(b, l, g);
    }
    uint64_t send_plugin_parameter(uint64_t i, const std::string& k, float v) override {
        return in_.send_plugin_parameter(i, k, v);
    }
    bool take_catalog(api::PluginCatalog& o) override { return in_.take_catalog(o); }

private:
    ControlAdapter& in_;
};

struct Rig {
    api::testing::FakeEngine fake;
    ControlAdapter engine{fake};
    AuxPeakTap tap{engine};
    ReplicaDocument doc;
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     }};
    ShellModel shell{tap, router};
    InsertModel inserts{doc, session};
    SendModel sends{doc, session};
    MixModel mixer;
    test::TrackViewsWiring views{session, shell};
    QTemporaryDir dir;
    std::vector<float> aux_live;  // linear AuxGain steps sent live
    std::vector<std::string> refused;

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = 4;
        return c;
    }

    Rig()
        : fake(config()),
          doc([this](const api::ModelRequest& r) { return engine.submitModel(r); },
              make_empty_session(4, 48000)),
          mixer(
              session,
              [this](uint32_t t, api::ParamId p, float v, api::Gesture g) {
                  engine.send_track_param(t, p, v, g);
              },
              []() { return 4u; }, true) {
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        doc.on_refused = [this](const std::string& why) { refused.push_back(why); };
        QObject::connect(&session, &SessionModel::refused,
                         [this](const QString& why) { refused.push_back(why.toStdString()); });
        sends.setLiveSender([this](bool aux, model::Id id, float linear) {
            if (aux) {
                aux_live.push_back(linear);
                engine.send_aux_gain(id, linear);
            } else {
                engine.send_send_level(id, linear);
            }
        });
        session.setSessionsDir(dir.path());
        session.installCommands(router.local());
        router.prepare({});
    }
    bool connect() {
        std::string error;
        if (!engine.connect(error)) return false;
        settle();
        return doc.synced();
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    SendController& ctl() { return sends.controller(); }
};

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

QQuickItem* show_mix(Rig& r, QQuickView& view) {
    r.views.expose(view);
    view.setResizeMode(QQuickView::SizeViewToRootObject);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&r.shell)},
                               {QStringLiteral("session"), QVariant::fromValue(&r.session)},
                               {QStringLiteral("inserts"), QVariant::fromValue(&r.inserts)},
                               {QStringLiteral("sends"), QVariant::fromValue(&r.sends)},
                               {QStringLiteral("mixer"), QVariant::fromValue(&r.mixer)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    if (view.status() != QQuickView::Ready) return nullptr;
    r.session.setWindow(QStringLiteral("mix"));
    view.show();
    if (!QTest::qWaitForWindowExposed(&view)) return nullptr;
    r.settle();
    QTest::qWait(50);
    QQuickItem* root = view.rootObject();
    root->setSize(QSizeF(1920, 1080));
    QTest::qWait(50);
    return root;
}

QRectF scene_rect(QQuickItem* i) {
    return QRectF(i->mapToScene(QPointF(0, 0)), QSizeF(i->width(), i->height()));
}

// The middle of the fader's hit area: where a hand grabs.
QPoint grab_point(QQuickItem* area) {
    return area->mapToScene(QPointF(area->width() / 2, area->height() / 2)).toPoint();
}

// A real press, moves up and a release, as a hand drags a fader up.
void drag_up(QQuickView& view, QPoint from, int px) {
    QTest::mousePress(&view, Qt::LeftButton, {}, from);
    for (int step = 1; step <= 4; ++step) {
        QTest::mouseMove(&view, from - QPoint(0, px * step / 4));
        QTest::qWait(5);
    }
    QTest::mouseRelease(&view, Qt::LeftButton, {}, from - QPoint(0, px));
}

double bar_db(QQuickItem* meter) {
    auto* m = qobject_cast<MeterItem*>(meter);
    return m == nullptr ? 999.0 : m->ballistics().bar_db;
}

int aux_strip() {
    Rig r;
    CHECK(r.connect());
    r.sends.newBus();
    r.settle();
    CHECK(r.ctl().bus_count() == 1);
    QQuickView view;
    QQuickItem* root = show_mix(r, view);
    CHECK(root != nullptr);
    QQuickItem* fader = named(root, QStringLiteral("auxFader0"));
    QQuickItem* meterL = named(root, QStringLiteral("auxMeterL0"));
    QQuickItem* meterR = named(root, QStringLiteral("auxMeterR0"));
    CHECK(fader != nullptr && meterL != nullptr && meterR != nullptr);

    // H2: no meter bar is drawn over the fader's hit area.
    const QRectF hit = scene_rect(fader);
    const QRectF bars = scene_rect(meterL).united(scene_rect(meterR));
    std::printf("  aux hit area x %.0f..%.0f y %.0f..%.0f; meter x %.0f..%.0f\n", hit.left(),
                hit.right(), hit.top(), hit.bottom(), bars.left(), bars.right());
    CHECK(!hit.intersects(bars));

    const float before = r.ctl().aux(0).gain_db;
    const QPoint p = grab_point(fader);
    // Held: a state publish and a model refresh mid-drag must not pull the
    // cap back to the saved value, and N px must be the dB the scale shows.
    QTest::mousePress(&view, Qt::LeftButton, {}, p);
    QTest::mouseMove(&view, p - QPoint(0, 30));
    QTest::qWait(20);
    r.fake.publish();
    r.settle();
    QTest::qWait(20);
    const float held = r.sends.auxes()[0].toMap()[QStringLiteral("gainDb")].toFloat();
    std::printf("  aux held after 30 px: cap reads %.2f dB\n", held);
    CHECK(held > before + 0.2f);
    QTest::mouseMove(&view, p - QPoint(0, 60));
    QTest::qWait(20);
    QTest::mouseRelease(&view, Qt::LeftButton, {}, p - QPoint(0, 60));
    r.settle();
    QQuickItem* zone = named(root, QStringLiteral("auxFaderZone0"));
    CHECK(zone != nullptr);
    const double travel = zone->height() - 26;
    const double moved = (r.session.faderPosition(r.ctl().aux(0).gain_db) -
                          r.session.faderPosition(before)) * travel;
    std::printf("  aux: 60 px of drag moved the cap %.1f px on the scale\n", moved);
    CHECK(std::fabs(moved - 60.0) < 3.0);
    std::printf("  aux: %zu live steps, gain %.2f -> %.2f dB, refused %zu\n", r.aux_live.size(),
                before, r.ctl().aux(0).gain_db, r.refused.size());
    // Every move of the hand is a live step: the strip under it must survive
    // the first (a list model rebuilt it, the drag stopped after one step).
    CHECK(r.aux_live.size() >= 2);
    CHECK(r.ctl().aux(0).gain_db > before + 0.5f);  // SetBusMix saved it at the release
    const model::BusMix* saved = r.fake.document().mix.find_bus(r.ctl().aux(0).id);
    CHECK(saved != nullptr && saved->gain_db > before + 0.5f);
    // H3: nothing was refused, and nothing said so.
    CHECK(r.refused.empty());
    CHECK(r.shell.statusText().isEmpty());

    // Alt-click takes it back to 0 dB.
    QTest::mouseClick(&view, Qt::LeftButton, Qt::AltModifier, p);
    r.settle();
    CHECK(std::fabs(r.ctl().aux(0).gain_db) < 1e-3f);

    // The meters follow what the engine publishes, each side its own.
    // The strips are rebuilt when the saved gain arrives: find the bars again.
    QTest::qWait(50);
    meterL = named(root, QStringLiteral("auxMeterL0"));
    meterR = named(root, QStringLiteral("auxMeterR0"));
    CHECK(meterL != nullptr && meterR != nullptr);
    for (int i = 0; i < 8; ++i) {
        r.tap.aux[0][0] = 0.5f;   // -6 dBFS left
        r.tap.aux[0][1] = 0.25f;  // -12 dBFS right
        r.shell.tick();
    }
    auto* mi = qobject_cast<MeterItem*>(meterL);
    std::printf("  aux meters: L %.1f dB, R %.1f dB (has_data %d, visible %d, auxBus %d, "
                "item at %.0f,%.0f size %.0fx%.0f)\n",
                bar_db(meterL), bar_db(meterR), mi != nullptr && mi->ballistics().has_data,
                meterL->isVisible(), mi != nullptr ? mi->auxBus() : -9,
                scene_rect(meterL).x(), scene_rect(meterL).y(), meterL->width(), meterL->height());
    CHECK(std::fabs(bar_db(meterL) + 6.0) < 1.0);
    CHECK(std::fabs(bar_db(meterR) + 12.0) < 1.0);
    return 0;
}

int master_strip() {
    Rig r;
    CHECK(r.connect());
    QQuickView view;
    QQuickItem* root = show_mix(r, view);
    CHECK(root != nullptr);
    QQuickItem* fader = named(root, QStringLiteral("busFader"));
    QQuickItem* meterL = named(root, QStringLiteral("busMeterL"));
    QQuickItem* meterR = named(root, QStringLiteral("busMeterR"));
    CHECK(fader != nullptr && meterL != nullptr && meterR != nullptr);
    const QRectF hit = scene_rect(fader);
    const QRectF bars = scene_rect(meterL).united(scene_rect(meterR));
    std::printf("  master hit area x %.0f..%.0f; meter x %.0f..%.0f\n", hit.left(), hit.right(),
                bars.left(), bars.right());
    CHECK(!hit.intersects(bars));

    const float before = r.fake.document().mix.bus.gain_db;
    drag_up(view, grab_point(fader), 60);
    r.settle();
    const float after = r.fake.document().mix.bus.gain_db;
    std::printf("  master: SetMonitorBus gain %.2f -> %.2f dB, refused %zu\n", before, after,
                r.refused.size());
    CHECK(after > before + 0.5f);
    CHECK(r.refused.empty());

    QTest::qWait(50);
    meterL = named(root, QStringLiteral("busMeterL"));
    meterR = named(root, QStringLiteral("busMeterR"));
    CHECK(meterL != nullptr && meterR != nullptr);
    r.fake.script_bus_peak(0, 0.5f);
    r.fake.script_bus_peak(1, 0.25f);
    r.fake.publish();
    r.settle();
    std::printf("  master meters: L %.1f dB, R %.1f dB\n", bar_db(meterL), bar_db(meterR));
    CHECK(std::fabs(bar_db(meterL) + 6.0) < 1.0);
    CHECK(std::fabs(bar_db(meterR) + 12.0) < 1.0);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    const int a = aux_strip();
    std::printf("aux strip: %s\n", a == 0 ? "ok" : "FAILED");
    const int m = master_strip();
    std::printf("master strip: %s\n", m == 0 ? "ok" : "FAILED");
    return (a | m) != 0 ? 1 : 0;
}
