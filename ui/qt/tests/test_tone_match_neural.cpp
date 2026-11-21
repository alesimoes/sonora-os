// SPDX-License-Identifier: GPL-3.0-or-later
//
// The neural Tone Match flow end to end on the fake engine
// (docs/design/tone-match-neural.md, ADR-0323/0324): the controller over a
// real insert chain, a scripted trainer and real session folders. A fit from
// a reference to Apply as one undo step; Cancel that leaves the session as it
// was; Keep best so far; the refusals; the library (open, rename, delete,
// presets); and the window's QML showing what the controller says.
#include <unistd.h>

#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <thread>

#include "insert_controller.h"
#include "register_types.h"
#include "sonora/api/fake_engine.h"
#include "sonora/json/json.h"
#include "sonora/sha256.h"
#include "sonora/tonematch/fakes.h"
#include "sonora/ui_tone_match/neural_fakes.h"
#include "timeline_document.h"
#include "tone_match_controller.h"

using namespace sonora;
using namespace sonora::ui;
namespace tmn = sonora::ui_tone_match;
namespace tmc = sonora::tonematch;
namespace fs = std::filesystem;

namespace {

int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

std::string write_wav(const fs::path& dir, const char* name, double seconds, int rate = 48000) {
    const fs::path p = dir / name;
    const uint32_t frames = static_cast<uint32_t>(seconds * rate);
    std::ofstream f(p, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    f.write("RIFF", 4);
    u32(36 + frames * 2);
    f.write("WAVEfmt ", 8);
    u32(16);
    u16(1);
    u16(1);
    u32(rate);
    u32(rate * 2);
    u16(2);
    u16(16);
    f.write("data", 4);
    u32(frames * 2);
    for (uint32_t i = 0; i < frames; ++i) u16(static_cast<uint16_t>(int16_t(8000.0 * std::sin(i * 0.05))));
    return p.string();
}

api::PluginInfo native(const std::string& id, std::vector<std::string> keys) {
    api::PluginInfo p;
    p.format = api::PluginFormat::Lv2;
    p.id = "urn:sonora:native:" + id;
    p.name = "Sonora " + id;
    p.inputs = p.outputs = 1;
    for (const auto& k : keys) {
        api::PluginParam q;
        q.index = static_cast<uint32_t>(p.params.size());
        q.key = k;
        q.name = k;
        p.params.push_back(q);
    }
    return p;
}

std::string read_file(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

void put(const fs::path& p, const std::string& bytes) { std::ofstream(p, std::ios::binary) << bytes; }

std::string card_text(const std::string& name, tmc::LicenceLabel licence) {
    tmc::TonematchBlock b = tmc::fakes::fake_block(tmc::Mode::Isolated);
    b.licence_label = licence;
    json::Value root = json::Value::object();
    root.set("name", json::Value::string(name));
    root.set("date", json::Value::string("2026-11-21"));
    root.set("tonematch", tmc::tonematch_value(b));
    std::string out, error;
    json::write(root, out, error);
    return out;
}

struct Rig {
    static int counter() {
        static int n = 0;
        return n++;
    }
    fs::path root, session, base, presets;
    ModelDocument doc{make_empty_session(2, 48000)};
    InsertController inserts{doc};
    std::shared_ptr<tmn::NeuralOutcome> outcome = std::make_shared<tmn::NeuralOutcome>();
    std::shared_ptr<int> runs = std::make_shared<int>(0);
    std::unique_ptr<ToneMatchController> c;
    std::string model_sha;  // the fitted model the fake trainer "wrote"

    explicit Rig(bool with_plugin = true, bool with_base = true) {
        std::error_code ec;
        root = fs::temp_directory_path(ec) / ("sonora-tmn-qt-" + std::to_string(::getpid()) + "-" + std::to_string(counter()));
        session = root / "session";
        base = root / "base";
        presets = root / "presets";
        fs::create_directories(session / "assets" / "tonematch", ec);
        fs::create_directories(base, ec);
        fs::create_directories(presets, ec);
        if (with_base) {
            put(base / "base-a.nam", "base-a");
            put(base / "base-a.card.json", "{\"name\":\"Base model A\",\"training\":{\"use\":\"distributable\"}}");
        }
        api::PluginCatalog cat;
        cat.plugins = api::testing::fake_catalog();
        if (with_plugin) {
            std::vector<std::string> keys;
            for (const auto& s : tmc::param_specs()) keys.push_back(s.id);
            cat.plugins.push_back(native("tonematch", keys));
        }
        inserts.set_catalog(cat);
        c = std::make_unique<ToneMatchController>(inserts);
        ToneMatchNeuralController* n = c->neural();
        n->setLibraryPaths({session.string(), base.string(), presets.string()});
        n->setSessionFolderSource([this] { return session.string(); });
        n->setGpuAvailable(true);
        auto out = outcome;
        auto count = runs;
        n->setRunnerFactory([out, count](std::string&) -> std::unique_ptr<tmn::NeuralRunner> {
            ++*count;
            auto r = std::make_unique<tmn::FakeNeuralRunner>();
            r->steps = tmn::fake_neural_steps(2);
            r->outcome = *out;
            return r;
        });
        // The fake trainer's model: real bytes under their own sha256, with a card.
        const std::string bytes = "fitted-model-" + std::to_string(counter());
        model_sha = sha256_hex(bytes);
        put(session / "assets" / "tonematch" / (model_sha + ".nam"), bytes);
        put(session / "assets" / "tonematch" / (model_sha + ".card.json"),
            card_text("Lead crunch", tmc::LicenceLabel::Distributable));
        *outcome = tmn::fake_report_outcome();
        outcome->report.model = asset();
        outcome->report.features = {{"spectrum", "dB", 0.4f, 1.0f, true, ""}};
    }
    ~Rig() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }

    tmc::ToneModelAsset asset() const {
        tmc::ToneModelAsset a;
        a.sha256 = model_sha;
        a.relative_path = tmc::model_relative_path(model_sha);
        return a;
    }
    ToneMatchNeuralController* nc() const { return c->neural(); }
    QVariantMap nview() const { return nc()->view(); }
    QString nstate() const { return nview().value("state").toString(); }
    bool nen(const char* key) const { return nview().value("enabled").toMap().value(key).toBool(); }
    bool wait_probe() {
        for (int i = 0; i < 20'000'000 && c->probing(); ++i) {
            c->pollNow();
            std::this_thread::yield();
        }
        return !c->probing();
    }
    bool run_to_end() {
        for (int i = 0; i < 1000 && nc()->running(); ++i) nc()->pollNow();
        return !nc()->running();
    }
    void get_ready() {
        c->open(0);
        c->loadReference(QString::fromStdString(write_wav(root, "ref.wav", 8.0)));
        wait_probe();
        c->useRegion();
        c->chooseDi(QString::fromStdString(write_wav(root, "di.wav", 6.0)));
    }
    size_t inserts_on_track() const { return doc.snapshot().edit->tracks[0]->inserts.size(); }
    fs::path state_file_dir() const { return session / "Plugin State"; }
};

void a_fit_walks_from_files_to_apply_as_one_undo_step() {
    Rig r;
    r.get_ready();
    CHECK(r.nstate() == "none");
    CHECK(r.nview().value("status").toString() == "Ready. Fit runs offline; no network.");
    CHECK(r.c->statusLine() == "Ready. Fit runs offline; no network.");  // the one line of the Match tab
    CHECK(r.nen("match"));
    r.nc()->match();
    CHECK(r.nstate() == "fitting" && r.nc()->running());
    CHECK(!r.nen("match") && r.nen("stop"));
    // The inputs are fixed while a fit runs.
    r.c->dragEnd(5.5);
    CHECK(r.c->view().value("regionEnd").toDouble() > 6.0);
    CHECK(r.run_to_end());
    CHECK(*r.runs == 1);
    CHECK(r.nstate() == "good_enough");
    CHECK(r.nview().value("badge").toMap().value("key").toString() == "matched");
    CHECK(r.nview().value("toneName").toString() == "Lead crunch");  // from the card, never the sha
    CHECK(r.nview().value("features").toList().size() == 1);
    CHECK(r.inserts_on_track() == 0);  // a fit writes nothing to the strip

    r.nc()->apply();
    CHECK(r.nstate() == "applied");
    CHECK(r.inserts_on_track() == 1);
    const auto ins = r.doc.snapshot().edit->tracks[0]->inserts[0];
    CHECK(ins.plugin.id == "urn:sonora:native:tonematch");
    const model::InsertMix* applied_mix = r.doc.snapshot().mix.find_insert(ins.id);
    CHECK(applied_mix != nullptr && applied_mix->state.has_value());
    if (applied_mix == nullptr || !applied_mix->state) return;
    const model::StateRef& ref = *applied_mix->state;
    CHECK(ref.file == "Plugin State/" + ref.sha256 + ".state");
    // The saved state is on disk, names the model by its content address and parses.
    const std::string bytes = read_file(r.session / ref.file);
    CHECK(sha256_hex(bytes) == ref.sha256);
    tmc::PluginState st;
    CHECK(tmc::parse_state(bytes, st).empty() && st.has_model && st.model.sha256 == r.model_sha);
    std::string why;
    CHECK(r.doc.undo(why));
    CHECK(r.inserts_on_track() == 0);  // one Undo, the whole apply
}

void cancel_leaves_the_session_untouched_and_keep_best_writes_on_press() {
    Rig r;
    r.get_ready();
    r.outcome->kind = tmn::NeuralOutcome::Kind::Cancelled;
    r.outcome->report.stop = analyze::FitStop::Cancelled;
    r.outcome->report.baseline_score = 2.31f;
    r.outcome->report.neural_score = 1.87f;
    r.nc()->match();
    r.nc()->stop();
    CHECK(r.run_to_end());
    CHECK(r.nstate() == "cancelled");
    CHECK(r.nview().value("status").toString() == "Fit cancelled. Nothing is written to the session.");
    CHECK(r.inserts_on_track() == 0);
    CHECK(!fs::exists(r.state_file_dir()));  // nothing written by Cancel
    CHECK(r.nen("keepBest") && r.nen("match"));
    r.nc()->keepBest();
    CHECK(r.inserts_on_track() == 1);
    CHECK(r.nstate() == "applied");
    std::string why;
    CHECK(r.doc.undo(why) && r.inserts_on_track() == 0);
}

void a_cancel_that_did_not_beat_the_baseline_offers_nothing() {
    Rig r;
    r.get_ready();
    r.outcome->kind = tmn::NeuralOutcome::Kind::Cancelled;
    r.outcome->report.stop = analyze::FitStop::Cancelled;
    r.outcome->report.baseline_score = 1.0f;
    r.outcome->report.neural_score = 1.5f;
    r.nc()->match();
    r.run_to_end();
    CHECK(r.nstate() == "cancelled" && !r.nen("keepBest"));
    r.nc()->keepBest();
    CHECK(r.inserts_on_track() == 0);
}

void the_refusals_leave_the_strip_as_it_was() {
    {  // no session folder: nowhere to write the model
        Rig r;
        r.get_ready();
        r.nc()->setSessionFolderSource([] { return std::string(); });
        r.nc()->match();
        CHECK(!r.nc()->running() && *r.runs == 0);
        CHECK(r.nc()->notice().contains("no session folder") || r.nc()->notice().contains("session folder"));
    }
    {  // the plugin is not installed: nothing half applied, no state file
        Rig r(false);
        r.get_ready();
        r.nc()->match();
        r.run_to_end();
        CHECK(r.nstate() == "good_enough");
        r.nc()->apply();
        CHECK(r.inserts_on_track() == 0);
        CHECK(r.nc()->notice().contains("not installed"));
        CHECK(r.nstate() != "applied");
        CHECK(!fs::exists(r.state_file_dir()));
    }
    {  // the trainer fails: said, nothing kept
        Rig r;
        r.get_ready();
        r.outcome->kind = tmn::NeuralOutcome::Kind::Failed;
        r.outcome->has_report = false;
        r.outcome->message = "the reference is silent";
        r.nc()->match();
        r.run_to_end();
        CHECK(r.nstate() == "failed");
        CHECK(r.nview().value("status").toString() == "Fit failed: the reference is silent");
        CHECK(!r.nview().value("showResult").toBool());
    }
    {  // no base model: Match is off, the chain search stays
        Rig r(true, false);
        r.get_ready();
        CHECK(r.nstate() == "no_base_model" && !r.nen("match") && r.nen("nativeOnly"));
        r.nc()->match();
        CHECK(*r.runs == 0);
    }
}

void gpu_unavailable_asks_before_the_cpu() {
    Rig r;
    r.nc()->setGpuAvailable(false);
    r.get_ready();
    CHECK(r.nstate() == "gpu_unavailable");
    CHECK(r.nview().value("confirmCpu").toBool());
    r.nc()->match();
    CHECK(*r.runs == 0);  // Match does not start a CPU fit by itself
    r.nc()->startOnCpu();
    CHECK(r.nc()->running() && *r.runs == 1);
    r.run_to_end();
}

void a_dry_file_selects_paired_capture_and_the_request_carries_it() {
    Rig r;
    r.get_ready();
    r.nc()->chooseDry(QStringLiteral("/no/such/dry.wav"));
    CHECK(!r.nc()->notice().isEmpty());  // held
    CHECK(r.nview().value("mode").toString() == "isolated");
    r.nc()->chooseDry(QString::fromStdString(write_wav(r.root, "dry.wav", 6.0)));
    CHECK(r.nview().value("mode").toString() == "capture" && r.nview().value("showDry").toBool());
    CHECK(r.nview().value("expectedLine").toString() ==
          "Expected: up to Exact capture. Measured after the fit, not promised.");
}

void the_tone_tab_edits_are_staged_until_apply() {
    Rig r;
    r.get_ready();
    r.nc()->match();
    r.run_to_end();
    CHECK(r.nc()->sections().size() == 4);
    CHECK(r.nc()->panelValues().value("gate_threshold_db").toMap().value("text").toString() == "Off");
    CHECK(r.nc()->panelValues().value("mix").toMap().value("text").toString() == "100 %");
    CHECK(r.nc()->panelValues().value("model_variant").toMap().value("text").toString() == "Auto");
    r.nc()->paramPosition("input_db", 1.0);  // top of the range
    CHECK(r.nc()->panelValues().value("input_db").toMap().value("text").toString() == "24.0 dB");
    CHECK(r.nstate() == "edited_after_fit");
    CHECK(r.inserts_on_track() == 0);  // staged
    r.nc()->paramStep("model_variant", 2);
    CHECK(r.nc()->panelValues().value("model_variant").toMap().value("text").toString() == "Eco");
    r.nc()->apply();
    CHECK(r.inserts_on_track() == 1);
    const model::Insert& ins = r.doc.snapshot().edit->tracks[0]->inserts[0];
    const model::InsertMix* mix = r.doc.snapshot().mix.find_insert(ins.id);
    CHECK(mix != nullptr && mix->state.has_value());
    if (mix == nullptr || !mix->state) return;
    bool input = false, variant = false;
    for (const auto& p : mix->params) {
        input = input || (p.key == "input_db" && p.value == 24.0f);
        variant = variant || (p.key == "model_variant" && p.value == 2.0f);
    }
    CHECK(input && variant);  // the values shown, including the edits
    tmc::PluginState st;
    CHECK(tmc::parse_state(read_file(r.session / mix->state->file), st).empty());
    CHECK(st.params[static_cast<std::size_t>(tmc::Param::InputDb)] == 24.0f);
}

void the_library_opens_renames_and_deletes() {
    Rig r;
    r.get_ready();
    r.nc()->refreshLibrary();
    QVariantMap lib = r.nc()->library();
    CHECK(lib.value("baseModels").toList().size() == 1);
    CHECK(lib.value("baseModels").toList()[0].toMap().value("name").toString() == "Base model A");
    CHECK(lib.value("tones").toList().size() == 1);
    CHECK(lib.value("tones").toList()[0].toMap().value("name").toString() == "Lead crunch");
    const QString sha = QString::fromStdString(r.model_sha);

    r.nc()->openTone(sha);  // preview in the Tone tab; the strip is untouched
    CHECK(r.nview().value("toneName").toString() == "Lead crunch");
    CHECK(r.nen("apply") && r.inserts_on_track() == 0);

    CHECK(!r.nc()->renameTone(sha, QString()));  // refused loudly
    CHECK(!r.nc()->notice().isEmpty());
    CHECK(r.nc()->renameTone(sha, QStringLiteral("Rhythm")));
    CHECK(r.nc()->library().value("tones").toList()[0].toMap().value("name").toString() == "Rhythm");
    CHECK(r.nview().value("toneName").toString() == "Rhythm");

    // A plugin of the session uses it: the delete is refused, the file stays.
    r.nc()->apply();
    CHECK(r.inserts_on_track() == 1);
    CHECK(!r.nc()->deleteTone(sha));
    CHECK(fs::exists(r.session / "assets" / "tonematch" / (r.model_sha + ".nam")));
    std::string why;
    CHECK(r.doc.undo(why));  // the plugin goes: nothing names it now
    CHECK(r.nc()->deleteTone(sha));
    CHECK(r.nc()->library().value("tones").toList().isEmpty());
    CHECK(!fs::exists(r.session / "assets" / "tonematch" / (r.model_sha + ".nam")));
}

void a_missing_model_file_is_said_and_apply_is_off() {
    Rig r;
    r.get_ready();
    const QString sha = QString::fromStdString(r.model_sha);
    fs::remove(r.session / "assets" / "tonematch" / (r.model_sha + ".nam"));
    r.nc()->openTone(sha);
    CHECK(r.nstate() == "model_missing");
    CHECK(r.nview().value("held").toBool() && !r.nen("apply"));
    CHECK(r.nview().value("pluginWarning").toString().startsWith("Model file missing from the session"));
    // A damaged one is told apart.
    Rig d;
    d.get_ready();
    put(d.session / "assets" / "tonematch" / (d.model_sha + ".nam"), "replaced");
    d.nc()->openTone(QString::fromStdString(d.model_sha));
    CHECK(d.nstate() == "model_damaged");
}

void presets_are_copies_outside_the_session() {
    Rig r;
    r.get_ready();
    r.nc()->match();
    r.run_to_end();
    r.nc()->saveAsPreset();
    CHECK(r.nstate() == "saved_as_preset");
    CHECK(r.nview().value("status").toString() == "Saved as preset \"Lead crunch\". The model is copied with its card.");
    QVariantList presets = r.nc()->library().value("presets").toList();
    CHECK(presets.size() == 1);
    const QString sha = QString::fromStdString(r.model_sha);
    CHECK(fs::exists(r.presets / (r.model_sha + ".nam")));
    // Delete the session's tone, then load the preset back by its sha256.
    CHECK(r.nc()->deleteTone(sha));
    CHECK(r.nc()->library().value("tones").toList().isEmpty());
    r.nc()->loadPreset(sha);
    CHECK(r.nc()->library().value("tones").toList().size() == 1);
    CHECK(r.nc()->renamePreset(sha, QStringLiteral("Preset one")));
    CHECK(r.nc()->deletePreset(sha));
    CHECK(r.nc()->library().value("presets").toList().isEmpty());
}

// Opening the window again starts from an empty fit: nothing of the last stays.
void a_new_window_session_starts_empty() {
    Rig r;
    r.get_ready();
    r.nc()->match();
    r.run_to_end();
    CHECK(r.nview().value("showResult").toBool());
    r.c->open(0);
    CHECK(!r.nview().value("showResult").toBool() && r.nstate() == "none");
    CHECK(r.nview().value("toneStatus").toString() ==
          "No model fitted yet: the plugin is bypassed and the signal passes through.");
    CHECK(r.nc()->notice().isEmpty());
}

QObject* find_item(QQuickItem* it, const QString& name) {
    if (it->objectName() == name) return it;
    for (QQuickItem* c : it->childItems())
        if (QObject* hit = find_item(c, name)) return hit;
    return nullptr;
}
QObject* find(QObject* root, const char* name) {
    auto* item = qobject_cast<QQuickItem*>(root);
    return item ? find_item(item, QString::fromLatin1(name)) : nullptr;
}

void the_qml_shows_the_tabs_and_what_the_controller_says() {
    Rig r;
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/ToneMatchWindow.qml")));
    QVariantMap props;
    props.insert("controller", QVariant::fromValue(static_cast<QObject*>(r.c.get())));
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(o != nullptr);
    if (o == nullptr) return;
    QMetaObject::invokeMethod(o, "show", Q_ARG(QVariant, QVariant(0)));
    CHECK(find(o, "toneTab_Match") && find(o, "toneTab_Tone") && find(o, "toneTab_Library"));
    // The three modes, each with its ceiling before any fit.
    CHECK(find(o, "toneMode_capture") && find(o, "toneMode_isolated") && find(o, "toneMode_mix"));
    QObject* ceiling = find(o, "toneModeCeiling_capture");
    CHECK(ceiling != nullptr);
    if (ceiling) CHECK(ceiling->property("text").toString() == "Up to Exact capture");
    QObject* expected = find(o, "toneExpectedLine");
    CHECK(expected != nullptr);
    if (expected) CHECK(expected->property("text").toString() ==
                        "Expected: up to Matched. Measured after the fit, not promised.");
    QObject* status = find(o, "toneStatus");
    CHECK(status != nullptr);
    if (status) CHECK(status->property("text").toString() == "Drop a reference audio file here, or choose a file.");

    r.get_ready();
    if (status) CHECK(status->property("text").toString() == "Ready. Fit runs offline; no network.");
    r.nc()->match();
    CHECK(r.nc()->running());
    CHECK(find(o, "toneFitProgress") != nullptr && find(o, "toneNeuralStop") != nullptr);
    r.run_to_end();
    QObject* badge = find(o, "toneBadge");
    CHECK(badge != nullptr);
    CHECK(find(o, "toneFeatureChip_Spectrum") != nullptr);
    QObject* kept = find(o, "toneKeptLine");
    if (kept) CHECK(kept->property("text").toString() == "Kept: neural model");
    CHECK(find(o, "toneFitCard_baseline") != nullptr && find(o, "toneFitCard_neural") != nullptr);
    CHECK(find(o, "toneFitNeverWorse") != nullptr);

    // The Tone tab: the ADR-0304 cells for the ten controls, and Apply.
    QMetaObject::invokeMethod(o, "openTab", Q_ARG(QVariant, QVariant(1)));
    CHECK(find(o, "param_input_db") != nullptr && find(o, "param_gate_threshold_db") != nullptr);
    CHECK(find(o, "param_model_variant") != nullptr && find(o, "param_mix") != nullptr);
    CHECK(find(o, "toneNeuralApply") != nullptr && find(o, "toneSavePreset") != nullptr);
    QObject* name = find(o, "toneToneName");
    if (name) CHECK(name->property("text").toString() == "Tone name  \"Lead crunch\"");
    // The Library tab lists the session's tone.
    QMetaObject::invokeMethod(o, "openTab", Q_ARG(QVariant, QVariant(2)));
    CHECK(find(o, "toneLibraryTab") != nullptr);
    CHECK(find(o, ("toneLibraryRow_session_" + r.model_sha.substr(0, 8)).c_str()) != nullptr);
    delete o;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    a_fit_walks_from_files_to_apply_as_one_undo_step();
    cancel_leaves_the_session_untouched_and_keep_best_writes_on_press();
    a_cancel_that_did_not_beat_the_baseline_offers_nothing();
    the_refusals_leave_the_strip_as_it_was();
    gpu_unavailable_asks_before_the_cpu();
    a_dry_file_selects_paired_capture_and_the_request_carries_it();
    the_tone_tab_edits_are_staged_until_apply();
    the_library_opens_renames_and_deletes();
    a_missing_model_file_is_said_and_apply_is_off();
    presets_are_copies_outside_the_session();
    a_new_window_session_starts_empty();
    the_qml_shows_the_tabs_and_what_the_controller_says();
    if (failures == 0) std::printf("test_ui_tone_match_neural: all passed\n");
    return failures == 0 ? 0 : 1;
}
