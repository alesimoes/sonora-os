// SPDX-License-Identifier: GPL-3.0-or-later
//
// test_ui_tone_match_drum: the Tone Match window's Kick and Snare (docs/design/
// tone-match-drum.md, ADR-0325/0326) on the fake engine and a scripted
// analyzer: the class row accepts the drums, a run from a reference and the
// owner's track to Apply as one undo step, the refusals that leave the strip
// as it was, Cancel that keeps nothing, and the window's QML.
#include "tone_match_neural_rig.h"

#include "sonora/ui_tone_match/drum_fakes.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::tm_neural_test;
namespace an = sonora::analyze;

namespace {

constexpr auto kKick = an::InstrumentClass::Kick;

struct DrumRig {
    ModelDocument doc{make_empty_session(2, 48000)};
    InsertController inserts{doc};
    fs::path root;
    std::shared_ptr<tmn::DrumOutcome> outcome = std::make_shared<tmn::DrumOutcome>();
    std::shared_ptr<int> runs = std::make_shared<int>(0);
    std::unique_ptr<ToneMatchController> c;

    explicit DrumRig(bool with_saturator = true) {
        std::error_code ec;
        root = fs::temp_directory_path(ec) / ("sonora-tmd-qt-" + std::to_string(::getpid()) + "-" + std::to_string(Rig::counter()));
        fs::create_directories(root, ec);
        api::PluginCatalog cat;
        cat.plugins = api::testing::fake_catalog();
        cat.plugins.push_back(native("gate", {"threshold", "range", "attack", "hold", "release"}));
        cat.plugins.push_back(native("eq", {"bell1_freq", "bell1_gain", "bell2_freq", "bell2_gain"}));
        cat.plugins.push_back(native("transient", {"attack", "sustain"}));
        cat.plugins.push_back(native("compressor", {"threshold", "ratio", "attack", "release"}));
        if (with_saturator) cat.plugins.push_back(native("saturator", {"drive", "mode"}));
        inserts.set_catalog(cat);
        c = std::make_unique<ToneMatchController>(inserts);
        auto out = outcome;
        auto count = runs;
        c->drum()->setRunnerFactory([out, count](std::string&) -> std::unique_ptr<tmn::DrumRunner> {
            ++*count;
            auto r = std::make_unique<tmn::FakeDrumRunner>();
            tmn::DrumProgress p;
            p.known = true;
            p.evaluation = 7;
            p.budget = 400;
            r->steps.push_back(p);
            r->outcome = *out;
            return r;
        });
        *outcome = tmn::drum_report_outcome(kKick, 0.5);
    }
    ~DrumRig() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }

    ToneMatchDrumController* dc() const { return c->drum(); }
    QString state() const { return dc()->view().value("state").toString(); }
    bool en(const char* key) const { return dc()->view().value("enabled").toMap().value(key).toBool(); }
    bool wait_probe() {
        for (int i = 0; i < 20'000'000 && c->probing(); ++i) {
            c->pollNow();
            std::this_thread::yield();
        }
        return !c->probing();
    }
    bool run_to_end() {
        for (int i = 0; i < 1000 && dc()->running(); ++i) dc()->pollNow();
        return !dc()->running();
    }
    void get_ready(const char* cls = "kick") {
        c->open(0);
        c->loadReference(QString::fromStdString(write_wav(root, "ref.wav", 8.0)));
        wait_probe();
        c->useRegion();
        c->chooseDi(QString::fromStdString(write_wav(root, "track.wav", 6.0)));
        c->setClass(QString::fromLatin1(cls));
    }
    size_t inserts_on_track() const { return doc.snapshot().edit->tracks[0]->inserts.size(); }
};

void the_class_row_accepts_kick_and_snare() {
    DrumRig r;
    r.c->open(0);
    CHECK(r.c->drumClass() == "guitar" && !r.c->drumMode());
    r.c->setClass("snare");
    CHECK(r.c->drumMode() && r.c->drumClass() == "snare");
    CHECK(r.c->title() == "Tone Match Drum  -  Snare");
    r.c->setClass("kick");
    CHECK(r.c->drumClass() == "kick");
    r.c->setClass("guitar");
    CHECK(!r.c->drumMode() && r.c->drumClass() == "guitar");
    CHECK(!r.dc()->setClass("tuba"));  // a name that is none is refused, not guessed
    CHECK(!r.c->drumMode());
}

