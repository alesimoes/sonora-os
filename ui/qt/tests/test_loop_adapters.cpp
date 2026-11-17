// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real adapters behind the loop browser (ADR-0163, ADR-0260): the folder
// scan, the engine audition on a fake link, and Insert through the importer
// on the replica -- the region, its undo, and every refusal.
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "key_router.h"
#include "loop_audition.h"
#include "loop_inserter.h"
#include "loop_sources.h"
#include "peak_source.h"
#include "replica_document.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "sonora/api/loop_preview.h"
#include "sonora/wav_writer.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

QString make_wav(const QString& path, uint32_t rate, int64_t frames, uint16_t channels) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    WavWriter w;
    if (!w.open(path.toStdString(), rate, channels, WavWriter::Format::Int24, 0)) return QString();
    std::vector<float> buf(static_cast<std::size_t>(frames) * channels);
    for (int64_t i = 0; i < frames; ++i) {
        for (uint16_t c = 0; c < channels; ++c) {
            buf[static_cast<std::size_t>(i) * channels + c] =
                static_cast<float>(0.4 * std::sin(6.2831853 * 440.0 * (c + 1) * i / rate));
        }
    }
    if (!w.write(buf.data(), static_cast<std::size_t>(frames)) || !w.close()) return QString();
    return path;
}

loops::LoopEntry entry(const std::string& path, double bpm) {
    loops::LoopEntry e;
    e.id = path;
    e.name = "Dusty Kit";
    e.path = path;
    e.bpm = bpm;
    return e;
}

// ---- the folder source ----------------------------------------------------

int scan_lists_the_folder() {
    QTemporaryDir dir;
    CHECK(!make_wav(dir.path() + "/Drums/Dusty Kit 92.wav", 44100, 4410, 2).isEmpty());
    CHECK(!make_wav(dir.path() + "/Drums/Tight Pocket 120.wav", 44100, 4410, 2).isEmpty());
    CHECK(!make_wav(dir.path() + "/Bass/Round Sub 120.wav", 44100, 4410, 1).isEmpty());
    QFile note(dir.path() + "/readme.txt");
    CHECK(note.open(QIODevice::WriteOnly));
    note.write("not audio");
    note.close();

    DiskLoopFileSystem fs;
    const std::string root = dir.path().toStdString();
    FolderLoopSource source;
    const LoopScan scan = FolderLoopSource::scan({{root, true}}, fs);
    CHECK(scan.problems.empty());
    source.set(scan.entries);
    CHECK(source.count() == 3);
    for (std::size_t i = 0; i < source.count(); ++i) {
        // The engine and the importer open files: every path is absolute and real.
        CHECK(source.at(i)->path.front() == '/' && QFileInfo(QString::fromStdString(source.at(i)->path)).isFile());
    }
    loops::LoopQuery q;
    q.text = "pocket";
    CHECK(source.search(q).size() == 1);
    q = {};
    q.category = "Bass";
    CHECK(source.search(q).size() == 1);

    // A named folder that is missing is said; a default one that is missing is not.
    const LoopScan missing =
        FolderLoopSource::scan({{"/no/such/folder", true}, {"/no/such/default", false}, {root, false}}, fs);
    CHECK(missing.problems.size() == 1 && missing.problems[0].find("/no/such/folder") != std::string::npos);
    CHECK(missing.entries.size() == 3);
    // The same folder named twice lists each loop once.
    CHECK(FolderLoopSource::scan({{root, true}, {root, false}}, fs).entries.size() == 3);

    const auto roots = FolderLoopSource::roots_for("/srv/loops", "/s/session", "/home/u");
    CHECK(roots.size() == 3 && roots[0].named && roots[0].path == "/srv/loops" && !roots[1].named &&
          roots[1].path == "/s/session/loops" && roots[2].path == "/home/u/Loops");
    CHECK(FolderLoopSource::roots_for("", "", "").empty());
    return 0;
}

// ---- the audition ----------------------------------------------------------

