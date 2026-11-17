// SPDX-License-Identifier: GPL-3.0-or-later
//
// tempo.edit detect builds its own runner (ADR-0236): a missing analyzer or an
// unknown file refuses with the reason; a built runner applies the tempo and
// Undo Tempo reverts it. The factory is injected, so no process is started.
#include <cstdio>
#include <memory>
#include <string>

#include "edit_controller.h"
#include "sonora/analyze/beat_fakes.h"
#include "sonora/ui_beat/beat_command.h"
#include "timeline_document.h"

using namespace sonora::ui;
using namespace sonora::ui::model;
namespace analyze = sonora::analyze;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

class FakeRunner final : public BeatRunner {
public:
    explicit FakeRunner(analyze::BeatResult r) : result_(std::move(r)) {}
    bool run(Id, analyze::BeatResult& out, std::string&) override {
        out = result_;
        return true;
    }

private:
    analyze::BeatResult result_;
};

Snapshot session(const std::string& path) {
    Snapshot s = make_empty_session(1, 48000);
    auto pool = std::make_shared<SourcePool>();
    Source take;
    take.id = 100;
    take.path = path;
    take.length = 8 * 48000;
    pool->sources.push_back(take);
    s.sources = pool;
    auto edit = std::make_shared<EditState>(*s.edit);
    auto tr = std::make_shared<TrackEdit>(*edit->tracks[0]);
    auto p = std::make_shared<Playlist>(*tr->playlists[0]);
    Region r;
    r.id = 10;
    r.name = "Take";
    r.length = 8 * 48000;
    r.channels = {{100, 0}};
    p->regions.push_back(r);
    tr->playlists[0] = p;
    edit->tracks[0] = tr;
    s.edit = edit;
    s.next_id = 1000;
    return s;
}

}  // namespace

int main() {
    ModelDocument doc(session("Audio Files/Take 1.wav"));
    EditController c(doc);
    std::string why;
    const auto original = doc.snapshot().settings.tempo;
    CHECK(c.select_region(10));

    // Analyzer missing: refused with the reason, the map untouched.
    CHECK(!beat_command(
        c,
        RunnerFactory([](EditController& e, std::string& w) {
            return make_process_runner(e.snapshot(), "definitely/not/here/sonora-analyze", "", w);
        }),
        "detect", why));
    CHECK(why.find("sonora-analyze") != std::string::npos);
    CHECK(doc.snapshot().settings.tempo == original);

    // A factory that gives no runner refuses plainly.
    CHECK(!beat_command(c, RunnerFactory([](EditController&, std::string&) { return std::unique_ptr<BeatRunner>(); }),
                        "detect", why));
    CHECK(!why.empty());

    // The file is unknown (the source is not in the pool): the real runner
    // refuses at run time; use this very test binary as a stand-in "exe".
    {
        ModelDocument d2(session(""));
        EditController c2(d2);
        CHECK(c2.select_region(10));
        std::string w2;
        const bool ok = beat_command(
            c2,
            RunnerFactory([](EditController& e, std::string& w) {
                // Any existing file passes the exe check; the run refuses before spawning.
                return make_process_runner(e.snapshot(), __FILE__, "", w);
            }),
            "detect", w2);
        // __FILE__ may be relative to another cwd; either refusal is a refusal.
        CHECK(!ok && !w2.empty());
        if (w2.find("not known") == std::string::npos && w2.find("not found") == std::string::npos)
            CHECK(false);
    }

    // Success applies, Undo Tempo reverts.
    CHECK(beat_command(
        c,
        RunnerFactory([](EditController&, std::string&) {
            return std::unique_ptr<BeatRunner>(new FakeRunner(analyze::fake_beat_result(100.0, 0.9)));
        }),
        "detect", why));
    const auto& map = doc.snapshot().settings.tempo;
    CHECK(map.size() == 1 && map[0].bpm > 99.9f && map[0].bpm < 100.1f);
    CHECK(c.tempo_undo(why));
    CHECK(doc.snapshot().settings.tempo == original);

    if (failures == 0) std::puts("ui_beat runner factory: ok");
    return failures == 0 ? 0 : 1;
}