void a_run_walks_from_files_to_apply_as_one_undo_step() {
    DrumRig r;
    *r.outcome = tmn::drum_report_outcome(an::InstrumentClass::Snare, 0.5);
    r.get_ready("snare");
    CHECK(r.state() == "ready");
    CHECK(r.c->statusLine() == "Ready. Match runs offline; no network.");
    CHECK(r.c->view().value("enabled").toMap().value("match").toBool());  // the shared Match button is the drum's
    r.c->match();
    CHECK(r.dc()->running() && r.state() == "searching");
    CHECK(r.c->busy() && r.c->view().value("enabled").toMap().value("stop").toBool());
    // The inputs and the class are fixed while the analyzer runs.
    r.c->setClass("kick");
    CHECK(r.c->drumClass() == "snare");
    CHECK(r.run_to_end());
    CHECK(*r.runs == 1);
    CHECK(r.state() == "matched");
    const QVariantMap v = r.dc()->view();
    CHECK(v.value("badge").toMap().value("key").toString() == "matched");
    CHECK(v.value("cards").toList().size() == 6);
    CHECK(v.value("ownerHits").toMap().value("chips").toList().size() == 10);
    CHECK(v.value("referenceHits").toMap().value("chips").toList().size() == 9);
    CHECK(v.value("meterCount").toInt() > 0 && v.value("withinCount").toInt() == v.value("meterCount").toInt());
    CHECK(r.dc()->selectedStep() == 0 && !r.dc()->sections().isEmpty());
    CHECK(r.inserts_on_track() == 0);  // a run writes nothing to the strip

    r.c->apply();
    CHECK(r.state() == "applied");
    CHECK(r.inserts_on_track() == 6);
    CHECK(r.doc.snapshot().edit->tracks[0]->inserts[0].plugin.id == "urn:sonora:native:gate");
    std::string why;
    CHECK(r.doc.undo(why));
    CHECK(r.inserts_on_track() == 0);  // one Undo, the whole chain
}

void an_edit_is_what_apply_writes() {
    DrumRig r;
    r.get_ready();
    r.c->match();
    r.run_to_end();
    r.dc()->selectStep(4);
    CHECK(r.dc()->panelValues().contains("drive"));
    r.dc()->paramPosition("drive", 1.0);
    CHECK(r.state() == "edited");
    r.c->apply();
    CHECK(r.state() == "applied");
    const model::Insert& sat = r.doc.snapshot().edit->tracks[0]->inserts[4];
    const model::InsertMix* mix = r.doc.snapshot().mix.find_insert(sat.id);
    CHECK(mix != nullptr);
    bool changed = false;
    if (mix != nullptr)
        for (const auto& p : mix->params) changed = changed || (p.key == "drive" && p.value != 6.0f);
    CHECK(changed);
}

void cancel_keeps_nothing() {
    DrumRig r;
    r.get_ready();
    r.c->match();
    r.c->stop();
    CHECK(r.run_to_end());
    CHECK(r.state() == "cancelled");
    CHECK(r.dc()->view().value("cards").toList().isEmpty());
    CHECK(r.inserts_on_track() == 0 && !r.en("apply"));
    CHECK(r.en("match"));  // a second try is offered
}

