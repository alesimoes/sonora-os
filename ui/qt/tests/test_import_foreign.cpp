// SPDX-License-Identifier: GPL-3.0-or-later
//
// File > Import > Session...: the panel's model with a fake converter (the
// default name, a reader that is not built named with its library and the
// option that enables it, held refusals, the report, an open the engine
// refuses), then wired as main() wires it on FakeEngine with the real
// interchange library and the AAF fixture. Exit 77 is ctest's SKIP: a missing
// fixture shows as skipped, never as a pass.
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>

#include "control_adapter.h"
#include "foreign_import_model.h"
#include "key_router.h"
#include "peak_source.h"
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

bool touch(const QString& path) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write("x") == 1;
}

interchange::FormatSupport fmt(const char* ext, const char* label, bool available = true,
                               const char* missing = "", const char* how = "") {
    interchange::FormatSupport f;
    f.extension = ext;
    f.label = label;
    f.available = available;
    f.missing = missing;
    f.how_to_enable = how;
    return f;
}

struct FakeConverter : ForeignConverter {
    std::vector<interchange::FormatSupport> formats = {
        fmt(".ptx", "Pro Tools session", false, "libptformat",
            "configure with -DSONORA_WITH_LIBPTFORMAT=ON"),
        fmt(".aaf", "AAF composition"), fmt(".omf", "OMF composition"), fmt(".mid", "Standard MIDI File")};
    bool ok = true;
    bool throws = false;
    bool silent = false;
    int calls = 0;
    std::string seen_in, seen_dest;
    std::vector<interchange::FormatSupport> support() override { return formats; }
    std::vector<std::string> missing;
    bool scan_missing(const std::string&, std::vector<std::string>& out, std::string&) override {
        out = missing;
        return true;
    }
    bool convert(const std::string& in, const std::string& dest, interchange::ForeignImportResult& out,
                 const interchange::ForeignProgress& progress) override {
        ++calls;
        if (throws) throw std::runtime_error("disk vanished");
        seen_in = in;
        seen_dest = dest;
        progress("Copying audio", 1, 2);
        if (!ok) {
            if (!silent) out.error = "essence file not found: Audio Files/Kick.wav";
            return false;
        }
        out.session_file = dest;
        out.summary = {3, 12, 4, 2};
        out.report.dropped.push_back("plug-in inserts on track Kick (no equivalent)");
        out.report.approximated.push_back("fade shape on clip Snare 2 (power became linear)");
        return true;
    }
};

struct Rig {
    QTemporaryDir dir;
    FakeConverter converter;
    bool recording = false;
    bool open_ok = true;
    bool native = false;
    QString remembered;
    bool last_discard = false;
    QString opened;
    ForeignImportModel model;

    Rig()
        : model(converter, [this] {
              ForeignImportModel::Hooks h;
              h.sessions_dir = [this] { return dir.path(); };
              h.recording = [this] { return recording; };
              h.remembered_folder = [this] { return remembered; };
              h.remember_folder = [this](const QString& d) { remembered = d; };
              h.native_dialog = [this] { return native; };
              h.open_session = [this](const QString& file, bool discard, std::string& why) {
                  last_discard = discard;
                  if (!open_ok && !discard) {
                      why = "this session has unsaved edits; save it first, or open with \"Discard edits\"";
                      return false;
                  }
                  opened = file;
                  return true;
              };
              return h;
          }()) {}
};

int the_name_defaults_to_the_source_under_the_sessions_folder() {
    Rig r;
    CHECK(touch(r.dir.filePath(QStringLiteral("from usb/Album mix.aaf"))));
    r.model.show();
    r.model.open(r.dir.filePath(QStringLiteral("from usb")));
    CHECK(r.model.entries().size() == 1);
    r.model.choose(r.dir.filePath(QStringLiteral("from usb/Album mix.aaf")));
    CHECK(r.model.name() == QStringLiteral("Album mix"));
    CHECK(r.model.destination() == r.dir.filePath(QStringLiteral("Album mix/Album mix.sonora")));
    CHECK(r.model.canImport());
    // A name already taken defaults to the next free one; typing the taken one is refused.
    CHECK(QDir().mkpath(r.dir.filePath(QStringLiteral("Album mix"))));
    r.model.show();
    r.model.choose(r.dir.filePath(QStringLiteral("from usb/Album mix.aaf")));
    CHECK(r.model.name() == QStringLiteral("Album mix 2") && r.model.canImport());
    r.model.setName(QStringLiteral("Album mix"));
    CHECK(!r.model.nameProblem().isEmpty() && !r.model.canImport());
    r.model.setName(QStringLiteral("a/b"));
    CHECK(!r.model.nameProblem().isEmpty() && !r.model.canImport());
    // Only the formats this panel is for are listed.
    CHECK(touch(r.dir.filePath(QStringLiteral("from usb/notes.txt"))));
    r.model.open(r.dir.filePath(QStringLiteral("from usb")));
    CHECK(r.model.entries().size() == 1);
    return 0;
}

