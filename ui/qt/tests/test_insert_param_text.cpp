// SPDX-License-Identifier: GPL-3.0-or-later
//
// Typing a value into a parameter's readout (InsertModel::paramSetText), the
// range and default the hover hint reads from the model, and Escape closing
// the insert panel through the window's key filter, the path the app uses.
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "insert_controller.h"
#include "insert_model.h"
#include "insert_param_text.h"
#include "key_router.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "timeline_document.h"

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

constexpr int kComp = 2;   // Threshold (VST3, 0..1), Ratio, Mode (3 labels)

QString key(const char* s) { return QString::fromLatin1(s); }

struct Rig {
    api::testing::FakeEngine fake{config()};
    ControlAdapter engine{fake};
    ReplicaDocument doc{[this](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(4, 48000)};
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     }};
    ShellModel shell{engine, router};
    InsertModel inserts{doc, session};
    std::vector<std::string> refused;
    QTemporaryDir dir;

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = 4;
        return c;
    }

    Rig() {
        session.setSessionsDir(dir.path());
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        QObject::connect(&session, &SessionModel::refused,
                         [this](const QString& why) { refused.push_back(why.toStdString()); });
        inserts.controller().set_param_sender(
            [this](model::Id insert, const std::string& k, float value) {
                engine.send_plugin_parameter(insert, k, value);
            });
        ShellModel::PluginSinks sinks;
        sinks.catalog = [this](const api::PluginCatalog& c) { inserts.onCatalog(c); };
        sinks.fault = [this](uint64_t insert, const std::string& text) { inserts.onFault(insert, text); };
        sinks.frame = [this](const EngineFrame& f, bool alive) { inserts.onFrame(f, alive); };
        shell.setPluginSinks(std::move(sinks));
        session.installCommands(router.local());
        router.prepare({});
    }
    bool open_compressor() {
        std::string error;
        if (!engine.connect(error)) return false;
        settle();
        std::string why;
        if (!inserts.controller().add(0, 0, kComp, why)) return false;
        settle();
        inserts.openPanel(0, 0);
        return inserts.panelOpen();
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    QString text_of(const char* k) {
        return inserts.panelValues()[key(k)].toMap()[key("text")].toString();
    }
};

api::PluginParam lv2_param(const char* unit, float min, float max) {
    api::PluginParam p;
    p.key = "freq";
    p.name = "Frequency";
    p.min = min;
    p.max = max;
    p.default_value = min;
    p.unit = unit;
    return p;
}

int lv2_values_take_their_own_unit() {
    api::PluginInfo lv2;
    lv2.format = api::PluginFormat::Lv2;
    const api::PluginParam hz = lv2_param("Hz", 20.0f, 20000.0f);
    CHECK(parse_param_text(lv2, hz, "440").value == 440.0f);
    CHECK(parse_param_text(lv2, hz, "440 hz").value == 440.0f);
    CHECK(parse_param_text(lv2, hz, "1.5 kHz").value == 1500.0f);
    CHECK(parse_param_text(lv2, hz, "2k").value == 2000.0f);
    CHECK(parse_param_text(lv2, hz, "1,5k").value == 1500.0f);
    // The wrong unit is not guessed at.
    const ParamTextResult ms = parse_param_text(lv2, hz, "10 ms");
    CHECK(!ms.ok && ms.why.find("Hz") != std::string::npos);
    const ParamTextResult word = parse_param_text(lv2, hz, "loud");
    CHECK(!word.ok);
    CHECK(!parse_param_text(lv2, hz, "").ok);
    CHECK(!parse_param_text(lv2, hz, "nan").ok);
    return 0;
}

int out_of_range_is_refused_with_the_range() {
    api::PluginInfo lv2;
    lv2.format = api::PluginFormat::Lv2;
    const api::PluginParam gain = lv2_param("dB", -24.0f, 24.0f);
    CHECK(parse_param_text(lv2, gain, "-24").ok);
    CHECK(parse_param_text(lv2, gain, "24 dB").value == 24.0f);
    const ParamTextResult hi = parse_param_text(lv2, gain, "30");
    CHECK(!hi.ok);
    CHECK(hi.why.find("-24.0 dB to 24.0 dB") != std::string::npos);
    CHECK(!parse_param_text(lv2, gain, "-25 dB").ok);
    return 0;
}

