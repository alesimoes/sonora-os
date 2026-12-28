// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Drum Trigger's faceplate (FaceplateDrumTrigger.qml) against the shell:
//   - every parameter is on the panel, none left to the generic list;
//   - the hit strip draws what the hit_* meters say and "Set from track" and
//     "Align" write ordinary parameters, only after eight hits;
//   - the kit row says what the engine answered, nothing before it, and a
//     refused kit keeps its reason on the panel;
//   - a key mode without a key bus warns.
#include <QGuiApplication>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "clarity_rig.h"
#include "drum_kit_panel.h"
#include "scenes/faceplate_catalog.h"
#include "sonora/api/plugin_files.h"
#include "sonora/drumkit/kit_file.h"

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

void click(ClarityRig& r, QQuickItem* item) {
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(item));
    r.settle();
}

double position(ClarityRig& r, const char* key) {
    return r.inserts.panelValues().value(k(key)).toMap().value(k("position")).toDouble();
}

QString text(ClarityRig& r, const char* name) { return named(r.root, k(name))->property("text").toString(); }
bool usable(ClarityRig& r, const char* name) { return named(r.root, k(name))->property("usable").toBool(); }

struct Frames {
    ClarityRig& r;
    uint32_t sequence = 0;
    uint32_t count = 0;

    void send(float level, int kind, float offset = 0.0f, float polarity = 0.0f) {
        api::PluginTelemetry t;
        t.insert = r.inserts.controller().slot(0, 0).insert;
        t.sequence = ++sequence;
        t.meter_mask = 0xFF;
        t.meters = {-12.0f, -60.0f, level, static_cast<float>(kind), static_cast<float>(count),
                    offset, polarity, -12.0f};
        r.inserts.onTelemetry(t);
        QCoreApplication::processEvents();
    }
    void hit(float level, int kind, float offset = 0.0f, float polarity = 0.0f) {
        ++count;
        send(level, kind, offset, polarity);
    }
};

// The engine's side of plugin.file.get / set, scripted.
struct Files {
    std::vector<std::pair<std::string, std::string>> sent;
    uint64_t seq = 1000;

    void attach(ClarityRig& r) {
        TrimFiles::Link link;
        link.available = [] { return true; };
        link.send = [this](const std::string& command, const std::string& argument) {
            sent.emplace_back(command, argument);
            return ++seq;
        };
        r.inserts.setTrimLink(std::move(link));
    }
    void answer(ClarityRig& r, const std::string& path) {
        api::InsertInfo info;
        info.insert = r.inserts.controller().slot(0, 0).insert;
        info.files = {{"kit", "Kit", {"askit"}, path}};
        r.inserts.onTrimReply(seq, true, api::encode_insert_info(info));
        QCoreApplication::processEvents();
    }
};

bool write_test_kit(const std::string& path) {
    drumkit::DrumKit kit;
    kit.name = "Test kit";
    drumkit::Sample s;
    s.anchor_frame = 10.0f;
    s.level_db = -6.0f;
    s.audio.assign(480, 0.25f);
    kit.samples = {s};
    std::string why;
    const bool ok = drumkit::write_kit(path, kit, why);
    if (!ok) std::fprintf(stderr, "write_kit: %s\n", why.c_str());
    return ok;
}