struct Link {
    bool available = true;
    std::vector<std::pair<std::string, std::string>> sent;
    std::vector<std::string> held;
    std::uint64_t seq = 0;
    EngineLoopAudition audition{make()};
    EngineLoopAudition::Link make() {
        EngineLoopAudition::Link l;
        l.available = [this] { return available; };
        l.send = [this](const std::string& c, const std::string& a) {
            sent.emplace_back(c, a);
            return ++seq;
        };
        l.held = [this](const std::string& w) { held.push_back(w); };
        return l;
    }
};

int audition_sends_the_ratio_and_follows_the_engine() {
    Link l;
    const loops::LoopEntry kit = entry("/l/kit.wav", 100.0);
    CHECK(l.audition.start(kit, 120.0) && l.audition.playing());
    CHECK(l.sent.size() == 1 && l.sent[0].first == api::kCommandStartLoopPreview);
    api::LoopPreviewRequest got;
    std::string why;
    CHECK(api::parse_loop_preview_argument(l.sent[0].second, got, why));
    CHECK(got.path == "/l/kit.wav" && got.ratio_micro == 1200000 && got.gain_milli == api::kLoopPreviewUnityGain);
    // The OK carries no text: the panel says the pitch follows the tempo.
    l.audition.onReply(l.seq, true, "");
    CHECK(l.held.size() == 1 && l.held[0].find("pitch follows the tempo") != std::string::npos);
    CHECK(l.audition.playing());

    // At the loop's own tempo (inside half a percent) there is nothing to say.
    Link same;
    CHECK(same.audition.start(entry("/l/kit.wav", 120.3), 120.0));
    same.audition.onReply(same.seq, true, "");
    CHECK(same.held.empty());
    // No tempo on either side: unity, nothing said.
    Link none;
    CHECK(none.audition.start(entry("/l/kit.wav", 0.0), 120.0));
    CHECK(api::parse_loop_preview_argument(none.sent[0].second, got, why) && got.ratio_micro == 1000000);

    // The engine refuses (a 61 s loop): its words are held and it is not playing.
    Link refused;
    CHECK(refused.audition.start(kit, 120.0));
    refused.audition.onReply(refused.seq, false, api::loop_preview_too_long_refusal(61));
    CHECK(!refused.audition.playing() && refused.held.size() == 1 &&
          refused.held[0] == api::loop_preview_too_long_refusal(61));
    // A reply for a start that was since replaced or stopped is not this one's.
    Link stale;
    CHECK(stale.audition.start(kit, 120.0));
    stale.audition.stop();
    stale.audition.onReply(1, false, "late");
    CHECK(stale.held.empty() && stale.sent.back().first == api::kCommandStopLoopPreview);

    // It ends by itself: not playing. A take starting says why.
    Link ended;
    CHECK(ended.audition.start(kit, 100.0));
    ended.audition.onReply(ended.seq, true, "");
    ended.audition.onEnded(static_cast<std::uint32_t>(api::LoopPreviewEnd::Finished), "/l/kit.wav");
    CHECK(!ended.audition.playing() && ended.held.empty());
    CHECK(ended.audition.start(kit, 100.0));
    ended.audition.onEnded(static_cast<std::uint32_t>(api::LoopPreviewEnd::Recording), "/l/kit.wav");
    CHECK(!ended.audition.playing() && ended.held.size() == 1);
    // A late Stopped from the previous play does not end the new one; nor does another file's end.
    CHECK(ended.audition.start(kit, 100.0));
    ended.audition.onEnded(static_cast<std::uint32_t>(api::LoopPreviewEnd::Stopped), "/l/kit.wav");
    ended.audition.onEnded(static_cast<std::uint32_t>(api::LoopPreviewEnd::Finished), "/l/other.wav");
    CHECK(ended.audition.playing());
    return 0;
}

