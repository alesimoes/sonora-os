// SPDX-License-Identifier: GPL-3.0-or-later
//
// Paste across sessions as the app wires it (ADR-0142): a SessionModel built
// the ordinary way, with real folders on disk. The clipboard's audio is
// copied into the session it is pasted in; a gone origin refuses, held, and
// sends nothing. The controller-level cases live in test_clipboard.cpp.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "edit_controller.h"
#include "peak_source.h"
#include "session_model.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;
namespace fs = std::filesystem;

#define CHECK(cond)                                                                   \
    do {                                                                              \
        if (!(cond)) {                                                                \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            return 1;                                                                 \
        }                                                                             \
    } while (0)

namespace {

constexpr uint32_t kRate = 48000;
constexpr Frames kBar = 96000;

Snapshot session_with_take() {
    Snapshot s = make_empty_session(2, kRate);
    auto pool = std::make_shared<SourcePool>();
    Source take;
    take.id = 100;
    take.path = "Audio Files/Take 1.wav";
    take.length = 40 * kBar;
    pool->sources.push_back(take);
    s.sources = pool;
    s.next_id = 1000;
    auto edit = std::make_shared<EditState>(*s.edit);
    auto t = std::make_shared<TrackEdit>(*edit->tracks[0]);
    auto p = std::make_shared<Playlist>(*t->playlists[0]);
    Region r;
    r.id = 10;
    r.name = "A";
    r.position = kBar;
    r.length = 2 * kBar;
    r.source_offset = kBar;
    r.channels = {{100, 0}};
    p->regions = {r};
    t->playlists[0] = p;
    edit->tracks[0] = t;
    s.edit = edit;
    return s;
}

int test_paste_wired_in_session_model() {
    const fs::path root = fs::temp_directory_path() / "sonora_paste_wiring";
    fs::remove_all(root);
    const fs::path from = root / "Song A", to = root / "Song B";
    fs::create_directories(from / "Audio Files");
    fs::create_directories(to / "Audio Files");
    {
        std::ofstream f(from / "Audio Files" / "Take 1.wav", std::ios::binary);
        f << "not really audio, only bytes to copy";
    }

    ModelDocument doc(session_with_take());
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(doc, peaks, true);
    session.setEngineFolder(QString::fromStdString(from.string()));
    EditController& c = session.controller();
    c.set_viewport(4000, 400);
    c.scroll_to_frame(0);
    std::string why;
    CHECK(c.select_region(10) && c.copy(why));

    // Open another session in the window: the clipboard stays.
    Snapshot other = make_empty_session(2, kRate);
    other.next_id = 500;
    CHECK(doc.reset(other, why));
    c.document_replaced();
    session.setEngineFolder(QString::fromStdString(to.string()));
    c.select_track(1);
    c.set_insertion(0);

    CHECK(c.paste(why));
    CHECK(fs::exists(to / "Audio Files" / "Take 1.wav"));
    CHECK(doc.snapshot().sources->sources.size() == 1);
    CHECK(doc.snapshot().sources->sources[0].id == 500);
    CHECK(doc.undo_label() == "Paste");
    CHECK(c.undo(why));
    CHECK(fs::exists(to / "Audio Files" / "Take 1.wav"));   // the audio stays

    // The origin folder is gone: refused, nothing sent, nothing copied.
    fs::remove_all(from);
    fs::remove(to / "Audio Files" / "Take 1.wav");
    Snapshot third = make_empty_session(2, kRate);
    third.next_id = 700;
    CHECK(doc.reset(third, why));
    c.document_replaced();
    c.select_track(1);
    c.set_insertion(0);
    CHECK(!c.paste(why));
    CHECK(!why.empty());
    CHECK(!fs::exists(to / "Audio Files" / "Take 1.wav"));
    CHECK(doc.snapshot().sources->sources.empty());

    fs::remove_all(root);
    return 0;
}

}  // namespace

int main() {
    if (test_paste_wired_in_session_model()) return 1;
    std::printf("ui paste wiring: ok\n");
    return 0;
}
