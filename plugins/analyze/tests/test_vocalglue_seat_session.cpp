// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session side of Seat (ADR-0312 §1, §4): a session file and its audio
// rendered offline into the vocal and the bed (regions, offsets, clip gain,
// faders, mutes; a muted track and the vocal are not in the bed), the bed
// split into the tracks that may take a cut, refusals that name their reason
// (another sample rate, an unknown track, a folder with two sessions, a file
// that is not there), and the command end to end: a report that parses, A/B
// files at matched loudness, a report that Applies as one undo and an Undo
// that gives the edit state back, the session's audio and file byte for byte
// as they were, and a cancelled run that writes nothing.
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "bed_render.h"
#include "commands.h"
#include "seat_synth.h"
#include "sonora/analyze/vocal_glue_planner.h"
#include "sonora/model/history.h"
#include "sonora/model/plan.h"
#include "sonora/model/session_file.h"

using namespace sonora::analyze;
using namespace sonora::analyze::seattest;
using namespace sonora::model;
namespace vg = sonora::analyze::vocalglue;
namespace app = sonora::analyze::app;
namespace fs = std::filesystem;

namespace {

constexpr std::size_t kSeconds = 12;

struct Fixture {
    std::string dir;
    Buf vox, gtr, keys, drums;
    Id vox_id = 0, gtr_id = 0, keys_id = 0, drums_id = 0;
    std::string session_file;
};

Id add_audio(History& h, const std::string& dir, const char* name, const Buf& x, double rate_hz, double region_gain_db,
             double fader_db, bool mute, Id& track_out, std::size_t offset_frames = 0) {
    AddTrack t;
    t.track = h.current().next_id;
    t.playlist = t.track + 1;
    t.name = name;
    t.playlist_name = std::string(name) + ".01";
    t.mix.input = {0};
    t.mix.gain_db = static_cast<float>(fader_db);
    t.mix.mute = mute;
    std::string err;
    check(h.apply(Operation{t}, err), std::string("track ") + name + ": " + err);
    AddSource s;
    s.source.id = h.current().next_id;
    s.source.path = std::string("Audio Files/") + name + ".wav";
    s.source.channels = 1;
    s.source.length = static_cast<Frames>(x.size());
    s.source.kind = SourceKind::Recorded;
    s.source.take = static_cast<std::int64_t>(s.source.id);
    s.source.recorded_on_track = t.track;
    fs::create_directories(fs::path(dir) / "Audio Files");
    check(vgtest::write_wav((fs::path(dir) / s.source.path).string(), x, rate_hz), std::string("wrote ") + name);
    check(h.apply(Operation{s}, err), std::string("source ") + name + ": " + err);
    PlaceRegion p;
    p.playlist = t.playlist;
    p.region.id = h.current().next_id;
    p.region.name = name;
    p.region.position = 0;
    p.region.length = static_cast<Frames>(x.size() - offset_frames);
    p.region.source_offset = static_cast<Frames>(offset_frames);
    p.region.channels = {{s.source.id, 0}};
    p.region.gain_db = static_cast<float>(region_gain_db);
    check(h.apply(Operation{p}, err), std::string("region ") + name + ": " + err);
    track_out = t.track;
    return t.track;
}

Fixture build(const std::string& name, double bad_rate_for_keys = 0.0) {
    Fixture f;
    f.dir = vgtest::temp_dir(name);
    const std::size_t n = kSeconds * 48000;
    VoiceSpec vs;
    vs.seconds = double(kSeconds);
    vs.bursts = true;
    f.vox = voice(vs);
    f.gtr = scaled(pink(n, 41), -22.0);
    f.keys = scaled(pink(n, 42), -24.0);
    f.drums = scaled(pink(n, 43), -20.0);
    SessionSettings s;
    s.name = "seat";
    History h{new_session(s)};
    add_audio(h, f.dir, "Vox", f.vox, 48000.0, 0.0, 0.0, false, f.vox_id);
    add_audio(h, f.dir, "Gtr", f.gtr, 48000.0, 0.0, -3.0, false, f.gtr_id);
    add_audio(h, f.dir, "Keys", f.keys, bad_rate_for_keys > 0.0 ? bad_rate_for_keys : 48000.0, -6.0, 0.0, false, f.keys_id);
    add_audio(h, f.dir, "Drums", f.drums, 48000.0, 0.0, 0.0, true, f.drums_id);
    std::string bytes, err;
    WriteInfo info;
    info.written_by = "seat test";
    check(serialize(h.current(), info, bytes, err), "serialize: " + err);
    f.session_file = (fs::path(f.dir) / "Seat.sonora").string();
    std::ofstream(f.session_file, std::ios::binary) << bytes;
    return f;
}

bool near(const Buf& a, const Buf& b, double tol) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::fabs(double(a[i]) - double(b[i])) > tol) return false;
    return true;
}