void the_refusals_leave_the_strip_as_it_was() {
    {  // too few slots for six stages: five of the ten taken leaves five
        DrumRig r;
        std::string why;
        for (int s = 0; s < 5; ++s) CHECK(r.inserts.add(0, s, 0, why));
        r.get_ready();
        r.c->match();
        r.run_to_end();
        CHECK(r.state() == "not_enough_slots" && !r.en("apply"));
        const size_t before = r.inserts_on_track();
        r.c->apply();
        CHECK(r.inserts_on_track() == before);
    }
    {  // a plugin is not installed: nothing half applied, said and held
        DrumRig r(false);
        r.get_ready();
        r.c->match();
        r.run_to_end();
        r.c->apply();
        CHECK(r.inserts_on_track() == 0);
        CHECK(r.dc()->notice().contains("not installed"));
        CHECK(r.state() != "applied");
    }
    {  // the analyzer's own sentence for too few hits is held, with no result kept
        DrumRig r;
        r.outcome->kind = tmn::DrumOutcome::Kind::Failed;
        r.outcome->message = "too few clean hits (2 of 4): try another region";
        r.get_ready();
        r.c->match();
        r.run_to_end();
        CHECK(r.state() == "too_few_hits");
        CHECK(r.c->statusHeld());
        CHECK(r.c->statusLine().startsWith("Too few clean hits"));
        CHECK(r.en("match") && !r.en("apply"));
    }
    {  // no analyzer: said, nothing starts
        DrumRig r;
        r.dc()->setRunnerFactory([](std::string& why) -> std::unique_ptr<tmn::DrumRunner> {
            why = "the analyzer (sonora-analyze) was not found";
            return nullptr;
        });
        r.get_ready();
        r.c->match();
        CHECK(!r.dc()->running() && r.dc()->notice().contains("not found"));
    }
}

void a_new_session_of_the_window_starts_on_the_guitar() {
    DrumRig r;
    r.get_ready();
    r.c->match();
    r.run_to_end();
    CHECK(r.c->drumMode());
    r.c->open(0);
    CHECK(!r.c->drumMode() && r.c->drumClass() == "guitar");
    CHECK(r.dc()->notice().isEmpty() && r.dc()->sections().isEmpty());
    CHECK(r.state() == "empty");
}

void the_guitar_flow_does_not_run_for_a_drum() {
    DrumRig r;
    r.get_ready("guitar");
    CHECK(!r.dc()->active());
    r.dc()->match();  // not the drum flow's turn
    CHECK(!r.dc()->running() && *r.runs == 0);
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

void the_qml_offers_the_drums_and_shows_the_run() {
    DrumRig r;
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
    // The class row accepts Kick and Snare: no tooltip excuse, the buttons are available.
    QObject* kick = find(o, "toneClass_Kick");
    QObject* snare = find(o, "toneClass_Snare");
    CHECK(kick != nullptr && snare != nullptr);
    r.get_ready("guitar");
    if (kick) CHECK(kick->property("available").toBool() && !kick->property("active").toBool());
    CHECK(r.c->drumClass() == "guitar");
    r.c->setClass("kick");
    if (kick) CHECK(kick->property("active").toBool());
    QObject* status = find(o, "toneStatus");
    if (status) CHECK(status->property("text").toString() == "Ready. Match runs offline; no network.");
    CHECK(find(o, "toneDrumBlock") != nullptr);
    QObject* tone_tab = find(o, "toneTab_Tone");
    if (tone_tab) CHECK(!tone_tab->property("available").toBool());  // the model fit is the guitar's
    r.c->match();
    CHECK(find(o, "toneDrumProgress") != nullptr);
    r.run_to_end();
    CHECK(find(o, "toneDrumBadge") != nullptr && find(o, "toneMeter_Body") != nullptr);
    CHECK(find(o, "toneDrumHitsOwner") != nullptr && find(o, "toneDrumHitsReference") != nullptr);
    CHECK(find(o, "chainCard_0") != nullptr && find(o, "chainCard_5") != nullptr);
    CHECK(find(o, "toneApply") != nullptr && find(o, "toneMatch") != nullptr);
    QObject* count = find(o, "toneDrumHitsOwnerCount");
    if (count) CHECK(count->property("text").toString() == "8 used of 10 hits (min 4)");
    delete o;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    the_class_row_accepts_kick_and_snare();
    a_run_walks_from_files_to_apply_as_one_undo_step();
    an_edit_is_what_apply_writes();
    cancel_keeps_nothing();
    the_refusals_leave_the_strip_as_it_was();
    a_new_session_of_the_window_starts_on_the_guitar();
    the_guitar_flow_does_not_run_for_a_drum();
    the_qml_offers_the_drums_and_shows_the_run();
    if (failures == 0) std::printf("test_ui_tone_match_drum: all passed\n");
    return failures == 0 ? 0 : 1;
}