int a_reader_that_is_not_built_is_named_with_how_to_enable_it() {
    Rig r;
    CHECK(touch(r.dir.filePath(QStringLiteral("in/Song.ptx"))));
    r.model.show();
    bool listed = false;
    for (const QVariant& v : r.model.formats()) {
        const QVariantMap m = v.toMap();
        if (m.value("extension").toString() != QStringLiteral(".ptx")) continue;
        listed = !m.value("available").toBool() && m.value("note").toString().contains(QStringLiteral("libptformat")) &&
                 m.value("note").toString().contains(QStringLiteral("-DSONORA_WITH_LIBPTFORMAT=ON"));
    }
    CHECK(listed);
    r.model.open(r.dir.filePath(QStringLiteral("in")));
    const QVariantMap row = r.model.entries().value(0).toMap();
    CHECK(!row.value("usable").toBool() && row.value("detail").toString().contains(QStringLiteral("libptformat")));
    // Choosing it is not silent: the refusal is held, and Import will not run.
    r.model.choose(r.dir.filePath(QStringLiteral("in/Song.ptx")));
    CHECK(r.model.refusal().contains(QStringLiteral("libptformat")));
    CHECK(!r.model.canImport());
    CHECK(!r.model.startImport() && r.converter.calls == 0);
    CHECK(r.model.refusal().contains(QStringLiteral("libptformat")));
    return 0;
}

int a_conversion_reports_what_came_across_and_opens_the_session() {
    Rig r;
    CHECK(touch(r.dir.filePath(QStringLiteral("in/Take.aaf"))));
    r.model.show();
    r.model.choose(r.dir.filePath(QStringLiteral("in/Take.aaf")));
    CHECK(r.model.startImport());
    CHECK(r.model.busy());
    CHECK(!r.model.startImport());  // one at a time
    CHECK(r.model.finishNow());
    CHECK(!r.model.busy() && r.model.done() && r.model.opened());
    CHECK(r.converter.seen_in == r.dir.filePath(QStringLiteral("in/Take.aaf")).toStdString());
    CHECK(r.converter.seen_dest == r.dir.filePath(QStringLiteral("Take/Take.sonora")).toStdString());
    CHECK(r.opened == r.dir.filePath(QStringLiteral("Take/Take.sonora")));
    CHECK(r.model.summary().contains(QStringLiteral("3 tracks")) &&
          r.model.summary().contains(QStringLiteral("12 clips")) &&
          r.model.summary().contains(QStringLiteral("4 with fades")) &&
          r.model.summary().contains(QStringLiteral("2 with gain")));
    // Done: the new session's own name is not reported as a collision, and the
    // same choice is not imported twice.
    CHECK(r.model.nameProblem().isEmpty() && !r.model.canImport());
    CHECK(r.model.report().size() == 2);
    CHECK(r.model.report().value(0).startsWith(QStringLiteral("Dropped: plug-in inserts")));
    CHECK(r.model.report().value(1).startsWith(QStringLiteral("Approximated: ")));
    CHECK(r.model.refusal().isEmpty());
    // The next time the panel opens, the last import is not on it.
    r.model.show();
    CHECK(!r.model.done() && r.model.report().isEmpty() && r.model.source().isEmpty() &&
          r.model.name().isEmpty());
    return 0;
}

int missing_audio_pauses_the_import_until_skip_or_stop() {
    Rig r;
    r.converter.missing = {"guia.wav"};
    CHECK(touch(r.dir.filePath(QStringLiteral("in/Take.aaf"))));
    r.model.show();
    r.model.choose(r.dir.filePath(QStringLiteral("in/Take.aaf")));
    CHECK(r.model.startImport() && r.model.finishNow());
    // Paused: nothing converted, the files are listed, no refusal.
    CHECK(r.model.awaitingDecision() && r.converter.calls == 0 && !r.model.done());
    CHECK(r.model.missingMedia() == QStringList{QStringLiteral("guia.wav")});
    CHECK(r.model.refusal().isEmpty() && !r.model.busy());
    // Stop cancels: nothing converted, the panel is ready again.
    r.model.stopImport();
    CHECK(!r.model.awaitingDecision() && r.converter.calls == 0 && r.model.missingMedia().isEmpty());
    // Skip imports the rest without asking again.
    CHECK(r.model.startImport() && r.model.finishNow());
    CHECK(r.model.awaitingDecision());
    CHECK(r.model.skipMissing() && r.model.finishNow());
    CHECK(!r.model.awaitingDecision());
    CHECK(r.converter.calls == 1);
    CHECK(r.model.done());
    CHECK(r.model.opened());
    CHECK(!r.model.skipMissing());  // nothing is waiting
    return 0;
}

