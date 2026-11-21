// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match Drum window end to end on the fake engine (ADR-0325): the
// controller over a real insert chain and a scripted analyzer, from a
// reference file to Apply, with Apply undone in one step; the hit strip and
// the hit set handed to the analyzer; the refusals that leave the strip as it
// was; and the window's own QML loading and showing what the controller says,
// including the reserved Voice card and the RESIDUAL body pitch.
#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>

#include "insert_controller.h"
#include "register_types.h"
#include "sonora/api/fake_engine.h"
#include "sonora/ui_tone_match/drum_fakes.h"
#include "timeline_document.h"
#include "tone_match_drum_controller.h"

using namespace sonora;
using namespace sonora::ui;
namespace tmn = sonora::ui_tone_match;
namespace td = sonora::tonematch_drum;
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

// A mono 16-bit WAV of a quiet tone, `seconds` long.
std::string write_wav(const char* name, double seconds, int rate = 48000) {
    const fs::path p = fs::temp_directory_path() / (std::string("sonora-tmd-qt-") + name);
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

// What the scripted analyzer saw and what it answers, shared with the
// runners the controller makes (one per match).
struct Script {
    tmn::DrumRunOutcome outcome = tmn::fake_drum_outcome();
    tmn::DrumRequest last;
    std::string hits_text;  // the hit set the analyzer was handed, read when it started
    int starts = 0;
};

class ScriptedRunner final : public tmn::DrumRunner {
public:
    explicit ScriptedRunner(std::shared_ptr<Script> s) : s_(std::move(s)) {}
    bool start(const tmn::DrumRequest& r, std::string&) override {
        s_->last = r;
        ++s_->starts;
        s_->hits_text.clear();
        if (!r.hits_path.empty()) {
            std::ifstream in(r.hits_path);
            s_->hits_text.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        }
        step_ = true;
        return true;
    }
    bool poll(tmn::DrumRunProgress& p, tmn::DrumRunOutcome& out) override {
        if (step_) {
            step_ = false;
            p = tmn::fake_drum_progress(analyze::FitPhase::Shape, 2, 8);
            return false;
        }
        out = s_->outcome;
        if (cancelled_) out.kind = tmn::DrumRunOutcome::Kind::Cancelled;
        return true;
    }
    void cancel() override { cancelled_ = true; }

private:
    std::shared_ptr<Script> s_;
    bool step_ = false, cancelled_ = false;
};

std::vector<std::string> shape_keys() {
    std::vector<std::string> keys;
    for (const auto& s : td::param_specs()) keys.push_back(s.id);
    return keys;
}

struct Rig {
    ModelDocument doc{make_empty_session(2, 48000)};
    InsertController inserts{doc};
    std::shared_ptr<Script> script = std::make_shared<Script>();
    std::unique_ptr<ToneMatchDrumController> c;

    explicit Rig(bool with_plugin = true, bool with_hits = true, bool with_source = true) {
        api::PluginCatalog cat;
        cat.plugins = api::testing::fake_catalog();
        if (with_plugin) cat.plugins.push_back(native("tonematch_drum", shape_keys()));
        cat.plugins.push_back(native("gate", {"threshold", "release"}));
        cat.plugins.push_back(native("eq", {"bell1_freq", "bell1_gain"}));
        cat.plugins.push_back(native("transient", {"attack", "sustain"}));
        cat.plugins.push_back(native("compressor", {"threshold", "ratio"}));
        cat.plugins.push_back(native("saturator", {"drive"}));
        inserts.set_catalog(cat);
        ToneMatchDrumDeps deps;
        auto s = script;
        deps.runner = [s](std::string&) -> std::unique_ptr<tmn::DrumRunner> { return std::make_unique<ScriptedRunner>(s); };
        if (with_hits)
            deps.hit_finder = [](const std::string&, double, double, analyze::InstrumentClass cls, analyze::HitMap& out,
                                 std::string&) {
                out = analyze::fakes::fake_hit_map(cls, 8);
                return true;
            };
        if (with_source)
            deps.source = [](int, DrumSource& out, std::string&) {
                out = {"/takes/kick.wav", 42.1, 20.0};
                return true;
            };
        c = std::make_unique<ToneMatchDrumController>(inserts, std::move(deps));
    }

    QString state() const { return c->view().value("state").toString(); }
    bool wait_probe() {
        for (int i = 0; i < 20'000'000 && c->probing(); ++i) {
            c->pollNow();
            std::this_thread::yield();
        }
        return !c->probing();
    }
    bool wait_hits() {
        for (int i = 0; i < 20'000'000 && c->finding_hits(); ++i) {
            c->pollNow();
            std::this_thread::yield();
        }
        c->pollNow();
        return !c->finding_hits();
    }
    bool run_to_end() {
        for (int i = 0; i < 1000 && state() == "running"; ++i) c->pollNow();
        return state() != "running";
    }
    void get_ready() {
        c->open(0);
        c->setClass(QStringLiteral("kick"));
        c->loadReference(QString::fromStdString(write_wav("ref.wav", 8.0)));
        wait_probe();
        c->useRegion();
        wait_hits();
    }
    size_t inserts_on_track() const { return doc.snapshot().edit->tracks[0]->inserts.size(); }
};

void the_window_walks_from_a_file_to_a_match() {
    Rig r;
    r.c->open(0);
    r.c->setClass(QStringLiteral("kick"));
    CHECK(r.state() == "empty");
    r.c->loadReference(QString::fromStdString(write_wav("ref.wav", 8.0)));
    CHECK(r.wait_probe());
    CHECK(r.state() == "no_region");
    CHECK(r.c->minPeaks().size() == 1024);
    CHECK(r.c->view().value("referenceName").toString() == "sonora-tmd-qt-ref.wav");  // verbatim
    r.c->useRegion();
    CHECK(r.state() == "ready");  // the source came from the track
    CHECK(r.wait_hits());
    CHECK(r.c->view().value("hits").toList().size() == 11);  // chips and ticks
    r.c->match();
    CHECK(r.state() == "running");
    CHECK(r.script->starts == 1 && r.script->last.track_path == "/takes/kick.wav");
    CHECK(r.script->last.source_start_s == 42.1);
    CHECK(r.run_to_end());
    CHECK(r.state() == "matched");
}

void an_excluded_hit_is_handed_to_the_analyzer_and_changes_the_set() {
    Rig r;
    r.get_ready();
    r.c->match();
    r.run_to_end();
    CHECK(r.script->last.hits_path.empty());  // nothing excluded: the analyzer picks as it always does
    r.c->open(0);
    r.get_ready();
    r.c->toggleHit(1);
    CHECK(r.c->view().value("hitCountText").toString() == "7 used of 9 clean (min 4)");
    r.c->match();
    CHECK(!r.script->last.hits_path.empty());
    CHECK(r.script->hits_text.find("excluded by you") != std::string::npos);
    r.run_to_end();
    r.c->toggleHit(1);  // a result is dropped by the set it was made from
    CHECK(r.state() == "ready");
    CHECK(r.c->view().value("status").toString() == "Hit set changed: Match again to use it.");
    CHECK(!fs::exists(r.script->last.hits_path));  // the temporary file is gone with the run
}

void changing_the_class_asks_for_the_hits_again() {
    Rig r;
    r.get_ready();
    r.c->setClass(QStringLiteral("snare"));
    CHECK(r.wait_hits());
    CHECK(r.c->view().value("cls").toString() == "snare");
    CHECK(r.c->view().value("hits").toList().size() == 11);
}

void apply_is_one_undo_step_and_undo_restores_the_strip() {
    Rig r;
    r.get_ready();
    r.c->match();
    CHECK(r.run_to_end());
    CHECK(r.inserts_on_track() == 0);
    r.c->selectCard(2);  // the compressor: its values are the Insert panel's own cells
    CHECK(r.c->sections().size() == 1 && r.c->panelValues().contains("comp_ratio"));
    r.c->paramPosition("comp_ratio", 1.0);
    CHECK(r.state() == "edited");
    r.c->apply();
    CHECK(r.state() == "applied");
    CHECK(r.inserts_on_track() == 1);
    const auto ins = r.doc.snapshot().edit->tracks[0]->inserts[0];
    CHECK(ins.plugin.id == "urn:sonora:native:tonematch_drum");
    const model::InsertMix* mix = r.doc.snapshot().mix.find_insert(ins.id);
    CHECK(mix != nullptr);
    bool ratio = false;
    if (mix)
        for (const auto& p : mix->params) ratio = ratio || (p.key == "comp_ratio" && p.value == 20.0f);
    CHECK(ratio);  // the value on screen, not the fit's
    std::string why;
    CHECK(r.doc.undo(why));
    CHECK(r.inserts_on_track() == 0);
}

void apply_native_chain_writes_the_six_natives_in_one_step() {
    Rig r;
    r.get_ready();
    r.c->match();
    r.run_to_end();
    r.c->applyNative();
    CHECK(r.state() == "applied");
    CHECK(r.inserts_on_track() == 6);
    CHECK(r.doc.snapshot().edit->tracks[0]->inserts[0].plugin.id == "urn:sonora:native:gate");
    std::string why;
    CHECK(r.doc.undo(why));
    CHECK(r.inserts_on_track() == 0);
}

void too_few_slots_refuses_and_changes_nothing() {
    Rig r;
    std::string why;
    for (int s = 0; s < 10; ++s) CHECK(r.inserts.add(0, s, 0, why));  // every slot taken
    CHECK(r.inserts.free_slots(0).empty());
    r.get_ready();
    r.c->match();
    r.run_to_end();
    CHECK(r.state() == "no_free_slot");
    CHECK(!r.c->view().value("enabled").toMap().value("apply").toBool());
    const size_t before = r.inserts_on_track();
    r.c->apply();
    r.c->applyNative();
    CHECK(r.inserts_on_track() == before);
}

void a_missing_plugin_refuses_the_whole_apply() {
    Rig r(false);  // no Tone Match Drum in the catalog
    r.get_ready();
    r.c->match();
    r.run_to_end();
    r.c->apply();
    CHECK(r.inserts_on_track() == 0);  // nothing half applied
    CHECK(r.c->notice().contains("not installed"));
    CHECK(r.state() != "applied");
}

void stop_then_the_window_keeps_nothing() {
    Rig r;
    r.get_ready();
    r.c->match();
    r.c->stop();
    CHECK(r.run_to_end());
    CHECK(r.state() == "cancelled");
    CHECK(r.c->view().value("status").toString() == "Search stopped. Nothing is written to the track.");
    CHECK(r.c->view().value("showPitch").toBool() == false);
}

void a_build_with_no_hit_finder_and_no_source_says_so() {
    Rig r(true, false, false);
    r.c->open(0);
    r.c->setClass(QStringLiteral("kick"));
    r.c->loadReference(QString::fromStdString(write_wav("ref.wav", 8.0)));
    r.wait_probe();
    r.c->useRegion();
    CHECK(r.state() == "no_source");
    CHECK(!r.c->view().value("hitsAvailable").toBool());
    CHECK(r.c->view().value("hitsNote").toString().startsWith("Hit detection is not installed"));
    r.c->playHit(0);  // no preview path: says so, never plays nothing silently
    CHECK(r.c->notice().contains("not available in this build"));
}

void a_new_session_of_the_window_starts_empty() {
    Rig r;
    r.get_ready();
    r.c->match();
    r.run_to_end();
    r.c->open(0);
    CHECK(r.state() == "empty");
    CHECK(r.c->notice().isEmpty() && r.c->sections().isEmpty() && r.c->selectedCard() == -1);
    CHECK(r.c->view().value("hits").toList().isEmpty());
}

// Visual children, so Repeater delegates and Flickable contents are reached.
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

void the_qml_shows_what_the_controller_says() {
    Rig r;
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/ToneMatchDrumWindow.qml")));
    QVariantMap props;
    props.insert("controller", QVariant::fromValue(static_cast<QObject*>(r.c.get())));
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(o != nullptr);
    if (o == nullptr) return;
    QMetaObject::invokeMethod(o, "show", Q_ARG(QVariant, QVariant(0)));
    CHECK(r.c->track() == 0);  // show() ran: the window opened on track 1
    QObject* status = find(o, "drumStatus");
    CHECK(status != nullptr);
    if (status) CHECK(status->property("text").toString() == "Drop a reference audio file here, or choose a file.");
    // The reserved Voice card is drawn from the start, with its words.
    QObject* voice = find(o, "drumVoiceCard");
    CHECK(voice != nullptr);
    if (voice) CHECK(!voice->property("activeFocusOnTab").toBool());
    QObject* vstatus = find(o, "drumVoiceStatus");
    CHECK(vstatus != nullptr);
    if (vstatus) CHECK(vstatus->property("text").toString() == "pending owner decision");
    r.get_ready();
    CHECK(find(o, "drumHitChip_1") != nullptr && find(o, "drumHitChip_9") != nullptr);
    CHECK(find(o, "drumHitMarker_1") != nullptr);
    r.c->match();
    r.run_to_end();
    CHECK(find(o, "toneMeter_Attack") != nullptr);
    CHECK(find(o, "toneChip_Attack") != nullptr);
    QObject* chip = find(o, "toneChip_Body pitch");  // RESIDUAL, with its word
    CHECK(chip != nullptr && chip->property("visible").toBool());
    CHECK(find(o, "drumTimbreCard") != nullptr);
    CHECK(find(o, "drumApply") != nullptr && find(o, "drumApplyNative") != nullptr && find(o, "drumMatch") != nullptr);
    if (status) CHECK(status->property("text").toString() == "Matched: every feature within tolerance for this tier.");
    delete o;
}

void the_host_opens_the_drum_window_from_the_menu_signal() {
    Rig r;
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/ToneMatchHost.qml")));
    QVariantMap props;
    props.insert("drum", QVariant::fromValue(static_cast<QObject*>(r.c.get())));
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(o != nullptr);
    if (o == nullptr) return;
    CHECK(find(o, "toneMatchDrumWindow") != nullptr);
    QObject* win = find(o, "toneMatchDrumWindow");
    if (win) CHECK(!win->property("visible").toBool());
    QMetaObject::invokeMethod(o, "showDrum", Q_ARG(QVariant, QVariant(0)));
    if (win) CHECK(win->property("visible").toBool());
    CHECK(r.c->track() == 0);
    delete o;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    the_window_walks_from_a_file_to_a_match();
    an_excluded_hit_is_handed_to_the_analyzer_and_changes_the_set();
    changing_the_class_asks_for_the_hits_again();
    apply_is_one_undo_step_and_undo_restores_the_strip();
    apply_native_chain_writes_the_six_natives_in_one_step();
    too_few_slots_refuses_and_changes_nothing();
    a_missing_plugin_refuses_the_whole_apply();
    stop_then_the_window_keeps_nothing();
    a_build_with_no_hit_finder_and_no_source_says_so();
    a_new_session_of_the_window_starts_empty();
    the_qml_shows_what_the_controller_says();
    the_host_opens_the_drum_window_from_the_menu_signal();
    if (failures == 0) std::printf("test_ui_tone_match_drum: all passed\n");
    return failures == 0 ? 0 : 1;
}