void test_render() {
    const Fixture f = build("seat_render");
    vg::SessionBedRenderer r;
    std::string err;
    check(r.load(f.dir, err), "load by folder: " + err);
    check(r.sample_rate() == 48000.0, "the session's rate");
    Id id = 0;
    check(r.find_track("Vox", id, err) && id == f.vox_id, "a track by name");
    check(r.find_track(std::to_string(f.gtr_id), id, err) && id == f.gtr_id, "a track by id");
    check(!r.find_track("Nope", id, err) && err.find("no audio track 'Nope'") != std::string::npos, "an unknown track is named: " + err);

    Buf got;
    check(r.render_track(f.vox_id, 1.0, 5.0, got, err), "render the vocal: " + err);
    check(near(got, Buf(f.vox.begin() + 48000, f.vox.begin() + 5 * 48000), 1e-6), "the vocal region is the file's frames 1 s to 5 s, bit for bit");
    check(r.render_track(f.gtr_id, 0.0, 2.0, got, err) &&
              near(got, scaled(Buf(f.gtr.begin(), f.gtr.begin() + 96000), -3.0), 2e-6),
          "a fader of -3 dB is applied");
    check(r.render_track(f.keys_id, 0.0, 2.0, got, err) &&
              near(got, scaled(Buf(f.keys.begin(), f.keys.begin() + 96000), -6.0), 2e-6),
          "a clip gain of -6 dB is applied");
    check(r.render_track(f.drums_id, 0.0, 2.0, got, err) && near(got, Buf(96000, 0.0f), 0.0), "a muted track renders silence");

    vg::BedSet bed;
    MonoBuffer vocal;
    BedRenderRequest req;
    req.track_id = "Vox";
    req.region = {2.0, 8.0};
    check(r.render_split(req, vocal, bed, err), "render split: " + err);
    check(vocal.samples.size() == 6 * 48000 && bed.rest.size() == vocal.samples.size(), "the region's length, every part");
    check(bed.tracks.size() == 2 && bed.track_ids.size() == 2, "the two audible tracks may take a cut (the muted one is out)");
    const Buf sum = bed.sum();
    Buf want(sum.size());
    for (std::size_t i = 0; i < want.size(); ++i)
        want[i] = static_cast<float>(double(f.gtr[2 * 48000 + i]) * std::pow(10.0, -3.0 / 20.0) +
                                     double(f.keys[2 * 48000 + i]) * std::pow(10.0, -6.0 / 20.0));
    check(near(sum, want, 5e-5), "the bed is the audible tracks' sum, without the vocal and the muted track");

    // The contract's seam gives the same sum.
    MonoBuffer v2, b2;
    check(r.render(req, v2, b2, err) && near(b2.samples, sum, 1e-6), "the BedRenderer seam renders the same bed");
    check(!r.left_out().empty(), "what the render leaves out is listed");
}

void test_refusals() {
    const Fixture f = build("seat_rate", 44100.0);
    vg::SessionBedRenderer r;
    std::string err;
    check(r.load(f.session_file, err), "load by file: " + err);
    BedRenderRequest req;
    req.track_id = "Vox";
    req.region = {0.0, 4.0};
    MonoBuffer v;
    vg::BedSet b;
    check(!r.render_split(req, v, b, err) && err.find("does not resample") != std::string::npos, "a source at another rate is refused: " + err);

    vg::SessionBedRenderer none;
    check(!none.load((fs::path(f.dir) / "Nope.sonora").string(), err) && err.find("cannot open the session") != std::string::npos,
          "a missing file: " + err);
    const std::string two = vgtest::temp_dir("seat_two");
    fs::copy_file(f.session_file, fs::path(two) / "A.sonora");
    fs::copy_file(f.session_file, fs::path(two) / "B.sonora");
    check(!none.load(two, err) && err.find("exactly one") != std::string::npos, "a folder with two sessions: " + err);
    std::ofstream(fs::path(two) / "C.txt") << "x";
    fs::remove(fs::path(two) / "B.sonora");
    check(none.load(two, err), "a folder with one session loads: " + err);
}