int stepped_values_are_named_by_their_labels() {
    api::PluginInfo lv2;
    lv2.format = api::PluginFormat::Lv2;
    api::PluginParam mode = lv2_param("", 0.0f, 2.0f);
    mode.steps = 3;
    mode.labels = {"Peak", "RMS", "Feedback"};
    CHECK(parse_param_text(lv2, mode, "rms").value == 1.0f);
    CHECK(parse_param_text(lv2, mode, " Feedback ").value == 2.0f);
    CHECK(!parse_param_text(lv2, mode, "Slow").ok);
    api::PluginParam sw = lv2_param("", 0.0f, 1.0f);
    sw.flags = api::kParamToggle;
    CHECK(parse_param_text(lv2, sw, "on").value == 1.0f);
    CHECK(parse_param_text(lv2, sw, "OFF").value == 0.0f);
    return 0;
}

int the_model_sets_a_typed_vst3_percentage() {
    Rig r;
    CHECK(r.open_compressor());
    const model::Id comp = r.inserts.controller().slot(0, 0).insert;
    CHECK(r.inserts.paramSetText(key("0"), key("80")));
    r.settle();
    CHECK(std::fabs(r.fake.plugin_value(comp, "0") - 0.8f) < 1e-5f);
    CHECK(r.text_of("0") == key("80 %"));
    CHECK(r.inserts.paramSetText(key("0"), key("12.5 %")));
    r.settle();
    CHECK(r.text_of("0") == key("13 %") || r.text_of("0") == key("12 %"));
    CHECK(r.inserts.paramSetText(key("7"), key("RMS")));
    r.settle();
    CHECK(std::fabs(r.fake.plugin_value(comp, "7") - 0.5f) < 1e-6f);
    CHECK(r.refused.empty());
    return 0;
}

int the_model_refuses_what_it_cannot_take_and_says_why() {
    Rig r;
    CHECK(r.open_compressor());
    const model::Id comp = r.inserts.controller().slot(0, 0).insert;
    CHECK(r.inserts.paramSetText(key("0"), key("40")));
    r.settle();
    CHECK(!r.inserts.paramSetText(key("0"), key("140")));
    CHECK(r.refused.size() == 1 && r.refused[0].find("outside 0 % to 100 %") != std::string::npos);
    CHECK(!r.inserts.paramSetText(key("0"), key("quiet")));
    CHECK(!r.inserts.paramSetText(key("nope"), key("1")));
    r.settle();
    // Nothing moved.
    CHECK(std::fabs(r.fake.plugin_value(comp, "0") - 0.4f) < 1e-5f);
    return 0;
}

int the_hint_reads_range_and_default_from_the_model() {
    Rig r;
    CHECK(r.open_compressor());
    const QVariantMap threshold = r.inserts.panelParams()[0].toMap();
    CHECK(threshold.value(key("defaultText")).toString() == key("50 %"));
    CHECK(threshold.value(key("minText")).toString() == key("0 %"));
    CHECK(threshold.value(key("maxText")).toString() == key("100 %"));
    const QVariantMap mode = r.inserts.panelParams()[2].toMap();
    CHECK(mode.value(key("defaultText")).toString() == key("Peak"));
    CHECK(mode.value(key("maxText")).toString() == key("Feedback"));
    return 0;
}

int escape_through_the_key_filter_closes_the_panel() {
    Rig r;
    CHECK(r.open_compressor());
    r.shell.setEscapeDismiss([&r]() { return r.inserts.dismissTopmost(); });
    QQuickWindow window;
    r.shell.routeKeysFrom(&window);
    QKeyEvent press(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QGuiApplication::sendEvent(&window, &press);
    CHECK(!r.inserts.panelOpen());
    // With nothing open the key is the profile's again, not swallowed.
    CHECK(!r.inserts.dismissTopmost());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    int failed = 0;
    failed += lv2_values_take_their_own_unit();
    failed += out_of_range_is_refused_with_the_range();
    failed += stepped_values_are_named_by_their_labels();
    failed += the_model_sets_a_typed_vst3_percentage();
    failed += the_model_refuses_what_it_cannot_take_and_says_why();
    failed += the_hint_reads_range_and_default_from_the_model();
    failed += escape_through_the_key_filter_closes_the_panel();
    if (failed != 0) {
        std::fprintf(stderr, "test_ui_insert_param_text: %d failed\n", failed);
        return 1;
    }
    std::printf("test_ui_insert_param_text: ok\n");
    return 0;
}
