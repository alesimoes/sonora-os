// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of the controls' tooltips (FaceHelp.js): every unit gets an answer,
// a key two units share says what it does on each, and an unknown key says nothing.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <cstdio>

#include "register_types.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

struct Words {
    QQmlEngine engine;
    QObject* object = nullptr;

    Words() {
        QQmlComponent c(&engine);
        c.setData("import QtQml\n"
                  "import \"qrc:/sonora/qml/FaceHelp.js\" as W\n"
                  "QtObject {\n"
                  "  function help(key, unit) { return W.help(key, unit) }\n"
                  "  function unit(only) { return W.unit(k => k === only) }\n"
                  "}\n",
                  QUrl(QStringLiteral("qrc:/sonora/qml/FaceHelpTest.qml")));
        object = c.create();
        if (object == nullptr) std::fprintf(stderr, "%s\n", qPrintable(c.errorString()));
    }
    ~Words() { delete object; }

    // "<threw>" when the script did not answer.
    QString help(const char* key, const char* unit) { return call("help", key, unit); }
    QString unit(const char* only) {
        QVariant out;
        QMetaObject::invokeMethod(object, "unit", Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, QString(only)));
        return out.toString();
    }

private:
    QString call(const char* fn, const char* a, const char* b) {
        QVariant out;
        QMetaObject::invokeMethod(object, fn, Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, QString(a)),
                                  Q_ARG(QVariant, QString(b)));
        return out.isValid() ? out.toString() : QStringLiteral("<threw>");
    }
};

int run() {
    Words w;
    CHECK(w.object != nullptr);
    // A shared word, whatever the unit.
    for (const char* unit : {"", "tuner", "chorus", "reverb", "stereo_lock", "bass_mono", "resonance", "filter"})
        CHECK(w.help("width", unit).startsWith(QLatin1String("Stereo width")));
    CHECK(w.help("no_such_key", "").isEmpty());
    // One key, two units.
    CHECK(w.help("detect", "").startsWith(QLatin1String("REL compares")));
    CHECK(w.help("detect", "resonance").startsWith(QLatin1String("How far a frequency")));
    CHECK(w.help("range", "tuner") != w.help("range", ""));
    CHECK(w.help("b3_depth", "stereo_lock") == w.help("depth", "stereo_lock"));
    CHECK(w.help("voicing", "chorus").startsWith(QLatin1String("Wide keeps")));
    // Each unit is known by its own parameter.
    CHECK(w.unit("max_cut") == QLatin1String("resonance"));
    CHECK(w.unit("env_sens") == QLatin1String("filter"));
    CHECK(w.unit("idle_level") == QLatin1String("vocal_rider"));
    CHECK(w.unit("scale") == QLatin1String("tuner"));
    CHECK(w.unit("mono_safety") == QLatin1String("micro_pitch"));
    CHECK(w.help("low_cut", "micro_pitch").startsWith(QLatin1String("The copies'")));
    CHECK(w.unit("low_q") == QLatin1String("stepped_eq"));
    CHECK(w.help("low_q", "stepped_eq").startsWith(QLatin1String("AUTO")));
    CHECK(w.unit("air_freq") == QLatin1String("air"));
    CHECK(w.unit("ramp") == QLatin1String("rotary"));
    CHECK(w.unit("tank") == QLatin1String("spring"));
    CHECK(w.unit("retrigger") == QLatin1String("drumtrigger"));
    CHECK(w.unit("filter_pos") == QLatin1String("channel"));
    CHECK(w.unit("high_bell") == QLatin1String("console_eq"));
    CHECK(w.help("mode", "root").startsWith(QLatin1String("Enhance:")) && w.help("mode", "root").contains(QLatin1String("Generate:")));
    CHECK(w.unit("gain").isEmpty());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (run() != 0) return 1;
    std::puts("face help ok");
    return 0;
}
