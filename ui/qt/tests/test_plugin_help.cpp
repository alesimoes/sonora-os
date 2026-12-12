// SPDX-License-Identifier: GPL-3.0-or-later
//
// The help of the native plug-ins (plugin_help_model.h, PluginHelpDialog.qml):
//   - every processor with a faceplate has a help page and every page belongs
//     to one: a "?" that opens nothing, or a page for no panel, is a defect;
//   - each page parses, carries every section, and names only parameters that
//     are in the processor's own source (a page that drifted would document a
//     control that does not exist) and covers every control its faceplate has;
//   - the circuit drawing is a well-formed SVG, and nothing on a page names a
//     maker, a brand or a model number (ADR-0011);
//   - the "?" shows on a panel with a faceplate and not on one without; it
//     opens a modal with the page, Esc and Close shut it, the panel stays.
#include <QGuiApplication>
#include <QFile>
#include <QRegularExpression>
#include <QXmlStreamReader>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include "clarity_rig.h"
#include "plugin_faceplate.h"
#include "plugin_help_model.h"
#include "scenes/faceplate_catalog.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::test;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

std::string slurp_sources(const std::string& native) {
    // The track finisher declares its parameters with the master's (finisher/src/param_tables.cpp).
    std::string all = native == "finisher_track" ? slurp_sources("finisher") : std::string();
    const auto dir = std::filesystem::path(SONORA_SOURCE_DIR) / "plugins" / "native" / native / "src";
    for (const auto& f : std::filesystem::directory_iterator(dir)) {
        std::ifstream in(f.path());
        std::stringstream s;
        s << in.rdbuf();
        all += s.str();
    }
    return all;
}

// A key a macro builds ("b1" "_threshold", the multiband's bands) is found as its prefix and its suffix.
bool in_source(const std::string& source, const std::string& key) {
    if (source.find("\"" + key + "\"") != std::string::npos) return true;
    const std::size_t us = key.find('_');
    return us != std::string::npos && source.find("\"" + key.substr(0, us) + "\"") != std::string::npos &&
           source.find("\"" + key.substr(us) + "\"") != std::string::npos;
}

// Makers, brands and models the pages must never name: whole words, any case.
// Our own product names are "AS-<model>" (owner, 2026-12-01), so a model number
// right after "AS-" is ours; the same number bare, or any maker, is not.
bool names_a_brand(const QString& text, QString* which) {
    static const QStringList kBrands = {"pultec", "fairchild", "teletronix", "la-2a", "la2a", "1176", "urei", "neve",
                                        "ssl", "api", "ampex", "studer", "manley", "marshall", "fender", "hammond",
                                        "moog", "lexicon", "eventide", "universal audio", "waves", "pro tools",
                                        "logic pro", "neumann", "telefunken", "tascam", "revox"};
    for (const QString& b : kBrands) {
        const bool is_model = b.contains(QRegularExpression(QStringLiteral("[0-9]")));
        const QRegularExpression re(QStringLiteral("(?<![A-Za-z0-9])") +
                                        (is_model ? QStringLiteral("(?<!AS-)") : QString()) + QRegularExpression::escape(b) +
                                        QStringLiteral("(?![A-Za-z0-9])"),
                                    QRegularExpression::CaseInsensitiveOption);
        if (re.match(text).hasMatch()) {
            *which = b;
            return true;
        }
    }
    return false;
}

// The check itself: the AS- name passes, the bare model and the makers do not.
int brand_check() {
    QString which;
    CHECK(!names_a_brand(QStringLiteral("AS-1176 FET peak limiter, after the classic FET unit"), &which));
    CHECK(names_a_brand(QStringLiteral("a 1176 style limiter"), &which) && which == QStringLiteral("1176"));
    CHECK(names_a_brand(QStringLiteral("AS-1176 and a bare 1176"), &which));
    CHECK(names_a_brand(QStringLiteral("AS 1176"), &which));
    CHECK(names_a_brand(QStringLiteral("like a Neve console"), &which));
    CHECK(names_a_brand(QStringLiteral("AS-Neve"), &which));
    CHECK(names_a_brand(QStringLiteral("Universal Audio"), &which));
    return 0;
}