int audition_refuses_before_sending() {
    Link l;
    l.available = false;
    CHECK(!l.audition.start(entry("/l/kit.wav", 100.0), 120.0) && !l.audition.playing());
    CHECK(l.audition.refusal().find("cannot preview") != std::string::npos && l.sent.empty());
    l.available = true;
    CHECK(!l.audition.start(entry("kit.wav", 100.0), 120.0) && l.sent.empty());  // relative
    CHECK(!l.audition.refusal().empty());
    // 480 bpm against 100 is past what a preview can stretch: refused, not sent.
    CHECK(!l.audition.start(entry("/l/kit.wav", 100.0), 480.0) && l.sent.empty());
    CHECK(l.audition.refusal().find("too far") != std::string::npos);
    CHECK(l.audition.start(entry("/l/kit.wav", 100.0), 120.0) && l.audition.refusal().empty());
    return 0;
}

// ---- Insert, through the importer on the replica ---------------------------

struct Rig {
    api::testing::FakeEngine fake{config()};
    ControlAdapter engine{fake};
    ReplicaDocument doc{[this](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(6, 48000)};
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     }};
    ShellModel shell{engine, router};
    QTemporaryDir folder;  // the session folder
    QTemporaryDir source;  // where the loops are
    bool recording = false;
    double bpm = 120.0;
    std::vector<std::string> caps;
    std::vector<std::pair<std::string, std::string>> sent;
    std::vector<std::string> held;
    ImportLoopInserter inserter{session.controller(), hooks(false)};
    ImportLoopInserter stretching{session.controller(), hooks(true)};

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = 6;
        return c;
    }
    ImportLoopInserter::Hooks hooks(bool stretch) {
        ImportLoopInserter::Hooks h;
        h.session_folder = [this] { return folder.path().toStdString(); };
        h.recording = [this] { return recording; };
        h.session_bpm = [this] { return bpm; };
        if (stretch) {
            h.stretch_send = [this](const std::string& c, const std::string& a) { sent.emplace_back(c, a); };
            h.capabilities = [this] { return &caps; };
        }
        h.held = [this](const std::string& w) { held.push_back(w); };
        return h;
    }
    Rig() {
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        session.installCommands(router.local());
        router.prepare({});
        session.setEngineFolder(folder.path());
    }
    bool connect() {
        std::string error;
        if (!engine.connect(error)) return false;
        settle();
        if (!doc.synced()) return false;
        // The fake engine refuses a track past the ones it started with: free
        // some so an inserted loop has room for a track of its own.
        std::string why;
        for (int i = 0; i < 4; ++i) {
            if (!doc.submit(model::RemoveTrack{doc.snapshot().edit->tracks.back()->id}, why)) return false;
            settle();
        }
        return doc.synced();
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    // The copy runs on a worker: wait on its state, not on the clock.
    bool finish() { return finish(inserter); }
    bool finish(ImportLoopInserter& ins) {
        while (ins.busy()) QCoreApplication::processEvents();
        const bool changed = ins.poll();
        settle();
        return changed;
    }
    std::size_t tracks() const { return doc.snapshot().edit->tracks.size(); }
    std::size_t regions(std::size_t track) const {
        const Playlist* p = active_playlist(doc.snapshot().edit->tracks[track].get());
        return p == nullptr ? 0 : p->regions.size();
    }
};

int insert_makes_a_track_when_none_is_selected() {
    Rig r;
    CHECK(r.connect());
    const std::size_t before = r.tracks();
    const QString f = make_wav(r.source.path() + "/Dusty Kit 92.wav", 44100, 44100, 2);
    CHECK(!f.isEmpty());
    r.session.controller().set_insertion(480);
    CHECK(r.inserter.insert(entry(f.toStdString(), 92.0), -1, 480));
    CHECK(r.finish());
    CHECK(r.tracks() == before + 1);
    const TrackEdit& t = *r.doc.snapshot().edit->tracks.back();
    CHECK(t.channels == 2);
    const Region& reg = active_playlist(&t)->regions.front();
    CHECK(reg.position == 480 && reg.length == 48000);
    // At 92 against the session's 120 the loop is not stretched: the panel says so.
    CHECK(r.held.size() == 1 && r.held[0].find("not stretched") != std::string::npos);
    std::string why;
    CHECK(r.session.controller().undo(why));
    r.settle();
    CHECK(r.tracks() == before);
    return 0;
}