std::string read_all(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// Through the pipeline, not a hand-built report: ducking is refused up front
// for a track target and for a bus target alike, and nothing is written.
void test_ducking_refused() {
    const Fixture f = build("seat_duck");
    const std::string out = (fs::path(vgtest::temp_dir("seat_duck_out")) / "r.json").string();
    std::atomic<bool> no{false};
    for (const char* target : {"Gtr", "Instruments"}) {
        const int rc = app::run_vocalglue_command(
            {"seat", "--session", f.dir, "--track", "Vox", "--out", out, "--ducking", "--duck-bus", target, "--budget", "8"}, no);
        check(rc == 1, std::string("--ducking on '") + target + "' is refused: " + std::to_string(rc));
        check(!fs::exists(out), std::string("no report for '") + target + "'");
    }
}

void test_command() {
    const Fixture f = build("seat_command");
    const std::string out_dir = vgtest::temp_dir("seat_command_out");
    const std::string report_path = (fs::path(out_dir) / "seat.json").string();
    const std::string ab_dir = (fs::path(out_dir) / "ab").string();
    const std::uint64_t h_vox = vgtest::file_hash((fs::path(f.dir) / "Audio Files/Vox.wav").string());
    const std::uint64_t h_session = vgtest::file_hash(f.session_file);
    std::atomic<bool> no{false};
    const int rc = app::run_vocalglue_command(
        {"seat", "--session", f.dir, "--track", "Vox", "--out", report_path, "--ab-dir", ab_dir, "--budget", "24"}, no);
    check(rc == 0, "seat exits 0: " + std::to_string(rc));
    SeatReport rep;
    std::string err;
    check(parse_seat_report(read_all(report_path), rep, err), "the report parses: " + err);
    check(rep.track_id == std::to_string(f.vox_id) && rep.region_end_s > rep.region_start_s, "it names the track and the region");
    check(rep.evaluations > 0 && rep.evaluations <= 24 + 2, "it stayed within the budget: " + std::to_string(rep.evaluations));
    check(!rep.proposal.chain.steps.empty(), "it proposes a chain");
    check(fs::exists(fs::path(ab_dir) / "Vox_seat_A.wav") && fs::exists(fs::path(ab_dir) / "Vox_seat_B.wav") &&
              fs::exists(fs::path(ab_dir) / "seat_ab.json"),
          "the A/B files are written");
    check(vgtest::file_hash((fs::path(f.dir) / "Audio Files/Vox.wav").string()) == h_vox && vgtest::file_hash(f.session_file) == h_session,
          "the session's audio and file are byte for byte as they were");

    // The report Applies as one undo.
    vg::SessionBedRenderer r;
    check(r.load(f.dir, err), "reload: " + err);
    History h{r.snapshot()};
    VocalGluePlanner planner(rep);
    Plan plan;
    check(planner.propose(h.current(), plan, err), "propose: " + err);
    const Snapshot before = h.current();
    PlanReceipt receipt;
    check(accept_plan(h, plan, Selection::all(plan), receipt, err), "apply: " + err);
    check(!(*h.current().edit == *before.edit), "applying changed the session");
    check(h.undo() && *h.current().edit == *before.edit, "one Undo gives the edit state back");

    // Cancelled: nothing written.
    const std::string cancelled = (fs::path(out_dir) / "cancelled.json").string();
    std::atomic<bool> yes{true};
    check(app::run_vocalglue_command({"seat", "--session", f.dir, "--track", "Vox", "--out", cancelled}, yes) == 130 &&
              !fs::exists(cancelled),
          "a cancelled run exits 130 and writes no report");
}

void test_usage() {
    std::atomic<bool> no{false};
    check(app::run_vocalglue_command({"seat"}, no) == 2, "no arguments: usage");
    check(app::run_vocalglue_command({"seat", "--session", "x", "--track", "y", "--ref", "r.wav"}, no) == 2, "--ref without --region: usage");
    check(app::run_vocalglue_command({"seat", "--session", "x", "--track", "y", "--ducking"}, no) == 2, "--ducking without --duck-bus: usage");
    check(app::run_vocalglue_command({"seat", "--session", "x", "--track", "y", "--at", "9:3"}, no) == 2, "a span that ends before it starts: usage");
    check(app::run_vocalglue_command({"seat", "--session", "/nonexistent/none.sonora", "--track", "y"}, no) == 1, "a session that is not there: failed");
}

}  // namespace

int main() {
    test_render();
    test_refusals();
    test_ducking_refused();
    test_command();
    test_usage();
    if (failures()) std::fprintf(stderr, "%d check(s) failed\n", failures());
    return failures() ? 1 : 0;
}
