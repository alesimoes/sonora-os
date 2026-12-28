// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tone library in an amp or cabinet panel, and the dialog for a capture
// or response the session names and does not hold, against a scripted
// engine: what plugin.file.get answers decides what is shown, a choice sends
// plugin.file.set with the library's file, the engine's answer moves the
// mark or keeps the item with its refusal, and both QML files load and draw
// what their controllers hold.
//
//   test_ui_tone_match_slots
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QUrl>

#include <string>
#include <vector>

#include "../../tone_match/tests/slot_test_support.h"
#include "missing_models_controller.h"
#include "register_types.h"
#include "sonora/api/plugin_files.h"
#include "tone_slot_picker_controller.h"

namespace {

using namespace sonora;
using namespace sonora::ui;
using namespace slot_test;

const char* const kAmp = "urn:sonora:native:amp";

// What the engine was sent, and the answers a test gives.
struct Engine {
    struct Sent {
        uint64_t seq;
        std::string command, argument;
    };
    std::vector<Sent> sent;
    std::vector<std::string> held;
    bool offers = true;
    uint64_t next = 100;

    TrimFiles::Link link() {
        TrimFiles::Link l;
        l.available = [this] { return offers; };
        l.send = [this](const std::string& c, const std::string& a) {
            sent.push_back({++next, c, a});
            return next;
        };
        l.hold = [this](const std::string& t) { held.push_back(t); };
        return l;
    }
    static std::string info(uint64_t insert, const std::string& slot, const std::string& ext, const std::string& path) {
        api::InsertInfo i;
        i.insert = insert;
        i.files.push_back({slot, "File", {ext}, path});
        return api::encode_insert_info(i);
    }
    const Sent* last(const char* command) const {
        for (auto it = sent.rbegin(); it != sent.rend(); ++it)
            if (it->command == command) return &*it;
        return nullptr;
    }
};

QVariantMap row(const QVariantMap& view, int i) { return view["rows"].toList()[i].toMap(); }

int test_the_picker_lists_chooses_and_shows_what_the_engine_answered() {
    Scratch s("qt-picker");
    write_all(s.in("crunch.nam"), net("tiny"));
    write_all(s.in("lead.nam"), net("mixed"));
    {
        const ui_tone_match::SharedShelf seed(s.lib());
        CHECK(seed.import_paths({s.in("crunch.nam"), s.in("lead.nam")}, {}).imported == 2);
    }
    Engine e;
    uint64_t open_insert = 7;
    std::string open_plugin = kAmp;
    ToneSlotPickerController p([&](uint64_t& insert, std::string& plugin) {
        insert = open_insert;
        plugin = open_plugin;
        return open_insert != 0;
    });
    p.setLink(e.link());
    p.setRoot(s.lib());
    // Asked, not yet answered: no picker that might not work.
    CHECK(e.last(api::kCommandPluginFileGet) != nullptr && !p.view()["visible"].toBool());
    CHECK(p.onReply(e.sent.back().seq, true, Engine::info(7, "model", "nam", "")));
    CHECK(p.view()["visible"].toBool() && p.view()["title"].toString() == "AMP CAPTURE");
    CHECK(p.view()["current"].toString() == "Built-in" && p.view()["rows"].toList().size() == 2);
    p.setQuery(QStringLiteral("lea"));
    CHECK(p.view()["rows"].toList().size() == 1 && row(p.view(), 0)["name"].toString() == "lead");
    p.setQuery(QString());

    const std::string sha = sha256_hex(net("mixed"));
    p.choose(QString::fromStdString(sha));
    const Engine::Sent* set = e.last(api::kCommandPluginFileSet);
    CHECK(set != nullptr);
    api::PluginFileSet m;
    std::string why;
    CHECK(api::decode_plugin_file_set(set->argument, m, why));
    CHECK(m.insert == 7 && m.slot == "model" && sha256_hex(read_all(m.path)) == sha);
    CHECK(p.view()["busy"].toBool() && p.view()["current"].toString() == "Built-in");  // not set until the engine says so
    CHECK(p.onReply(set->seq, true, Engine::info(7, "model", "nam", m.path)));
    CHECK(!p.view()["busy"].toBool() && p.view()["current"].toString() == "lead");
    CHECK(row(p.view(), 1)["current"].toBool() && !row(p.view(), 0)["current"].toBool());

    // A refusal keeps the slot and is held.
    p.choose(QString::fromStdString(sha256_hex(net("tiny"))));
    CHECK(p.onReply(e.last(api::kCommandPluginFileSet)->seq, false, "over the class E budget"));
    CHECK(e.held.size() == 1 && e.held[0] == "over the class E budget" && p.view()["current"].toString() == "lead");
    // None clears the slot.
    p.clear();
    CHECK(api::decode_plugin_file_set(e.last(api::kCommandPluginFileSet)->argument, m, why) && m.path.empty());
    // A reply this object did not send is not its own.
    CHECK(!p.onReply(9999, true, ""));

    // Another plug-in's panel, or none: no picker.
    open_plugin = "urn:sonora:native:tonematch";
    p.refresh();
    CHECK(!p.view()["visible"].toBool());
    open_insert = 0;
    p.refresh();
    CHECK(!p.view()["visible"].toBool());
    return 0;
}

int test_the_dialog_lists_repairs_and_keeps_a_refused_item() {
    Scratch s("qt-missing");
    write_all(s.in("lead.nam"), net("mixed"));
    write_all(s.in("found.wav"), wav(4800));
    write_all(s.in("other.wav"), wav(2400));
    {
        const ui_tone_match::SharedShelf seed(s.lib());
        CHECK(seed.import_paths({s.in("lead.nam")}, {}).imported == 1);
    }
    const model::Snapshot doc = document_with({
        {plugin_file(s.session(), "lead.nam", net("mixed"), false)},
        {plugin_file(s.session(), "room.wav", wav(4800), false)},
    });
    std::string folder;
    Engine e;
    MissingModelsController c({[&] { return folder; }, [&]() -> const model::Snapshot& { return doc; }});
    c.setLink(e.link());
    c.setRoot(s.lib());
    c.sessionOpened();
    CHECK(!c.open() && c.count() == 0);  // no folder yet: nothing to say
    folder = s.session();
    c.documentChanged();
    CHECK(c.open() && c.count() == 2);
    const QVariantMap first = c.items()[0].toMap(), second = c.items()[1].toMap();
    CHECK(first["file"].toString() == "lead.nam" && first["inLibrary"].toBool() &&
          first["libraryName"].toString() == "lead" && first["track"].toString() == "Guitar");
    CHECK(second["kind"].toString() == "ir" && !second["inLibrary"].toBool());
    // The check ran once: a later document change does not reset the list.
    const std::size_t asked = e.sent.size();
    c.documentChanged();
    CHECK(e.sent.size() == asked);

    // The library's copy, once the engine said what the insert's slots are.
    c.useLibrary(0);
    CHECK(e.last(api::kCommandPluginFileSet) == nullptr && c.items()[0].toMap()["busy"].toBool());
    for (const Engine::Sent& g : std::vector<Engine::Sent>(e.sent)) {
        const uint64_t insert = g.argument.find("11") != std::string::npos ? 11 : 10;
        if (g.command == api::kCommandPluginFileGet)
            CHECK(c.onReply(g.seq, true, insert == 10 ? Engine::info(10, "model", "nam", "")
                                                      : Engine::info(11, "ir", "wav", "")));
    }
    const Engine::Sent* set = e.last(api::kCommandPluginFileSet);
    CHECK(set != nullptr);
    api::PluginFileSet m;
    std::string why;
    CHECK(api::decode_plugin_file_set(set->argument, m, why) && m.insert == 10 && m.slot == "model");
    CHECK(sha256_hex(read_all(m.path)) == sha256_hex(net("mixed")));
    CHECK(c.onReply(set->seq, true, Engine::info(10, "model", "nam", m.path)));
    CHECK(c.count() == 1 && c.items()[0].toMap()["file"].toString() == "room.wav");

    // A file that is not the one: said beside the item, nothing sent.
    const std::size_t before = e.sent.size();
    c.locate(0, QUrl::fromLocalFile(QString::fromStdString(s.in("other.wav"))).toString(), false);
    CHECK(e.sent.size() == before && c.items()[0].toMap()["note"].toString().contains("not the file this session used"));
    // The right file, refused by the engine: the item stays with the reason.
    c.locate(0, QUrl::fromLocalFile(QString::fromStdString(s.in("found.wav"))).toString(), false);
    set = e.last(api::kCommandPluginFileSet);
    CHECK(api::decode_plugin_file_set(set->argument, m, why) && m.insert == 11 && m.slot == "ir" &&
          m.path == s.in("found.wav"));
    CHECK(c.onReply(set->seq, false, "stop the take first"));
    CHECK(c.count() == 1 && c.items()[0].toMap()["note"].toString() == "stop the take first");
    // Again, accepted: the list empties and the dialog closes.
    c.locate(0, QUrl::fromLocalFile(QString::fromStdString(s.in("found.wav"))).toString(), false);
    set = e.last(api::kCommandPluginFileSet);
    CHECK(c.onReply(set->seq, true, Engine::info(11, "ir", "wav", m.path)));
    CHECK(c.count() == 0 && !c.open());
    return 0;
}

int test_later_closes_the_dialog_and_keeps_the_list() {
    Scratch s("qt-later");
    const model::Snapshot doc = document_with({{plugin_file(s.session(), "lead.nam", net("mixed"), false)}});
    Engine e;
    MissingModelsController c({[&] { return s.session(); }, [&]() -> const model::Snapshot& { return doc; }});
    c.setLink(e.link());
    c.setRoot(s.lib());
    c.sessionOpened();
    CHECK(c.open());
    c.dismiss();
    CHECK(!c.open() && c.count() == 1);
    c.reopen();
    CHECK(c.open());
    return 0;
}

QObject* find_item(QQuickItem* root, const QString& name) {
    if (root->objectName() == name) return root;
    for (QQuickItem* child : root->childItems())
        if (QObject* found = find_item(child, name)) return found;
    return nullptr;
}

QObject* make(QQmlEngine& engine, const char* file, const char* prop, QObject* ctl) {
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/") + QLatin1String(file)));
    QVariantMap props;
    props.insert(QLatin1String(prop), QVariant::fromValue(ctl));
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    return o;
}

int test_both_qml_files_draw_what_the_controllers_hold() {
    Scratch s("qt-qml");
    write_all(s.in("crunch.nam"), net("tiny"));
    {
        const ui_tone_match::SharedShelf seed(s.lib());
        CHECK(seed.import_paths({s.in("crunch.nam")}, {}).imported == 1);
    }
    Engine e;
    ToneSlotPickerController p([](uint64_t& insert, std::string& plugin) {
        insert = 7;
        plugin = kAmp;
        return true;
    });
    p.setLink(e.link());
    p.setRoot(s.lib());
    CHECK(p.onReply(e.sent.back().seq, true, Engine::info(7, "model", "nam", "")));
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QObject* picker = make(engine, "InsertLibraryPicker.qml", "ctl", &p);
    CHECK(picker != nullptr);
    auto* item = qobject_cast<QQuickItem*>(picker);
    CHECK(item != nullptr);
    item->setWidth(320);
    QObject* title = find_item(item, "insertLibraryTitle");
    CHECK(title != nullptr && title->property("text").toString() == "AMP CAPTURE");
    QObject* current = find_item(item, "insertLibraryCurrent");
    CHECK(current != nullptr && current->property("text").toString() == "Loaded: Built-in");
    QObject* list = find_item(item, "insertLibraryList");
    CHECK(list != nullptr && list->property("count").toInt() == 1);
    CHECK(find_item(item, "insertLibrarySearch") != nullptr && find_item(item, "insertLibraryNone") != nullptr);
    delete picker;

    const model::Snapshot doc = document_with({{plugin_file(s.session(), "lead.nam", net("mixed"), false)}});
    MissingModelsController c({[&] { return s.session(); }, [&]() -> const model::Snapshot& { return doc; }});
    c.setLink(e.link());
    c.setRoot(s.lib());
    c.sessionOpened();
    QObject* dialog = make(engine, "MissingModelsDialog.qml", "model", &c);
    CHECK(dialog != nullptr);
    auto* ditem = qobject_cast<QQuickItem*>(dialog);
    CHECK(ditem != nullptr && ditem->isVisible());
    QObject* dtitle = find_item(ditem, "missingModelsTitle");
    CHECK(dtitle != nullptr && dtitle->property("text").toString() == "1 capture or response is missing");
    QObject* dlist = find_item(ditem, "missingModelsList");
    CHECK(dlist != nullptr && dlist->property("count").toInt() == 1);
    CHECK(find_item(ditem, "missingModelsLater") != nullptr);
    c.dismiss();
    CHECK(!ditem->isVisible());
    delete dialog;
    return 0;
}

// The engine reports the session's folder after the session opened: until then
// the interface still holds the folder of before.
int test_a_folder_that_arrives_late_clears_the_false_alarm() {
    Scratch s("tone_slots_late_folder");
    const model::Snapshot doc = document_with({
        {plugin_file(s.session(), "room.wav", wav(4800), true)},
    });
    std::string folder = s.lib();
    Engine e;
    MissingModelsController c({[&] { return folder; }, [&]() -> const model::Snapshot& { return doc; }});
    c.setLink(e.link());
    c.setRoot(s.lib());
    c.sessionOpened();
    CHECK(c.open() && c.count() == 1);
    folder = s.session();
    c.folderChanged();
    CHECK(!c.open() && c.count() == 0);
    // With nothing listed, another move raises nothing.
    folder = s.lib();
    c.folderChanged();
    CHECK(!c.open() && c.count() == 0);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    int fails = 0;
    fails += test_the_picker_lists_chooses_and_shows_what_the_engine_answered();
    fails += test_the_dialog_lists_repairs_and_keeps_a_refused_item();
    fails += test_later_closes_the_dialog_and_keeps_the_list();
    fails += test_both_qml_files_draw_what_the_controllers_hold();
    fails += test_a_folder_that_arrives_late_clears_the_false_alarm();
    if (fails == 0) std::printf("ui_tone_match_slots: ok\n");
    return fails == 0 ? 0 : 1;
}