int insert_lands_on_the_selected_track_and_undoes() {
    Rig r;
    CHECK(r.connect());
    const std::size_t before = r.tracks();
    const std::size_t on_track = r.regions(0);
    const std::uint16_t ch = r.doc.snapshot().edit->tracks[0]->channels;
    const QString f = make_wav(r.source.path() + "/Tight Pocket 120.wav", 44100, 22050, ch);
    CHECK(!f.isEmpty());
    r.session.controller().set_insertion(96000);
    CHECK(r.inserter.insert(entry(f.toStdString(), 120.0), 0, 96000));
    CHECK(r.finish());
    CHECK(r.tracks() == before && r.regions(0) == on_track + 1);
    CHECK(r.held.empty());  // the session's own tempo: nothing to say
    CHECK(r.doc.undo_label() == "Insert Loop");
    std::string why;
    CHECK(r.session.controller().undo(why));
    r.settle();
    CHECK(r.regions(0) == on_track);
    CHECK(r.session.controller().redo(why));
    r.settle();
    CHECK(r.regions(0) == on_track + 1);
    return 0;
}

int insert_refusals_are_said_and_change_nothing() {
    Rig r;
    CHECK(r.connect());
    const std::size_t before = r.tracks();
    const std::uint16_t ch = r.doc.snapshot().edit->tracks[0]->channels;
    const QString f = make_wav(r.source.path() + "/a.wav", 44100, 4410, ch);
    CHECK(!f.isEmpty());

    r.recording = true;
    CHECK(!r.inserter.insert(entry(f.toStdString(), 120.0), -1, 0));
    CHECK(r.inserter.refusal().find("Stop recording") != std::string::npos);
    r.recording = false;

    // A loop that is not there, and one that is not audio.
    CHECK(!r.inserter.insert(entry((r.source.path() + "/gone.wav").toStdString(), 120.0), -1, 0));
    CHECK(!r.inserter.refusal().empty());
    QFile junk(r.source.path() + "/junk.wav");
    CHECK(junk.open(QIODevice::WriteOnly));
    junk.write("not a wav");
    junk.close();
    CHECK(!r.inserter.insert(entry((r.source.path() + "/junk.wav").toStdString(), 120.0), -1, 0));

    // A track that is not there; a mono loop onto a stereo track (or the reverse).
    CHECK(!r.inserter.insert(entry(f.toStdString(), 120.0), 99, 0));
    const QString other = make_wav(r.source.path() + "/b.wav", 44100, 4410, ch == 1 ? 2 : 1);
    CHECK(!r.inserter.insert(entry(other.toStdString(), 120.0), 0, 0));
    CHECK(r.inserter.refusal().find("channel") != std::string::npos);
    CHECK(!r.inserter.poll());
    CHECK(r.tracks() == before && !QFileInfo::exists(r.folder.path() + "/Audio Files/a.wav"));
    return 0;
}

// ---- Insert Loop stretches to the session tempo (ADR-0275) ------------------

// What the engine's reply does on the document: a second undo step on the
// inserted region, here a rename (the fake engine only logs audio.elastic).
void pretend_engine_stretch(Rig& r) {
    std::string why;
    const model::Region* reg = r.session.controller().selected_region(why);
    const TrackEdit* t = nullptr;
    for (const auto& tr : r.doc.snapshot().edit->tracks) {
        const Playlist* p = active_playlist(tr.get());
        if (p == nullptr) continue;
        for (const Region& g : p->regions) {
            if (reg != nullptr && g.id == reg->id) t = tr.get();
        }
    }
    if (reg == nullptr || t == nullptr) return;
    r.doc.submit(model::SetRegionName{active_playlist(t)->id, reg->id, "stretched"}, why);
}