int pages() {
    std::set<std::string> have;
    for (const QString& n : PluginHelpModel::natives()) have.insert(n.toStdString());
    std::set<std::string> want;
    for (const Faceplate& f : faceplates()) want.insert(f.native);
    CHECK(have == want);
    CHECK(want.size() >= 34);

    for (const Faceplate& f : faceplates()) {
        const QString native = QString::fromStdString(f.native);
        QString error;
        const QVariantMap page = PluginHelpModel::load(native, &error);
        if (page.isEmpty()) std::fprintf(stderr, "FAIL %s: %s\n", f.native.c_str(), error.toStdString().c_str());
        CHECK(!page.isEmpty());
        CHECK(page.value(k("title")).toString().size() > 8 && page.value(k("tagline")).toString().size() > 8);
        CHECK(page.value(k("what")).toString().size() > 60);
        CHECK(page.value(k("when")).toList().size() >= 2 && page.value(k("how_to")).toList().size() >= 3);
        CHECK(page.value(k("technical")).toList().size() >= 3);
        CHECK(!page.value(k("circuit_caption")).toString().isEmpty());
        // The panel's own product name is the one the page leads with.
        CHECK(page.value(k("product")).toString().toStdString() == f.product);

        const std::string source = slurp_sources(f.native);
        std::set<std::string> keys;
        for (const QVariant& v : page.value(k("controls")).toList()) {
            const QVariantMap c = v.toMap();
            for (const char* field : {"key", "label", "range", "default", "what"}) {
                if (c.value(k(field)).toString().isEmpty())
                    std::fprintf(stderr, "FAIL %s: a control has no %s\n", f.native.c_str(), field);
                CHECK(!c.value(k(field)).toString().isEmpty());
            }
            const std::string key = c.value(k("key")).toString().toStdString();
            if (!in_source(source, key))
                std::fprintf(stderr, "FAIL %s: help names \"%s\", which plugins/native/%s does not have\n", f.native.c_str(),
                             key.c_str(), f.native.c_str());
            CHECK(in_source(source, key));
            CHECK(keys.insert(key).second);
        }
        for (const std::string& key : f.required) {
            if (keys.count(key) == 0)
                std::fprintf(stderr, "FAIL %s: the faceplate has \"%s\", the help does not\n", f.native.c_str(), key.c_str());
            CHECK(keys.count(key) == 1);
        }

        // The drawing: well-formed XML, an <svg> with a title, no link out.
        QFile svg(PluginHelpModel::resource(page.value(k("circuit")).toString()));
        CHECK(svg.open(QIODevice::ReadOnly));
        const QByteArray bytes = svg.readAll();
        QXmlStreamReader xml(bytes);
        QString root;
        bool titled = false;
        while (!xml.atEnd()) {
            if (xml.readNext() == QXmlStreamReader::StartElement) {
                if (root.isEmpty()) root = xml.name().toString();
                if (xml.name() == QLatin1String("title")) titled = true;
            }
        }
        if (xml.hasError()) std::fprintf(stderr, "FAIL %s: svg: %s\n", f.native.c_str(), xml.errorString().toStdString().c_str());
        CHECK(!xml.hasError() && root == k("svg") && titled);
        CHECK(!bytes.contains("href=") && !bytes.contains("<script"));

        // Nothing names a maker or a model, in the page or its drawing.
        QFile json(PluginHelpModel::resource(QStringLiteral("help/") + native + QStringLiteral(".json")));
        CHECK(json.open(QIODevice::ReadOnly));
        QString which;
        if (names_a_brand(QString::fromUtf8(json.readAll()) + QString::fromUtf8(bytes), &which))
            std::fprintf(stderr, "FAIL %s names \"%s\"\n", f.native.c_str(), which.toStdString().c_str());
        CHECK(!names_a_brand(QString::fromUtf8(bytes), &which));
    }

    // A page that is not there is refused with its reason, not shown empty.
    QString error;
    CHECK(PluginHelpModel::load(k("no_such_plugin"), &error).isEmpty() && !error.isEmpty());
    PluginHelpModel model;
    model.setPlugin(k("no_such_plugin"));
    CHECK(!model.available() && !model.error().isEmpty() && model.circuitUrl().isEmpty());
    model.setPlugin(k("opto"));
    CHECK(model.available() && model.error().isEmpty() && model.circuitUrl().startsWith(k("qrc:/")));
    return 0;
}

int modal() {
    api::PluginInfo plain = facecat::entry("x", "Plain", {facecat::knob("gain", "Gain", -12.0f, 12.0f, 0.0f, "dB", "")},
                                           false);
    plain.id = "urn:other:plain";
    plain.vendor = "Someone";
    ClarityRig r(2, {facecat::opto(), plain});
    CHECK(r.open("mix", 1600, 900));

    r.show_panel(0);
    CHECK(r.inserts.panelNative() == k("opto"));
    QQuickItem* help = named(r.root, k("insertPanelHelp"));
    // The modal hangs on the window's content item, beside the scene's root, not under it.
    QQuickItem* dialog = named(r.view.contentItem(), k("pluginHelpDialog"));
    CHECK(help != nullptr && help->isVisible() && dialog != nullptr && !dialog->isVisible());
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(help));
    r.settle();
    CHECK(dialog->isVisible());
    // It covers the window, not the strip of the panel.
    CHECK(dialog->width() >= r.root->width() - 1 && dialog->height() >= r.root->height() - 1);
    CHECK(named(dialog, k("pluginHelpTitle"))->property("text").toString().contains(k("AS-2A")));
    for (const char* section : {"overview", "how", "controls", "technical", "circuit"})
        CHECK(named(dialog, k("pluginHelpSection_") + k(section)) != nullptr);
    CHECK(named(dialog, k("pluginHelpControl_peak_reduction")) != nullptr);
    CHECK(named(dialog, k("pluginHelpCircuit")) != nullptr);
    // The key profile stands aside while it is open.
    CHECK(QTest::qWaitForWindowActive(&r.view));
    QTest::keyClick(&r.view, Qt::Key_Escape);
    r.settle();
    CHECK(!dialog->isVisible());
    // Esc closed the help, not the panel under it.
    CHECK(r.inserts.panelTrack() == 0 && named(r.root, k("insertPanelHelp"))->isVisible());

    QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(help));
    r.settle();
    CHECK(dialog->isVisible());
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(named(dialog, k("pluginHelpClose"))));
    r.settle();
    CHECK(!dialog->isVisible());
    r.inserts.closePanel();
    r.polish();

    // A plug-in with no faceplate has no page and no "?".
    r.show_panel(1);
    CHECK(r.inserts.panelNative().isEmpty());
    CHECK(!named(r.root, k("insertPanelHelp"))->isVisible());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (brand_check()) return 1;
    if (pages()) return 1;
    std::printf("  pages: ok\n");
    if (modal()) return 1;
    std::printf("plugin_help: ok\n");
    return 0;
}
