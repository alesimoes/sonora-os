// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0380 §4 on the engine session: source.import_file copies the file
// into "Audio Files/" and stages the engine-minted AddSource with AddTrack
// and PlaceRegion in the agent's job, not held, one undo step with the rest
// of the job; placed on an existing track it is held for review as any
// PlaceRegion (ADR-0348); a channel mismatch, a relative path or a file
// over 4 GB is refused; the agent still cannot forge an AddSource itself,
// and the older session.import tool stays held.
#include <cstdint>
#include <filesystem>
#include <fstream>

#include "agent_session_rig.h"
#include "sonora/agent_import.h"
#include "sonora/api/agent_import_file.h"

using namespace agent_rig;
namespace fs = std::filesystem;

namespace {

void put32(std::ofstream& o, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) o.put(static_cast<char>((v >> (8 * i)) & 0xff));
}
void put16(std::ofstream& o, std::uint16_t v) {
    o.put(static_cast<char>(v & 0xff));
    o.put(static_cast<char>(v >> 8));
}

// A 16-bit PCM WAV of `frames` frames of a ramp.
void write_wav(const fs::path& p, std::uint16_t channels, std::uint32_t rate, std::uint32_t frames) {
    fs::create_directories(p.parent_path());
    std::ofstream o(p, std::ios::binary);
    const std::uint32_t data = frames * channels * 2u;
    o.write("RIFF", 4);
    put32(o, 36 + data);
    o.write("WAVEfmt ", 8);
    put32(o, 16);
    put16(o, 1);
    put16(o, channels);
    put32(o, rate);
    put32(o, rate * channels * 2u);
    put16(o, static_cast<std::uint16_t>(channels * 2));
    put16(o, 16);
    o.write("data", 4);
    put32(o, data);
    for (std::uint32_t i = 0; i < frames * channels; ++i) put16(o, static_cast<std::uint16_t>(i * 7));
}

// The server's import, on a session folder of the test's.
class ImportHost final : public FakeHost {
public:
    ImportHost(model::History& h, std::string folder) : FakeHost(h), folder_(std::move(folder)) {}
    bool staged_command_ops(const AgentCommand& c, const model::Snapshot& staged,
                            AgentStagedOps& out, std::string& why) override {
        AgentImportFile req;
        if (!decode_agent_import_file(c.argument, req, why)) return false;
        std::string written;
        return agent_import_file(folder_, req, staged, recording(), out, written, why);
    }

private:
    std::string folder_;
};