int a_failed_conversion_is_held_and_opens_nothing() {
    Rig r;
    r.converter.ok = false;
    CHECK(touch(r.dir.filePath(QStringLiteral("in/Take.aaf"))));
    r.model.show();
    r.model.choose(r.dir.filePath(QStringLiteral("in/Take.aaf")));
    CHECK(r.model.startImport() && r.model.finishNow());
    CHECK(!r.model.done() && !r.model.opened() && r.opened.isEmpty());
    CHECK(r.model.refusal().contains(QStringLiteral("essence file not found")));
    r.model.dismissRefusal();
    CHECK(r.model.refusal().isEmpty());
    return 0;
}

int an_open_the_engine_refuses_keeps_the_report_and_can_be_retried() {
    Rig r;
    r.open_ok = false;
    CHECK(touch(r.dir.filePath(QStringLiteral("in/Take.mid"))));
    r.model.show();
    r.model.choose(r.dir.filePath(QStringLiteral("in/Take.mid")));
    CHECK(r.model.startImport() && r.model.finishNow());
    CHECK(r.model.done() && !r.model.opened());
    CHECK(r.model.refusal().contains(QStringLiteral("not opened")) &&
          r.model.refusal().contains(QStringLiteral("unsaved edits")));
    CHECK(!r.model.report().isEmpty());
    CHECK(r.opened.isEmpty());
    r.model.setDiscard(true);
    CHECK(r.model.openImported());
    CHECK(r.last_discard && r.model.opened() && r.opened == r.dir.filePath(QStringLiteral("Take/Take.sonora")));
    CHECK(r.model.refusal().isEmpty());
    return 0;
}

int recording_and_a_missing_choice_are_refused() {
    Rig r;
    r.model.show();
    CHECK(!r.model.startImport());
    CHECK(r.model.refusal().contains(QStringLiteral("Choose")));
    CHECK(touch(r.dir.filePath(QStringLiteral("in/Take.omf"))));
    r.model.choose(r.dir.filePath(QStringLiteral("in/Take.omf")));
    r.recording = true;
    CHECK(!r.model.startImport() && r.converter.calls == 0);
    CHECK(r.model.refusal().contains(QStringLiteral("recording")));
    return 0;
}

// --- wired as main() wires it, with the real interchange library -------------

struct EngineRig {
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
    QTemporaryDir dir;

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = 4;
        return c;
    }
    EngineRig() {
        session.setSessionsDir(dir.path());
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        session.installCommands(router.local());
        router.prepare({});
    }
    bool connect() {
        std::string error;
        if (!engine.connect(error)) return false;
        for (int i = 0; i < 8; ++i) shell.tick();
        return doc.synced();
    }
};

int the_system_dialog_starts_where_the_last_file_came_from_and_filters_by_format() {
    Rig r;
    // Nothing remembered and no ~/Sessions to speak of: a folder that exists.
    CHECK(QFileInfo(r.model.startFolder()).isDir());
    CHECK(touch(r.dir.filePath(QStringLiteral("usb/Mix.aaf"))));
    r.native = true;
    r.model.show();
    CHECK(r.model.nativeDialog());
    const QStringList f = r.model.nameFilters();
    CHECK(f.size() == 5);
    CHECK(f[0] == QStringLiteral("Sessions (*.ptx *.aaf *.omf *.mid)"));
    CHECK(f[1] == QStringLiteral("Pro Tools sessions (*.ptx)"));
    CHECK(f[4] == QStringLiteral("Standard MIDI Files (*.mid)"));
    // The dialog answers with a URL; the folder is kept and starts the next one.
    r.model.chooseUrl(QUrl::fromLocalFile(r.dir.filePath(QStringLiteral("usb/Mix.aaf"))));
    CHECK(r.model.source() == r.dir.filePath(QStringLiteral("usb/Mix.aaf")));
    CHECK(r.model.sourceFormat() == QStringLiteral("AAF composition"));
    CHECK(r.remembered == r.dir.filePath(QStringLiteral("usb")));
    r.model.show();
    CHECK(r.model.startFolder() == r.dir.filePath(QStringLiteral("usb")));
    // A remembered folder that is gone is not offered.
    r.remembered = r.dir.filePath(QStringLiteral("gone"));
    CHECK(r.model.startFolder() != r.remembered);
    // Without a portal (the kiosk) the panel keeps its own browser.
    r.native = false;
    r.model.show();
    CHECK(!r.model.nativeDialog());
    // Change... returns to picking.
    r.model.choose(r.dir.filePath(QStringLiteral("usb/Mix.aaf")));
    r.model.clearSource();
    CHECK(r.model.source().isEmpty() && r.model.sourceFormat().isEmpty() && !r.model.canImport());
    return 0;
}

