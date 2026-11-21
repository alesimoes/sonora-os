// SPDX-License-Identifier: GPL-3.0-or-later
//
// test_ui_tone_match_neural_library: the library (open, rename, delete, presets), a missing or damaged model, and
// the window's QML showing the tabs and what the controller says.
#include "tone_match_neural_rig.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::tm_neural_test;

namespace {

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
    // Undoing the plugin is not enough: the history still holds it, and a
    // redo would bring back a plugin whose model was deleted.
    std::string why;
    CHECK(r.doc.undo(why));
    CHECK(!r.nc()->deleteTone(sha));
    CHECK(fs::exists(r.session / "assets" / "tonematch" / (r.model_sha + ".nam")));
}

void a_tone_no_plugin_names_is_deleted_with_its_file() {
    Rig r;
    r.get_ready();
    r.nc()->refreshLibrary();
    const QString sha = QString::fromStdString(r.model_sha);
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
    the_library_opens_renames_and_deletes();
    a_tone_no_plugin_names_is_deleted_with_its_file();
    a_missing_model_file_is_said_and_apply_is_off();
    presets_are_copies_outside_the_session();
    the_qml_shows_the_tabs_and_what_the_controller_says();
    if (failures == 0) std::printf("%s: all passed\n", "test_ui_tone_match_neural_library");
    return failures == 0 ? 0 : 1;
}