struct Fixture {
    fs::path root = fs::temp_directory_path() / "sonora_test_agent_import_file";
    fs::path session = root / "Song";
    fs::path mono = root / "elsewhere" / "Kick In.wav";
    fs::path stereo = root / "elsewhere" / "Room.wav";
    Fixture() {
        std::error_code ec;
        fs::remove_all(root, ec);
        fs::create_directories(session);
        write_wav(mono, 1, 48000, 4800);
        write_wav(stereo, 2, 48000, 4800);
    }
    ~Fixture() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

bool import(AgentSession& s, const Job& job, const AgentImportFile& req, std::string& text,
            const char* tool = "source.import_file") {
    AgentCommand c{job.session, tool, "session.import_audio", encode_agent_import_file(req), "why"};
    return s.command(kAgent, agent_request(kCommandAgentCommand, encode_agent_command(c)), text);
}

void new_track_is_staged_and_undone_with_the_job() {
    Fixture f;
    model::Id kick = 0;
    model::History live = operator_session(kick);
    ImportHost host(live, f.session.string());
    AgentSession s(host, AgentGrant{kToken});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    const std::size_t tracks = live.current().edit->tracks.size();
    const std::size_t sources = live.current().sources->sources.size();
    CHECK(import(s, job, {f.stereo.string(), 0, 96000, "Room Mics"}, text));
    AgentCommandReply r;
    std::string why;
    CHECK(decode_agent_command_reply(text, r, why) && mentions(r.message, "AddSource"));
    // Staged, not applied, not held, nothing run through the key router.
    CHECK(!s.command_held() && host.ran.empty() && host.edits == 0);
    CHECK(s.staged_count() == 3 && live.current().edit->tracks.size() == tracks);
    CHECK(fs::exists(f.session / "Audio Files" / "Room.wav"));
    CHECK(job.apply("bus.add", {model::Operation(verb_bus(live.current().next_id + 10))}, text));
    const std::size_t depth = live.undo_depth();
    CHECK(job.commit(text));
    AgentCommitReply c;
    CHECK(decode_agent_commit_reply(text, c, why) && !c.review && c.changes == 4);
    CHECK(live.undo_depth() == depth + 1);
    CHECK(live.current().edit->tracks.size() == tracks + 1);
    CHECK(live.current().sources->sources.size() == sources + 1);
    const auto& added = live.current().edit->tracks.back();
    CHECK(added->name == "Room Mics" && added->channels == 2);
    const auto& pl = added->playlists.front();
    CHECK(pl->regions.size() == 1 && pl->regions.front().position == 96000 &&
          pl->regions.front().length == 4800);
    // One undo takes the track and region back with the bus. The pool is
    // outside undo (AddSource): the source stays, unused, as the copy does.
    CHECK(live.undo());
    CHECK(live.current().edit->tracks.size() == tracks);
    CHECK(live.current().sources->sources.size() == sources + 1);
}

void existing_track_is_held_for_review() {
    Fixture f;
    model::Id kick = 0;
    model::History live = operator_session(kick);
    ImportHost host(live, f.session.string());
    AgentSession s(host, AgentGrant{kToken});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    // Kick is mono: a stereo file does not go on it.
    CHECK(!import(s, job, {f.stereo.string(), kick, 0, ""}, text) && mentions(text, kAgentPolicy) &&
          mentions(text, "stereo"));
    // Refused on the probe: no copy was made.
    CHECK(s.staged_count() == 0 && !fs::exists(f.session / "Audio Files" / "Room.wav"));
    CHECK(import(s, job, {f.mono.string(), kick, 0, ""}, text));
    CHECK(s.staged_count() == 2);   // AddSource, PlaceRegion
    CHECK(job.commit(text));
    AgentCommitReply c;
    std::string why;
    CHECK(decode_agent_commit_reply(text, c, why) && c.review);
    CHECK(s.state() == AgentState::AwaitingReview && host.edits == 0);
    CHECK(!job.simple(kCommandAgentApprove, text) && text == kAgentOperatorOnly);
    CHECK(job.simple(kCommandAgentApprove, text, kOperator) && host.edits == 1);
}

void refusals() {
    Fixture f;
    model::Id kick = 0;
    model::History live = operator_session(kick);
    ImportHost host(live, f.session.string());
    AgentSession s(host, AgentGrant{kToken});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(!import(s, job, {"Kick In.wav", 0, 0, ""}, text) && mentions(text, "absolute"));
    CHECK(!import(s, job, {f.mono.string(), 999999, 0, ""}, text) && mentions(text, kAgentPolicy));
    // Over the cap: refused before a byte is read (a sparse file).
    const fs::path huge = f.root / "huge.wav";
    std::ofstream(huge).put('x');
    fs::resize_file(huge, kAgentImportMaxBytes + 1);
    CHECK(!import(s, job, {huge.string(), 0, 0, ""}, text) && mentions(text, "4 GB"));
    CHECK(!fs::exists(f.session / "Audio Files" / "huge.wav"));
    // A copy whose ops the stage refuses (a region past the timeline's end)
    // is removed, not left unused in the session folder.
    const uint64_t past_end = (uint64_t{1} << 53) - 10;
    CHECK(!import(s, job, {f.mono.string(), 0, past_end, ""}, text));
    CHECK(s.staged_count() == 0 && !fs::exists(f.session / "Audio Files" / "Kick In.wav"));
    // The agent's own AddSource is still never an agent operation.
    model::AddSource forged;
    forged.source.id = live.current().next_id;
    forged.source.path = "Audio Files/forged.wav";
    forged.source.length = 10;
    CHECK(!job.apply("source.import_file", {model::Operation(forged)}, text) &&
          mentions(text, kAgentPolicy));
    // The older tool applies outside the job: it stays held.
    CHECK(!import(s, job, {f.mono.string(), 0, 0, ""}, text, "session.import") &&
          mentions(text, kAgentDestructive));
    CHECK(s.command_held() && s.staged_count() == 0);
}

void careful_and_recording_refuse() {
    Fixture f;
    model::Id kick = 0;
    model::History live = operator_session(kick);
    ImportHost host(live, f.session.string());
    AgentSession s(host, AgentGrant{kToken});
    Job careful{s};
    std::string text;
    CHECK(careful.begin(AgentMode::Auto, AgentProfile::Careful, text));
    CHECK(!import(s, careful, {f.mono.string(), 0, 0, ""}, text) && mentions(text, kAgentPolicy));
    CHECK(careful.simple(kCommandAgentRollback, text));
    Job full{s};
    CHECK(full.begin(AgentMode::Auto, AgentProfile::Full, text));
    host.recording_now = true;
    CHECK(!import(s, full, {f.mono.string(), 0, 0, ""}, text) && mentions(text, kAgentRecording));
    CHECK(!fs::exists(f.session / "Audio Files" / "Kick In.wav"));
}

}  // namespace

int main() {
    new_track_is_staged_and_undone_with_the_job();
    existing_track_is_held_for_review();
    refusals();
    careful_and_recording_refuse();
    if (failures != 0) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