int a_converter_that_throws_is_a_held_readable_refusal() {
    Rig r;
    r.converter.throws = true;
    CHECK(touch(r.dir.filePath(QStringLiteral("in/Take.aaf"))));
    r.model.show();
    r.model.choose(r.dir.filePath(QStringLiteral("in/Take.aaf")));
    CHECK(r.model.startImport() && r.model.finishNow());
    CHECK(!r.model.done() && !r.model.opened());
    CHECK(r.model.refusal().contains(QStringLiteral("disk vanished")));
    CHECK(r.model.refusal().contains(QStringLiteral("Take.aaf")));
    // A converter that fails with no reason still says so.
    r.converter.throws = false;
    r.converter.ok = false;
    r.converter.silent = true;
    r.model.dismissRefusal();
    CHECK(r.model.startImport() && r.model.finishNow());
    CHECK(r.model.refusal().contains(QStringLiteral("no reason")));
    return 0;
}

int the_aaf_fixture_becomes_the_open_session() {
    namespace fs = std::filesystem;
    const fs::path fixture = fs::path(SONORA_AAF_FIXTURE_DIR) / "PT_WAV_External.aaf";
    if (!fs::exists(fixture)) return 77;
    EngineRig r;
    CHECK(r.connect());
    auto* m = static_cast<ForeignImportModel*>(r.session.foreignImporter());
    m->show();
    const interchange::FormatSupport* aaf = nullptr;
    const auto all = interchange::foreign_format_support();
    aaf = interchange::foreign_format_for(all, fixture.string());
    m->choose(QString::fromStdString(fixture.string()));
    CHECK(m->name() == QStringLiteral("PT_WAV_External"));
    if (!aaf->available) {
        // Built without LibAAF: said at once and held, and nothing is written.
        CHECK(m->refusal().contains(QStringLiteral("LibAAF")) &&
              m->refusal().contains(QStringLiteral("SONORA_WITH_LIBAAF")));
        CHECK(!m->startImport());
        CHECK(!QFileInfo::exists(r.dir.filePath(QStringLiteral("PT_WAV_External"))));
        return 0;
    }
    CHECK(m->startImport() && m->finishNow());
    const QString file = r.dir.filePath(QStringLiteral("PT_WAV_External/PT_WAV_External.sonora"));
    CHECK(QFileInfo(file).isFile());
    CHECK(m->done());
    CHECK(m->summary().contains(QStringLiteral("1 track")));
    // The media came along, so the session plays on its own.
    CHECK(QFileInfo(r.dir.filePath(QStringLiteral("PT_WAV_External/Audio Files"))).isDir());
    if (!m->opened()) {
        std::fprintf(stderr, "not opened: %s\n", m->refusal().toStdString().c_str());
        return 1;
    }
    for (int i = 0; i < 8; ++i) r.shell.tick();
    CHECK(r.session.sessionFile() == file);
    CHECK(r.doc.snapshot().settings.name == "PT_WAV_External");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QStandardPaths::setTestModeEnabled(true);  // the remembered folder stays out of ~/.config
    QGuiApplication app(argc, argv);
    if (the_name_defaults_to_the_source_under_the_sessions_folder() != 0) return 1;
    if (a_reader_that_is_not_built_is_named_with_how_to_enable_it() != 0) return 1;
    if (a_conversion_reports_what_came_across_and_opens_the_session() != 0) return 1;
    if (a_failed_conversion_is_held_and_opens_nothing() != 0) return 1;
    if (missing_audio_pauses_the_import_until_skip_or_stop() != 0) return 1;
    if (an_open_the_engine_refuses_keeps_the_report_and_can_be_retried() != 0) return 1;
    if (recording_and_a_missing_choice_are_refused() != 0) return 1;
    if (the_system_dialog_starts_where_the_last_file_came_from_and_filters_by_format() != 0) return 1;
    if (a_converter_that_throws_is_a_held_readable_refusal() != 0) return 1;
    const int wired = the_aaf_fixture_becomes_the_open_session();
    if (wired == 1) return 1;
    std::printf("import foreign: ok%s\n", wired == 77 ? " (AAF fixture missing)" : "");
    return wired == 77 ? 77 : 0;
}
