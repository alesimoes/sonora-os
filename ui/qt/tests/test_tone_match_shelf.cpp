// SPDX-License-Identifier: GPL-3.0-or-later
//
// test_ui_tone_match_shelf: the Library tab's shared tone library section over a real library folder: Import of
// several files and a folder with the licence and origin given, a refusal held per file, search, rename, Remove
// asked first for an item the session uses, Re-link of a lost file, and the section's QML in the window.
#include <QUrl>
#include <initializer_list>
#include <iterator>
#include <set>

#include "tone_match_neural_rig.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::tm_neural_test;

namespace {

const char* const kData = SONORA_SHELF_TEST_DATA;

std::string read_bytes(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

struct ShelfRig {
    Rig r;
    std::set<std::string> used;
    fs::path in;
    ToneShelfController shelf{[this] { return used; }};
    ShelfRig() {
        in = r.root / "incoming";
        fs::create_directories(in / "pack");
        put(in / "crunch.nam", read_bytes(fs::path(kData) / "tiny.nam"));
        put(in / "pack" / "lead.nam", read_bytes(fs::path(kData) / "mixed.nam"));
        put(in / "pack" / "broken.nam", "not a network");
        shelf.setRoot((r.root / "library").string());
    }
    QVariantList urls(std::initializer_list<fs::path> paths) const {
        QVariantList out;
        for (const fs::path& p : paths) out.push_back(QUrl::fromLocalFile(QString::fromStdString(p.string())).toString());
        return out;
    }
    QVariantMap capture(int i) const { return shelf.captures()[i].toMap(); }
};

void import_takes_files_and_a_folder_and_holds_each_refusal() {
    ShelfRig s;
    CHECK(s.shelf.available() && s.shelf.captures().isEmpty());
    s.shelf.importUrls(s.urls({s.in / "crunch.nam", s.in / "pack"}), QStringLiteral("cc"), QStringLiteral(" CC BY 4.0 "),
                       QStringLiteral("my reamp"));
    CHECK(s.shelf.summary() == "2 imported, 1 refused (each says why below).");
    CHECK(s.shelf.lines().size() == 3);
    bool refused_named = false;
    for (const QVariant& l : s.shelf.lines()) {
        const QVariantMap m = l.toMap();
        if (m.value("file").toString() == "broken.nam")
            refused_named = !m.value("ok").toBool() && m.value("text").toString().size() > 20;
    }
    CHECK(refused_named);
    CHECK(s.shelf.captures().size() == 2);
    CHECK(s.capture(0).value("name").toString() == "crunch");
    CHECK(s.capture(0).value("licence").toString() == "Creative Commons: CC BY 4.0");  // trimmed, as given
    CHECK(s.capture(0).value("origin").toString() == "my reamp");
    // A licence word this build does not know is kept as unknown, never promoted.
    s.shelf.dismiss();
    CHECK(s.shelf.summary().isEmpty() && s.shelf.lines().isEmpty());
}

void search_rename_and_remove_ask_before_an_item_in_use_goes() {
    ShelfRig s;
    s.shelf.importUrls(s.urls({s.in / "crunch.nam", s.in / "pack" / "lead.nam"}), QStringLiteral("made-up"), QString(),
                       QString());
    CHECK(s.shelf.captures().size() == 2);
    CHECK(s.capture(0).value("licence").toString() == "Licence unknown");
    s.shelf.setQuery(QStringLiteral("LEA"));
    CHECK(s.shelf.captures().size() == 1 && s.capture(0).value("name").toString() == "lead");
    s.shelf.setQuery(QString());
    const QString crunch = s.capture(0).value("sha256").toString();
    CHECK(!s.shelf.rename(crunch, QStringLiteral("  ")) && !s.shelf.notice().isEmpty());  // refused, held
    CHECK(s.shelf.rename(crunch, QStringLiteral("Clean crunch")) && s.shelf.notice().isEmpty());
    CHECK(s.capture(0).value("name").toString() == "Clean crunch");

    s.used = {crunch.toStdString()};
    s.shelf.refresh();
    CHECK(s.capture(0).value("inUse").toBool());
    s.shelf.remove(crunch);
    CHECK(s.shelf.captures().size() == 2);  // nothing went
    CHECK(s.shelf.confirm().value("text").toString().startsWith("\"Clean crunch\" is used by an insert of this session."));
    s.shelf.cancelRemove();
    CHECK(s.shelf.confirm().isEmpty() && s.shelf.captures().size() == 2);
    s.shelf.remove(crunch);
    s.shelf.confirmRemove();
    CHECK(s.shelf.confirm().isEmpty() && s.shelf.captures().size() == 1);
    s.shelf.remove(s.capture(0).value("sha256").toString());  // not in use: no question
    CHECK(s.shelf.captures().isEmpty() && s.shelf.confirm().isEmpty());
}

void a_lost_file_is_relinked_only_by_its_own_bytes() {
    ShelfRig s;
    s.shelf.importUrls(s.urls({s.in / "crunch.nam"}), QStringLiteral("own"), QString(), QString());
    const QString sha = s.capture(0).value("sha256").toString();
    std::error_code ec;
    fs::remove(s.r.root / "library" / "nam" / (sha.toStdString() + ".nam"), ec);
    s.shelf.refresh();
    CHECK(!s.capture(0).value("present").toBool());
    CHECK(s.capture(0).value("detail").toString().startsWith("FILE MISSING"));
    s.shelf.relink(sha, s.urls({s.in / "pack" / "lead.nam"})[0].toString());
    CHECK(s.shelf.summary() == "Not re-linked: the file is not that item.");
    CHECK(!s.capture(0).value("present").toBool());
    s.shelf.relink(sha, s.urls({s.in / "crunch.nam"})[0].toString());
    CHECK(s.shelf.summary() == "Re-linked." && s.capture(0).value("present").toBool());
    CHECK(s.capture(0).value("licence").toString() == "Own recording");  // what the card said stays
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

// The section is in the window's Library tab and draws what the controller holds.
void the_window_shows_the_section() {
    Rig r;
    r.nc()->shelfController()->setRoot((r.root / "library").string());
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
    QMetaObject::invokeMethod(o, "openTab", Q_ARG(QVariant, QVariant(2)));
    CHECK(find(o, "toneShelf") != nullptr);
    CHECK(find(o, "toneShelfImport") != nullptr && find(o, "toneShelfImportFolder") != nullptr);
    CHECK(find(o, "toneShelfDrop") != nullptr && find(o, "toneShelfSearch") != nullptr);
    CHECK(find(o, "toneShelfLicence_unknown") != nullptr && find(o, "toneShelfOrigin") != nullptr);
    QObject* empty = find(o, "toneShelfEmpty");
    CHECK(empty != nullptr && empty->property("text").toString().startsWith("Nothing imported yet."));
    delete o;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    import_takes_files_and_a_folder_and_holds_each_refusal();
    search_rename_and_remove_ask_before_an_item_in_use_goes();
    a_lost_file_is_relinked_only_by_its_own_bytes();
    the_window_shows_the_section();
    if (failures == 0) std::printf("%s: all passed\n", "test_ui_tone_match_shelf");
    return failures == 0 ? 0 : 1;
}