int panel_and_hits() {
    ClarityRig r(1, {facecat::drumtrigger()});
    CHECK(r.open("mix", 1600, 900));
    // A fixed clock: a frame never goes stale under a slow build.
    r.inserts.setClock([] { return uint64_t{1000}; });
    r.show_panel(0);
    CHECK(r.inserts.panelFaceplate() == k("drumtrigger"));
    CHECK(named(r.root, k("faceplate_drumtrigger")) != nullptr);
    CHECK(named(r.root, k("param_mix")) == nullptr && named(r.root, k("param_threshold")) == nullptr);

    Frames f{r};
    f.send(-60.0f, 0);
    CHECK(named(r.root, k("drumStripEmpty"))->isVisible());
    // Before eight hits neither button does anything.
    for (int i = 0; i < 7; ++i) f.hit(-8.0f, 1);
    CHECK(!usable(r, "drumSetFromTrack") && !usable(r, "drumAlign"));
    CHECK(!named(r.root, k("drumStripEmpty"))->isVisible());
    const double before = position(r, "threshold");
    click(r, named(r.root, k("drumSetFromTrack")));
    CHECK(position(r, "threshold") == before);
    f.hit(-8.0f, 1, 1.0f, 1.0f);
    for (int i = 0; i < 4; ++i) f.hit(-32.0f, 2, 1.0f, 1.0f);
    f.hit(-20.0f, 3, 1.0f, 1.0f);
    CHECK(text(r, "drumStripCount") == k("13 hits, 5 ignored"));

    // Set from track: ghosts first, the parameters on the second click.
    click(r, named(r.root, k("drumSetFromTrack")));
    CHECK(named(r.root, k("drumGhostThreshold"))->isVisible() && position(r, "threshold") == before);
    click(r, named(r.root, k("drumSetFromTrack")));
    CHECK(std::fabs(position(r, "threshold") - 40.0 / 60.0) < 0.01);  // halfway: -20 dB
    CHECK(std::fabs(position(r, "ref_level") - 32.0 / 40.0) < 0.01);  // -8 dB
    CHECK(!named(r.root, k("drumGhostThreshold"))->isVisible());

    CHECK(usable(r, "drumAlign"));
    click(r, named(r.root, k("drumAlign")));
    CHECK(std::fabs(position(r, "offset") - 0.6) < 0.01);
    CHECK(r.inserts.panelValues().value(k("polarity")).toMap().value(k("step")).toInt() == 1);

    // A key mode with no key bus is a warning, not silence.
    click(r, named(r.root, k("faceSegment_key_mode_1")));
    CHECK(text(r, "drumKeyStatus") == k("Choose a key bus on the insert."));
    // No Kit Maker in this shell: the button does not pretend.
    CHECK(!usable(r, "drumKitMake"));

    CHECK(!r.inserts.panelSlotInfo().value(k("bypass")).toBool());
    click(r, named(named(r.root, k("faceplate_drumtrigger")), k("facePower")));
    CHECK(r.inserts.panelSlotInfo().value(k("bypass")).toBool());
    return 0;
}

int kit_row() {
    ClarityRig r(1, {facecat::drumtrigger()});
    CHECK(r.open("mix", 1600, 900));
    Files files;
    files.attach(r);
    QTemporaryDir dir;
    const std::string path = dir.filePath(k("test.askit")).toStdString();
    CHECK(write_test_kit(path));
    auto* panel = static_cast<DrumKitPanel*>(r.inserts.drumKit());
    panel->setFolders({dir.path().toStdString(), std::string()});

    r.show_panel(0);
    CHECK(!files.sent.empty() && files.sent.back().first == api::kCommandPluginFileGet);
    CHECK(!named(r.root, k("drumKitMenuArea"))->property("enabled").toBool());
    files.answer(r, "");
    CHECK(named(r.root, k("drumKitMenuArea"))->property("enabled").toBool());
    CHECK(text(r, "drumKitName") == k("No kit loaded: the track passes unchanged."));

    // A kit kept on this computer, picked by name.
    click(r, named(r.root, k("drumKitMenuArea")));
    r.polish();
    CHECK(named(r.root, k("drumKitEntry_0")) != nullptr && named(r.root, k("drumKitOtherFile")) != nullptr);
    click(r, named(r.root, k("drumKitEntry_0")));
    CHECK(files.sent.back().first == api::kCommandPluginFileSet);
    files.answer(r, path);
    CHECK(text(r, "drumKitName") == k("Test kit"));
    CHECK(text(r, "drumKitTakes").startsWith(k("1 layer, 1 take")));
    // It has a kick only.
    click(r, named(r.root, k("faceSegment_drum_1")));
    CHECK(text(r, "drumKitName") == k("This kit has no snare: the track passes unchanged."));

    // The list is the piece's: a snare track is not offered a kick.
    click(r, named(r.root, k("drumKitMenuArea")));
    r.polish();
    CHECK(named(r.root, k("drumKitEntry_0")) == nullptr && named(r.root, k("drumKitOtherFile")) != nullptr);
    click(r, named(r.root, k("drumKitMenuArea")));
    CHECK(panel->kits(0).size() == 1 && panel->kits(1).isEmpty() && panel->kits().size() == 1);

    click(r, named(r.root, k("faceSegment_drum_4")));
    CHECK(text(r, "drumKitName") == k("This kit has no floor tom: the track passes unchanged."));

    // Refused by the engine: its words stay on the row.
    panel->choose(k("/nowhere/bad.askit"));
    r.inserts.onTrimReply(files.seq, false, "The kit is not a drum kit.");
    QCoreApplication::processEvents();
    CHECK(text(r, "drumKitName") == k("The kit is not a drum kit."));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (panel_and_hits() != 0) return 1;
    return kit_row();
}
