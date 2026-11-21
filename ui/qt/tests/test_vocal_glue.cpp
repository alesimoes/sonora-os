// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Vocal Glue window end to end on a fake analyzer (ADR-0312/0313): the
// controller over a real document and insert chain. Seat from an analysis to
// Apply, one undo step that restores the session; Harmony from a key to Add
// as tracks, one undo step that removes the folder and its tracks, with the
// lead's file never written; the refusals that leave the session as it was;
// and the window's own QML loading and showing what the controller says.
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

#include <unistd.h>

#include "edit_controller.h"
#include "insert_controller.h"
#include "register_types.h"
#include "sonora/api/fake_engine.h"
#include "sonora/ui_vocal_glue/vocal_glue_fakes.h"
#include "timeline_document.h"
#include "vocal_glue_controller.h"

using namespace sonora;
using namespace sonora::ui;
namespace vg = sonora::ui_vocal_glue;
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

// A mono 16-bit WAV of a quiet tone.
void write_wav(const fs::path& p, double seconds, int rate = 48000) {
    fs::create_directories(p.parent_path());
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

struct Rig {
    fs::path folder = fs::temp_directory_path() / ("sonora-vg-qt-" + std::to_string(::getpid()));
    ModelDocument doc{make_empty_session(2, 48000)};
    InsertController inserts{doc};
    EditController edit{doc};
    std::shared_ptr<vg::JobOutcome> outcome = std::make_shared<vg::JobOutcome>();
    std::shared_ptr<std::vector<vg::JobRequest>> seen = std::make_shared<std::vector<vg::JobRequest>>();
    std::unique_ptr<VocalGlueController> c;

    explicit Rig(bool lead_file = true) {
        fs::remove_all(folder);
        fs::create_directories(folder / "Audio Files");
        api::PluginCatalog cat;
        cat.plugins = api::testing::fake_catalog();
        cat.plugins.push_back(native("eq", {"hpf_freq", "bell1_freq", "bell1_gain", "bell1_q", "high_shelf_gain"}));
        cat.plugins.push_back(native("deesser", {"frequency", "threshold", "range"}));
        cat.plugins.push_back(native("compressor", {"threshold", "ratio", "attack", "release"}));
        cat.plugins.push_back(native("saturator", {"drive", "mix"}));
        cat.plugins.push_back(native("vocal_balance", {}));
        cat.plugins.push_back(native("reverb", {"predelay", "decay"}));
        cat.plugins.push_back(native("delay", {"feedback"}));
        inserts.set_catalog(cat);
        if (lead_file) place_lead();
        VocalGlueController::Hooks hooks;
        hooks.session_folder = [this] { return folder.string(); };
        hooks.job_folder = [this] { return (folder / "job").string(); };
        auto out = outcome;
        auto log = seen;
        c = std::make_unique<VocalGlueController>(
            inserts, edit, hooks, [out, log](std::string&) -> std::unique_ptr<vg::VocalGlueRunner> {
                auto r = std::make_unique<vg::FakeVocalGlueRunner>();
                vg::JobProgress p;
                p.known = true;
                p.fraction = 0.5;
                p.evaluation = 7;
                p.budget = 300;
                r->steps.push_back(p);
                r->outcome = *out;
                struct Spy final : vg::VocalGlueRunner {
                    std::unique_ptr<vg::FakeVocalGlueRunner> in;
                    std::shared_ptr<std::vector<vg::JobRequest>> log;
                    bool start(const vg::JobRequest& q, std::string& e) override { log->push_back(q); return in->start(q, e); }
                    bool poll(vg::JobProgress& p, vg::JobOutcome& o) override { return in->poll(p, o); }
                    void cancel() override { in->cancel(); }
                };
                auto spy = std::make_unique<Spy>();
                spy->in = std::move(r);
                spy->log = log;
                return spy;
            });
    }
    ~Rig() { std::error_code ec; fs::remove_all(folder, ec); }

    // The lead: track 0's one region, its whole file from the start.
    void place_lead() {
        write_wav(folder / "Audio Files" / "Lead.wav", 4.0);
        std::string why;
        model::AddSource src;
        src.source.id = doc.reserve_id();
        src.source.path = "Audio Files/Lead.wav";
        src.source.channels = 1;
        src.source.length = 4 * 48000;
        model::PlaceRegion p;
        p.playlist = doc.snapshot().edit->tracks[0]->active_playlist;
        p.region.id = doc.reserve_id();
        p.region.name = "Lead";
        p.region.length = src.source.length;
        p.region.channels.push_back({src.source.id, 0});
        CHECK(doc.submit(src, why));
        CHECK(doc.submit(p, why));
    }

    model::Id track_id(int i) const { return doc.snapshot().edit->tracks[static_cast<std::size_t>(i)]->id; }
    size_t inserts_on(int t) const { return doc.snapshot().edit->tracks[static_cast<std::size_t>(t)]->inserts.size(); }
    QString seat_state() const { return c->seat().value("state").toString(); }
    QString harmony_state() const { return c->harmony().value("state").toString(); }

    bool wait_idle() {
        for (int i = 0; i < 20'000'000 && c->busy(); ++i) {
            c->pollNow();
            std::this_thread::yield();
        }
        return !c->busy();
    }

    void seat_outcome() {
        analyze::SeatReport r;
        r.track_id = std::to_string(track_id(0));
        r.region_start_s = 0;
        r.region_end_s = 4;
        r.evaluations = r.budget = 120;
        auto set = [](analyze::SeatValue& v, double x) { v.value = x; v.valid = true; };
        set(r.after.vocal_to_bed_lu, 2.0);
        set(r.after.masking_loss_db, 3.0);
        r.before = r.after;
        using analyze::StepTarget;
        auto step = [](StepTarget t, const std::string& id, std::vector<analyze::ProposalParam> ps,
                       const std::string& target = {}) {
            analyze::ProposalStep s;
            s.target = t;
            s.plugin_id = id;
            s.params = std::move(ps);
            s.target_id = target;
            return s;
        };
        r.proposal.chain.steps = {step(StepTarget::Track, "eq", {{"hpf_freq", 80}, {"bell1_gain", -2}}),
                                  step(StepTarget::Track, "deesser", {{"frequency", 6500}}),
                                  step(StepTarget::Track, "compressor", {{"threshold", -20}}),
                                  step(StepTarget::Track, "saturator", {{"drive", 4}}),
                                  step(StepTarget::NewAux, "reverb", {{"decay", 1.1}}, "room")};
        r.proposal.chain.steps[4].send_db = -18.0;
        r.proposal.bed_cuts = {{std::to_string(track_id(1)), 2800, -2.0, 1.4}};
        outcome->kind = vg::JobOutcome::Kind::Done;
        outcome->seat = r;
    }

    void harmony_outcome(double confidence = 0.9) {
        analyze::HarmonySpec spec;
        spec.key.tonic = 2;
        spec.key.confidence = confidence;
        spec.voices = analyze::harmony_preset(analyze::HarmonyPreset::ThirdAboveSixthBelow);
        analyze::HarmonyReport rep;
        rep.spec = spec;
        for (size_t i = 0; i < spec.voices.size(); ++i) {
            const std::string name = "Lead_harmony_" + std::to_string(i + 1) + ".wav";
            write_wav(folder / "job" / name, 4.0);
            rep.files.push_back({name, spec.voices[i].degree_offset});
        }
        rep.out_of_scale_notes = 2;
        outcome->kind = vg::JobOutcome::Kind::Done;
        outcome->harmony = rep;
    }

    void detect(double confidence) {
        outcome->kind = vg::JobOutcome::Kind::Done;
        outcome->key.key.tonic = 2;
        outcome->key.key.confidence = confidence;
        outcome->key.needs_confirmation = confidence < 0.5;
        c->open(0);
        c->detectKey();
        for (int i = 0; i < 100 && c->busy(); ++i) c->pollNow();
    }
};

void seat_apply_is_one_undo_step_and_undo_restores_the_session() {
    Rig r;
    r.c->open(0);
    r.seat_outcome();
    CHECK(r.seat_state() == "no_reference");
    r.c->analyse();
    CHECK(r.seat_state() == "analysing");
    CHECK(r.seen->size() == 1 && r.seen->back().kind == vg::JobRequest::Kind::Seat);
    CHECK(r.seen->back().track_id == std::to_string(r.track_id(0)));
    CHECK(r.seen->back().session_path == r.folder.string());
    CHECK(r.wait_idle());
    CHECK(r.seat_state() == "converged" || r.seat_state() == "partly_matched");
    CHECK(r.c->selectedBlock() == "eq");  // the first block's cells show
    CHECK(!r.c->sections().isEmpty());
    CHECK(r.inserts_on(0) == 0);
    r.c->apply();
    CHECK(r.seat_state() == "applied");
    CHECK(r.inserts_on(0) == 4);  // eq, deesser, compressor, saturator
    CHECK(r.inserts_on(1) == 1);  // the bed cut
    CHECK(r.doc.snapshot().edit->buses.size() == 1 && r.doc.snapshot().edit->buses[0].inserts.size() == 1);
    CHECK(r.doc.snapshot().edit->tracks[0]->sends.size() == 1);
    std::string why;
    CHECK(r.doc.undo(why));  // one Undo, the whole proposal
    CHECK(r.inserts_on(0) == 0 && r.inserts_on(1) == 0);
    CHECK(r.doc.snapshot().edit->buses.empty() && r.doc.snapshot().edit->tracks[0]->sends.empty());
}

void unchecked_blocks_are_not_applied() {
    Rig r;
    r.c->open(0);
    r.seat_outcome();
    r.c->analyse();
    r.wait_idle();
    r.c->setChecked("saturator", false);
    r.c->setChecked("cut.1", false);
    r.c->apply();
    CHECK(r.inserts_on(0) == 3 && r.inserts_on(1) == 0);
}

void a_missing_plugin_refuses_the_whole_apply() {
    Rig r;
    api::PluginCatalog cat;
    cat.plugins = api::testing::fake_catalog();
    cat.plugins.push_back(native("eq", {"hpf_freq", "bell1_gain", "bell1_freq", "bell1_q"}));
    r.inserts.set_catalog(cat);  // no deesser, compressor...
    r.c->open(0);
    r.seat_outcome();
    r.c->analyse();
    r.wait_idle();
    r.c->apply();
    CHECK(r.inserts_on(0) == 0 && r.inserts_on(1) == 0);  // nothing half applied
    CHECK(r.c->notice().contains("not installed"));
    CHECK(r.seat_state() != "applied");
}

void harmony_walks_from_a_key_to_tracks_in_one_undo_step() {
    Rig r;
    r.detect(0.9);
    CHECK(r.harmony_state() == "key_certain");
    CHECK(r.seen->back().kind == vg::JobRequest::Kind::DetectKey);
    CHECK(r.seen->back().vocal_path == (r.folder / "Audio Files" / "Lead.wav").string());
    const auto lead_size = fs::file_size(r.folder / "Audio Files" / "Lead.wav");
    r.harmony_outcome();
    r.c->render();
    CHECK(r.harmony_state() == "rendering");
    CHECK(r.seen->back().kind == vg::JobRequest::Kind::Harmony && r.seen->back().spec.voices.size() == 2);
    CHECK(r.wait_idle());
    CHECK(r.harmony_state() == "rendered");
    CHECK(r.c->harmony().value("renderedVoices").toInt() == 2);
    CHECK(r.doc.snapshot().edit->tracks.size() == 2);  // nothing added until asked

    r.c->addAsTracks();
    CHECK(r.wait_idle());
    CHECK(r.harmony_state() == "added");
    const auto& edit = *r.doc.snapshot().edit;
    CHECK(edit.tracks.size() == 4);
    CHECK(edit.folders.size() == 1 && edit.folders[0].members.size() == 2);
    CHECK(edit.folders[0].name == edit.tracks[0]->name + " Harmony");
    CHECK(edit.tracks[2]->name == edit.tracks[0]->name + " Harmony 1");
    const auto* m0 = r.doc.snapshot().mix.find(edit.tracks[2]->id);
    const auto* m1 = r.doc.snapshot().mix.find(edit.tracks[3]->id);
    CHECK(m0 && m1 && m0->pan > 0.39f && m1->pan < -0.39f);
    CHECK(fs::file_size(r.folder / "Audio Files" / "Lead.wav") == lead_size);  // the lead is never written
    std::string why;
    CHECK(r.doc.undo(why));  // one Undo takes the folder and both tracks
    CHECK(r.doc.snapshot().edit->tracks.size() == 2 && r.doc.snapshot().edit->folders.empty());
}

void an_uncertain_key_refuses_render_until_confirmed() {
    Rig r;
    r.detect(0.41);
    CHECK(r.harmony_state() == "key_uncertain");
    CHECK(!r.c->harmony().value("enabled").toMap().value("render").toBool());
    const size_t starts = r.seen->size();
    r.c->render();
    CHECK(r.seen->size() == starts);  // nothing ran
    CHECK(r.c->notice().contains("confirm"));  // held
    r.c->confirmKey();
    CHECK(r.harmony_state() == "key_confirmed");
    CHECK(r.c->harmony().value("enabled").toMap().value("render").toBool());
}

void a_lead_that_is_not_one_file_is_refused_and_says_so() {
    Rig r(false);  // track 0 has no region
    r.c->open(0);
    CHECK(r.harmony_state() == "lead_unusable");
    CHECK(r.c->harmony().value("status").toString().contains("Consolidate"));
    CHECK(!r.c->harmony().value("enabled").toMap().value("render").toBool());
    CHECK(!r.c->harmony().value("enabled").toMap().value("detectKey").toBool());
    r.c->detectKey();
    CHECK(r.seen->empty());
}

void cancelling_a_render_adds_nothing() {
    Rig r;
    r.detect(0.9);
    r.harmony_outcome();
    r.c->render();
    r.c->cancel();
    CHECK(r.wait_idle());
    CHECK(r.harmony_state() == "render_interrupted");
    CHECK(r.doc.snapshot().edit->tracks.size() == 2);
}

void a_new_session_of_the_window_starts_empty() {
    Rig r;
    r.detect(0.9);
    r.c->open(0);
    CHECK(r.harmony_state() == "key_unknown");
    CHECK(r.seat_state() == "no_reference");
    CHECK(r.c->notice().isEmpty() && r.c->sections().isEmpty());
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
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/VocalGlueWindow.qml")));
    QVariantMap props;
    props.insert("controller", QVariant::fromValue(static_cast<QObject*>(r.c.get())));
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(o != nullptr);
    if (o == nullptr) return;
    QMetaObject::invokeMethod(o, "show", Q_ARG(QVariant, QVariant(0)));
    CHECK(r.c->track() == 0);
    QObject* status = find(o, "vgHarmonyStatus");
    CHECK(status != nullptr);
    if (status) CHECK(status->property("text").toString() == "The key has not been detected. Detect it or choose the key.");
    QObject* render = find(o, "vgRender");
    CHECK(render != nullptr && !render->property("available").toBool());  // no key yet: Render is off
    CHECK(find(o, "vgWarning") != nullptr);                              // the standing notice
    r.detect(0.41);
    if (status) CHECK(status->property("text").toString().startsWith("Key is uncertain (0.41)"));
    CHECK(render && !render->property("available").toBool());
    r.c->confirmKey();
    CHECK(render && render->property("available").toBool());
    CHECK(find(o, "vgVibrato_0") != nullptr);

    r.seat_outcome();
    r.c->analyse();
    r.wait_idle();
    CHECK(find(o, "vgFeature_vocal_to_bed_lu") != nullptr && find(o, "vgFeature_ducking_db") != nullptr);
    CHECK(find(o, "vgCheck_eq") != nullptr && find(o, "vgCheck_cut.1") != nullptr);
    QObject* apply = find(o, "vgApply");
    CHECK(apply != nullptr && apply->property("available").toBool());
    delete o;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    seat_apply_is_one_undo_step_and_undo_restores_the_session();
    unchecked_blocks_are_not_applied();
    a_missing_plugin_refuses_the_whole_apply();
    harmony_walks_from_a_key_to_tracks_in_one_undo_step();
    an_uncertain_key_refuses_render_until_confirmed();
    a_lead_that_is_not_one_file_is_refused_and_says_so();
    cancelling_a_render_adds_nothing();
    a_new_session_of_the_window_starts_empty();
    the_qml_shows_what_the_controller_says();
    if (failures == 0) std::printf("test_ui_vocal_glue: all passed\n");
    return failures == 0 ? 0 : 1;
}