int insert_stretches_when_the_tempo_differs() {
    Rig r;
    CHECK(r.connect());
    r.caps = {api::kCapabilityElastic};
    const QString f = make_wav(r.source.path() + "/Dusty Kit 96.wav", 44100, 44100, 2);
    CHECK(!f.isEmpty());
    const std::size_t before = r.tracks();
    CHECK(r.stretching.insert(entry(f.toStdString(), 96.0), -1, 0));
    CHECK(r.finish(r.stretching));
    CHECK(r.sent.size() == 1 && r.sent[0].first == "audio.elastic");
    api::ElasticRequest req;
    std::string why;
    CHECK(api::parse_elastic_request(r.sent[0].second, req, why));
    CHECK(std::fabs(req.ratio - 0.8) < 1e-6);
    CHECK(req.algorithm == api::ElasticAlgorithm::Rhythmic);
    CHECK(r.held.size() == 1 && r.held[0].find("Undo takes the stretch back first") != std::string::npos);
    CHECK(r.held[0].find("not stretched") == std::string::npos);

    // Two undo steps: the stretch, then the insert.
    pretend_engine_stretch(r);
    r.settle();
    const Region& reg = active_playlist(r.doc.snapshot().edit->tracks.back().get())->regions.front();
    CHECK(reg.name == "stretched");
    CHECK(r.session.controller().undo(why));
    r.settle();
    CHECK(r.tracks() == before + 1);
    CHECK(active_playlist(r.doc.snapshot().edit->tracks.back().get())->regions.front().name != "stretched");
    CHECK(r.session.controller().undo(why));
    r.settle();
    CHECK(r.tracks() == before);
    return 0;
}

int insert_within_half_a_percent_is_not_stretched() {
    Rig r;
    CHECK(r.connect());
    r.caps = {api::kCapabilityElastic};
    const QString f = make_wav(r.source.path() + "/Close 120.wav", 44100, 22050, 2);
    CHECK(!f.isEmpty());
    CHECK(r.stretching.insert(entry(f.toStdString(), 120.5), -1, 0));  // 0.4 percent
    CHECK(r.finish(r.stretching));
    CHECK(r.sent.empty() && r.held.empty());
    return 0;
}

int refused_stretch_is_held_verbatim_and_keeps_the_loop() {
    Rig r;
    CHECK(r.connect());
    const QString f = make_wav(r.source.path() + "/Slow 96.wav", 44100, 22050, 2);
    CHECK(!f.isEmpty());
    const std::size_t before = r.tracks();
    // No audio.elastic capability: the words refuse, the region stays.
    CHECK(r.stretching.insert(entry(f.toStdString(), 96.0), -1, 0));
    CHECK(r.finish(r.stretching));
    CHECK(r.sent.empty() && r.tracks() == before + 1);
    CHECK(r.held.size() == 1);
    CHECK(r.held[0].find("Elastic Audio is not available: this engine was built without the time "
                         "stretcher. Nothing was stretched.") != std::string::npos);
    CHECK(r.held[0].find("stayed at its own tempo") != std::string::npos);
    CHECK(active_playlist(r.doc.snapshot().edit->tracks.back().get())->regions.size() == 1);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (scan_lists_the_folder() != 0) return 1;
    if (audition_sends_the_ratio_and_follows_the_engine() != 0) return 1;
    if (audition_refuses_before_sending() != 0) return 1;
    if (insert_makes_a_track_when_none_is_selected() != 0) return 1;
    if (insert_lands_on_the_selected_track_and_undoes() != 0) return 1;
    if (insert_refusals_are_said_and_change_nothing() != 0) return 1;
    if (insert_stretches_when_the_tempo_differs() != 0) return 1;
    if (insert_within_half_a_percent_is_not_stretched() != 0) return 1;
    if (refused_stretch_is_held_verbatim_and_keeps_the_loop() != 0) return 1;
    std::printf("loop adapters: ok\n");
    return 0;
}
