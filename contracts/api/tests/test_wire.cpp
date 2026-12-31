// SPDX-License-Identifier: GPL-3.0-or-later
//
// The wire codec: every message survives a round trip field for field, and
// anything that is not a whole, known message is refused with a reason --
// never read past its end, never half-applied. Plus the command domains.
#include "sonora/api/consolidate_argument.h"
#include "sonora/api/wire.h"

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <vector>

#include "sonora/api/bounce.h"
#include "sonora/api/render.h"
#include "sonora/api/state_block.h"
#include "sonora/api/telemetry_throttle.h"

using namespace sonora;
using namespace sonora::api;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

bool mentions(const std::string& text, const char* needle) {
    if (text.find(needle) != std::string::npos) return true;
    std::fprintf(stderr, "  expected \"%s\" in: %s\n", needle, text.c_str());
    return false;
}

void round_trips() {
    std::string bytes, error;
    {
        Hello h;
        h.protocol_version = kProtocolVersion;
        h.state_layout_version = kStateLayoutVersion;
        h.sample_rate = 96000;
        h.buffer_frames = 64;
        h.track_count = 2;
        h.track_names = {"Kick", "Snare \xC3\xA9"};
        h.implemented_commands = {"transport.record", "track.toggle_arm"};
        h.capabilities = {kCapabilityPlayRange};
        h.input_count = 18;
        h.output_count = 10;
        h.output_names.assign(10, "");
        wire::encode(h, bytes);
        Hello back;
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.protocol_version == h.protocol_version);
        CHECK(back.state_layout_version == h.state_layout_version);
        CHECK(back.sample_rate == 96000 && back.buffer_frames == 64 && back.track_count == 2);
        CHECK(back.track_names == h.track_names);
        CHECK(back.implemented_commands == h.implemented_commands);
        CHECK(back.capabilities == h.capabilities);
        CHECK(back.input_count == 18 && back.output_count == 10);
        uint32_t p = 0, l = 0;
        CHECK(wire::decode_hello_versions(bytes, p, l, error));
        CHECK(p == kProtocolVersion && l == kStateLayoutVersion);
    }
    {
        CommandRequest r;
        r.seq = 0x0102030405060708ull;
        r.command = "track.toggle_arm";
        r.target = -1;
        r.argument = std::string("a\0b", 3);
        wire::encode(r, bytes);
        CommandRequest back;
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.seq == r.seq && back.command == r.command && back.target == -1 &&
              back.argument == r.argument);
    }
    {
        ParameterChange c;
        c.seq = 9;
        c.track = 17;
        c.param = ParamId::Gain;
        c.value = 0.125f;
        wire::encode(c, bytes);
        ParameterChange back;
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.seq == 9 && back.track == 17 && back.param == ParamId::Gain &&
              back.value == 0.125f && back.gesture == Gesture::Move);
        // Pan and the gesture (ADR-0027 §3, protocol 33).
        c.param = ParamId::Pan;
        c.value = -0.5f;
        c.gesture = Gesture::Release;
        wire::encode(c, bytes);
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.param == ParamId::Pan && back.value == -0.5f &&
              back.gesture == Gesture::Release);
        // A version-32 peer's change, without the gesture or the id, is cut
        // short.
        bytes.resize(bytes.size() - 12);
        CHECK(!wire::decode(bytes, back, error));
        // A send's level and an aux's gain, by model id (ADR-0022 update of
        // 2026-10-31, protocol 34).
        c.param = ParamId::SendLevel;
        c.value = 0.25f;
        c.gesture = Gesture::Touch;
        c.id = 0x1234567890ull;
        wire::encode(c, bytes);
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.param == ParamId::SendLevel && back.value == 0.25f &&
              back.gesture == Gesture::Touch && back.id == 0x1234567890ull);
        c.param = ParamId::AuxGain;
        c.id = 7;
        wire::encode(c, bytes);
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.param == ParamId::AuxGain && back.id == 7);
        // A version-33 peer's change, without the id, is cut short.
        bytes.resize(bytes.size() - 8);
        CHECK(!wire::decode(bytes, back, error));
        // The trim fader (protocol 39) crosses; a parameter past it is refused.
        c.param = ParamId::VolumeTrim;
        c.value = 0.5f;
        c.gesture = Gesture::Release;
        wire::encode(c, bytes);
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.param == ParamId::VolumeTrim && back.value == 0.5f &&
              back.gesture == Gesture::Release);
        bytes[1 + 8 + 4] = 5;
        CHECK(!wire::decode(bytes, back, error));
    }
    {
        ModelRequest m;
        m.seq = 3;
        m.action = ModelAction::Redo;
        m.op = "{\"op\":\"x\"}";
        wire::encode(m, bytes);
        ModelRequest back;
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.seq == 3 && back.action == ModelAction::Redo && back.op == m.op);
        m.action = ModelAction::FlushPluginState;
        m.op = "42";
        wire::encode(m, bytes);
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.action == ModelAction::FlushPluginState && back.op == "42");
        // Save (protocol 11): a path, a NUL, then bytes that may hold NULs.
        m.action = ModelAction::Save;
        m.op = wire::encode_save("/home/a/Sessions/Bass/Bass.sonora", std::string("{\0}", 3));
        wire::encode(m, bytes);
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.action == ModelAction::Save);
        std::string file, session;
        CHECK(wire::decode_save(back.op, file, session, error));
        CHECK(file == "/home/a/Sessions/Bass/Bass.sonora" && session == std::string("{\0}", 3));
        CHECK(!wire::decode_save("no separator", file, session, error));
        CHECK(!wire::decode_save(std::string("\0{}", 3), file, session, error));
        CHECK(!wire::decode_save(std::string(wire::kMaxSavePath + 1, 'a') + std::string(1, '\0'),
                                 file, session, error));
        // Load (protocol 16): the same form, and an empty path is a new
        // session; bytes with no path ahead of them are refused, by name.
        m.action = ModelAction::Load;
        m.op = wire::encode_load("/home/a/Sessions/Bass/Bass.sonora", std::string("{\0}", 3));
        wire::encode(m, bytes);
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.action == ModelAction::Load);
        std::string_view load;
        CHECK(wire::decode_load(back.op, file, load, error));
        CHECK(file == "/home/a/Sessions/Bass/Bass.sonora" && load == std::string("{\0}", 3));
        // `load` views the op it was decoded from, so the op outlives it.
        const std::string fresh = wire::encode_load("", "{}");
        CHECK(wire::decode_load(fresh, file, load, error));
        CHECK(file.empty() && load == "{}");
        CHECK(!wire::decode_load("{\"a session\": \"from protocol 15\"}", file, load, error));
        CHECK(mentions(error, "names no session file"));
        CHECK(!wire::decode_load(std::string(wire::kMaxSavePath + 1, 'a') + std::string(1, '\0'),
                                 file, load, error));
        // A template's Load (protocol 54): the prefix is part of the path,
        // which still ends at the first NUL, and no real path starts with it.
        {
            const std::string tpath = std::string(kLoadTemplatePrefix) + "/t/Vocals/Vocals.sonora";
            const std::string tload = wire::encode_load(tpath, "{}");
            CHECK(wire::decode_load(tload, file, load, error));
            CHECK(file == tpath && load == "{}");
            CHECK(file.rfind(kLoadTemplatePrefix, 0) == 0);
            CHECK(kLoadTemplatePrefix[0] == '@');
        }
        // SaveAs (protocol 29): the path, the flags in decimal, the bytes;
        // a flag this protocol does not know is refused, never ignored.
        m.action = ModelAction::SaveAs;
        m.op = wire::encode_save_as("/home/a/Sessions/Bass 2/Bass 2.sonora", kSaveAsCopy | kSaveAsNoAudio,
                                    std::string("{\0}", 3));
        wire::encode(m, bytes);
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.action == ModelAction::SaveAs);
        uint32_t flags = 0;
        CHECK(wire::decode_save_as(back.op, file, flags, session, error));
        CHECK(file == "/home/a/Sessions/Bass 2/Bass 2.sonora" && session == std::string("{\0}", 3));
        CHECK(flags == (kSaveAsCopy | kSaveAsNoAudio));
        CHECK(wire::decode_save_as(wire::encode_save_as("/a/B/B.sonora", 0, "{}"), file, flags, session, error));
        CHECK(flags == 0 && session == "{}");
        CHECK(!wire::decode_save_as(wire::encode_save_as("/a/B/B.sonora", 4, "{}"), file, flags, session, error));
        CHECK(mentions(error, "does not know"));
        CHECK(!wire::decode_save_as(std::string("/a/B/B.sonora\0x1\0{}", 19), file, flags, session, error));
        CHECK(!wire::decode_save_as(std::string("/a/B/B.sonora\0{}", 16), file, flags, session, error));
        CHECK(!wire::decode_save_as(wire::encode_save("/a/B/B.sonora", "{}"), file, flags, session, error));
        // An action past the last this protocol has is refused.
        m.action = static_cast<ModelAction>(static_cast<uint32_t>(ModelAction::DiscardAutosave) + 1);
        wire::encode(m, bytes);
        CHECK(!wire::decode(bytes, back, error));
    }
    {
        CommandReply r;
        r.seq = 4;
        r.result = DispatchResult::Failed;
        r.message = "arming cannot change during a take; stop first";
        wire::encode(r, bytes);
        CommandReply back;
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.seq == 4 && back.result == DispatchResult::Failed && back.message == r.message);
    }
    {
        EngineEvent e;
        e.kind = EventKind::TakeFailed;
        e.track = -1;
        e.frame = 12;
        e.text = "take 12 failed";
        wire::encode(e, bytes);
        EngineEvent back;
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.kind == EventKind::TakeFailed && back.track == -1 && back.frame == 12 &&
              back.insert == 0 && back.text == e.text);
        e.kind = EventKind::PluginFault;
        e.frame = 0;
        e.insert = 0x0102030405060708ull;
        wire::encode(e, bytes);
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.kind == EventKind::PluginFault && back.insert == e.insert && back.frame == 0);
        e.kind = EventKind::RecoveryOffer;
        e.insert = 0;
        e.frame = 2;
        e.text = "Audio 1_03.wav: take 3\nAudio 2_03.wav: take 3";
        wire::encode(e, bytes);
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.kind == EventKind::RecoveryOffer && back.frame == 2 && back.text == e.text);
        CHECK(back.flags == 0);
        // The session folder (protocol 16): path, free bytes and flags.
        e.kind = EventKind::SessionFolder;
        e.frame = 123456789012ull;
        e.text = "/home/sonora/Sessions/Bass";
        e.flags = kFolderUntitled | kFolderReadOnly;
        wire::encode(e, bytes);
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.kind == EventKind::SessionFolder && back.frame == e.frame &&
              back.text == e.text && back.flags == e.flags);
        // A flag this version does not define is refused, not dropped.
        e.flags = 1u << 7;
        wire::encode(e, bytes);
        CHECK(!wire::decode(bytes, back, error));
        CHECK(mentions(error, "flags"));
        // The round trip (protocol 22): L, its source and the probe's
        // status, and the outputs the probe may use.
        e.kind = EventKind::Latency;
        e.frame = 287;
        e.insert = 2;
        e.text = "287 frames (5.98 ms) over 3 pings";
        e.flags = latency_flags(LatencySource::Measured, LatencyStatus::Measured);
        wire::encode(e, bytes);
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.kind == EventKind::Latency && back.frame == 287 && back.insert == 2 &&
              back.text == e.text && latency_source(back.flags) == LatencySource::Measured &&
              latency_status(back.flags) == LatencyStatus::Measured);
        e.flags = latency_flags(LatencySource::Backend, LatencyStatus::Cancelled);
        wire::encode(e, bytes);
        CHECK(wire::decode(bytes, back, error));
        CHECK(latency_source(back.flags) == LatencySource::Backend &&
              latency_status(back.flags) == LatencyStatus::Cancelled);
        // A source or a status this version does not define is refused.
        e.flags = static_cast<uint32_t>(kLastLatencySource) + 1;
        wire::encode(e, bytes);
        CHECK(!wire::decode(bytes, back, error));
        CHECK(mentions(error, "latency"));
        e.flags = (kLastLatencyStatus + 1) << 8;
        wire::encode(e, bytes);
        CHECK(!wire::decode(bytes, back, error));
        e.flags = 1u << 16;
        wire::encode(e, bytes);
        CHECK(!wire::decode(bytes, back, error));
        // A folder's flags mean nothing on another kind, and the reverse.
        e.kind = EventKind::SessionFolder;
        e.flags = latency_flags(LatencySource::Manual, LatencyStatus::Measuring);
        wire::encode(e, bytes);
        CHECK(!wire::decode(bytes, back, error));
    }
    {
        // agent.read answers with a whole session file in the message.
        CommandReply r;
        r.seq = 9;
        r.message = std::string(std::size_t{2} << 20, 's');
        wire::encode(r, bytes);
        CommandReply back;
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.seq == 9 && back.message == r.message);
        // Still bounded: a length past the snapshot cap is refused. It sits
        // after the type byte, the u64 sequence and the u32 result.
        const uint32_t over = static_cast<uint32_t>(wire::kMaxModelBytes + 1);
        for (int i = 0; i < 4; ++i) bytes[13 + i] = static_cast<char>((over >> (8 * i)) & 0xFF);
        CHECK(!wire::decode(bytes, back, error));
        CHECK(mentions(error, "over the cap"));
    }
    {
        ModelUpdate u;
        u.kind = ModelUpdateKind::Snapshot;
        u.revision = 40;
        u.undo_floor = 12;
        u.next_id = 99;
        u.bytes = std::string(100000, 'x');   // over kMaxText, under the model cap
        wire::encode(u, bytes);
        ModelUpdate back;
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.kind == ModelUpdateKind::Snapshot && back.revision == 40 &&
              back.undo_floor == 12 && back.next_id == 99 && back.bytes == u.bytes);
        CHECK(back.label.empty());
    }
    {
        // An Undo names the step it undid (protocol 4), for "Undo Paste".
        ModelUpdate u;
        u.kind = ModelUpdateKind::Undo;
        u.revision = 41;
        u.label = "Paste \xC3\xA9";
        wire::encode(u, bytes);
        ModelUpdate back;
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.kind == ModelUpdateKind::Undo && back.label == u.label);
    }
    {
        // A Snapshot in parts (protocol 10): the header names its parts.
        ModelUpdate u;
        u.kind = ModelUpdateKind::SnapshotHeader;
        u.revision = 42;
        u.part_count = 7;
        u.part_bytes = 0x0102030405060708ull;
        wire::encode(u, bytes);
        ModelUpdate back;
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.kind == ModelUpdateKind::SnapshotHeader && back.part_count == 7 &&
              back.part_bytes == u.part_bytes && back.revision == 42);
        u.kind = ModelUpdateKind::SnapshotPart;
        u.part_count = u.part_bytes = 0;
        u.bytes = std::string(wire::kMaxPartBytes, 'p');
        wire::encode(u, bytes);
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.kind == ModelUpdateKind::SnapshotPart && back.bytes == u.bytes);
        ModelRequest r;
        r.action = ModelAction::LoadPart;
        r.op = "SWCP";
        wire::encode(r, bytes);
        ModelRequest rb;
        CHECK(wire::decode(bytes, rb, error) && rb.action == ModelAction::LoadPart);
    }
}

void refusals() {
    std::string bytes, error;
    CommandRequest r;
    r.command = "transport.record";
    wire::encode(r, bytes);

    // Every truncation is refused, and none reads past the end (ASan).
    for (std::size_t n = 0; n < bytes.size(); ++n) {
        CommandRequest back;
        back.command = "untouched";
        CHECK(!wire::decode(std::string_view(bytes.data(), n), back, error));
        CHECK(back.command == "untouched");
    }
    CHECK(mentions(error, "cut short"));

    CommandRequest back;
    CHECK(!wire::decode(bytes + "x", back, error));
    CHECK(mentions(error, "left over"));

    // The wrong message type is not reinterpreted.
    CommandReply reply;
    CHECK(!wire::decode(bytes, reply, error));
    CHECK(mentions(error, "type"));

    // A length past the cap is refused before anything is allocated for it.
    std::string huge = bytes.substr(0, 9);
    huge += std::string("\xff\xff\xff\x7f", 4);
    CHECK(!wire::decode(huge, back, error));
    CHECK(mentions(error, "cap"));

    // An enum value from a newer engine is named, not cast.
    EngineEvent e;
    wire::encode(e, bytes);
    bytes[1] = 99;
    EngineEvent eb;
    CHECK(!wire::decode(bytes, eb, error));
    CHECK(mentions(error, "unknown"));

    // A Hello whose name list disagrees with its count.
    Hello h;
    h.protocol_version = kProtocolVersion;
    h.state_layout_version = kStateLayoutVersion;
    h.track_count = 3;
    h.track_names = {"one"};
    wire::encode(h, bytes);
    Hello hb;
    CHECK(!wire::decode(bytes, hb, error));
    CHECK(mentions(error, "tracks"));
}

void version_check() {
    // A protocol 101 peer would refuse a DeviceSet text with unassigned or
    // lost lines (ADR-0289 amendment): it is refused at connect time.
    CHECK(mentions(wire::version_mismatch(101, kStateLayoutVersion),
                   "the engine speaks control protocol version 101 and this interface "
                   "speaks version 135"));
    CHECK(wire::version_mismatch(kProtocolVersion, kStateLayoutVersion).empty());
    const std::string p = wire::version_mismatch(kProtocolVersion + 1, kStateLayoutVersion);
    CHECK(mentions(p, "refusing to connect"));
    CHECK(mentions(p, ("protocol version " + std::to_string(kProtocolVersion + 1)).c_str()));
    CHECK(mentions(p, ("speaks version " + std::to_string(kProtocolVersion)).c_str()));
    const std::string l = wire::version_mismatch(kProtocolVersion, kStateLayoutVersion + 7);
    CHECK(mentions(l, "layout version"));
    CHECK(mentions(l, std::to_string(kStateLayoutVersion + 7).c_str()));

    // The versions are read first, so a Hello from a newer engine whose
    // later fields changed shape still names the mismatch.
    std::string bytes;
    Hello h;
    h.protocol_version = kProtocolVersion + 1;
    h.state_layout_version = kStateLayoutVersion;
    wire::encode(h, bytes);
    bytes += "a newer engine's extra fields";
    uint32_t pv = 0, lv = 0;
    std::string error;
    CHECK(wire::decode_hello_versions(bytes, pv, lv, error));
    CHECK(pv == kProtocolVersion + 1);

    // Plugin automation lanes (ADR-0027 §5, update of 2026-11-01) are
    // version 36; DuplicateTrack's automation flag (ADR-0023 update of 2026-10-31) is
    // version 35; ParamId::SendLevel and AuxGain with ParameterChange's id
    // (ADR-0022 update of 2026-10-31) are version 34; ParameterChange's gesture and
    // ParamId::Pan (ADR-0027 §3) are version 33; EditAutomation and the track mix's automation mode (ADR-0027) are
    // version 32; DuplicatePlaylist, SetPlaylistName and RemovePlaylist
    // (ADR-0026) are version 31; Save As and Save Copy In
    // (ModelAction::SaveAs) are version 29;
    // SetOutput and the bus solo (ADR-0024) are version 30, 29 being PR #164's;
    // RemoveTrack and DuplicateTrack (ADR-0023) are version 28, 26 never
    // used; sends and aux buses (ADR-0022) 27; the punch and roll commands
    // at the engine (ADR-0016, update "transport settings at the authority")
    // 25, 24 being held for fades; SetSettings' transport.loop_record
    // (transport.toggle_loop_record) 23; EventKind::Latency (ADR-0019, update of 2026-10-26) 22;
    // a Load naming an unsaved recording's folder, and a first Save that
    // renames an untitled folder (ADR-0018 §3), 20 (18, 19 and 21 were
    // never used); SetSettings' transport.loop_playback (transport.toggle_loop) 17;
    // Load's path and the session folder (ADR-0018 §2, §4) 16;
    // SetSettings' transport.count_off_bars (ADR-0020) 15;
    // PluginInfo::bridge (ADR-0017 Y2) 14; the recovery offer
    // (engine.record.orphan_offer) 13; Hello's capabilities 12; Save
    // (ADR-0015 M-1c PR 3) 11; a Snapshot and a Load in parts are 10, loop
    // record 9. An older interface cannot decode this Hello, so it reads
    // only its versions and refuses it at connect, naming both numbers. Its
    // check is this function with its own constants, passed here.
    // 37: transport.record_ready, and Play while record-ready starts a take
    // (ADR-0009 update of 2026-11-01, record-ready; follows 36).
    // 38: SetTrackColour, SetRegionName, SetRegionColour and the colours in
    // the undo window (ADR-0023 update of 2026-11-02; follows 37).
    // 39: ParamId::VolumeTrim, volume_trim lanes and the write_trim mode
    // (ADR-0027 §8 slice 5; follows 38).
    // 40: StateRef.files in operations and the undo window (ADR-0029
    // slice 2; follows 39).
    // 41: mute, send and strip lanes, and the lane table in the undo window
    // (ADR-0027 §9; follows 40).
    // 42: meters.reset, and state layout 8's loudness (ADR-0013 amendment of
    // 2026-11-03; follows 41).
    // 48: the session-model train; 52: the comping commands; 51: ADR-0048 VCAs and
    // folders; 59: ShiftRegions; 57: ADR-0052 clip groups, loops, sample edits.
    // 67: the session-model train union, renumbered after main took 66.
    // 49: mix.bounce, mix.bounce_cancel and EventKind::Bounce (ui.mixer.bounce;
    // follows 48, 43 to 48 being other PRs').
    // 56: track.freeze, track.commit, track.process_selection, track.unfreeze,
    // track.render_cancel, EventKind::Render and the playlist "freeze" key
    // (plugins.graph.freeze, plugins.offline; ADR-0051).
    // 61: mix.bounce's file=, rate=, dither= words (interchange.audio.export).
    // 62: Load's template prefix (daw.model.session_mgmt, ADR-0030 amendment).
    // 63: session.consolidate, session.consolidate_cancel and
    // EventKind::Consolidate (ADR-0031 §6; main reserved it as 43).
    // 65: plugin descriptor hints and PluginTelemetry (ADR-0057).
    // 66: the bundle's 61 to 63 land together on top of 65.
    // 68: Hello::input_count and output_count, SetBusPath (ADR-0060).
    // 69: SetInsertKey, the window insert's key_bus, PluginInfo::key_inputs (ADR-0058).
    // 71: EngineSettingsSet and EngineSettingsReport (ADR-0204; 70 is another PR's).
    // 73: plugin.editor.open and .close, EventKind::PluginEditor (ADR-0088).
    // 74: aux and Master insert chains, state layout 10 (ADR-0244).
    // 75: TrackMix::record_safe and track.toggle_record_safe (ADR-0245; 72 is another PR's).
    // 76: EngineSettings::record_folder, SettingsRefusal::RecordFolder (ADR-0204).
    // 77: SessionSettings::key and session.key (ADR-0247).
    // 78: audio.device.list and .select, EventKind::AudioDevices (ADR-0248).
    // 88: loop.preview.start and .stop, EventKind::LoopPreviewEnded (ADR-0260).
    // 92: engine.rate.switch (ADR-0270).
    // 94: mix.bounce source=, each=, file=mp3, vbr= (ADR-0263).
    // 95: PluginTelemetry spectrum and history, plugin.graph.watch (ADR-0272).
    // 96: RouteToHardware, SetBusPath width, Hello::output_names (ADR-0273).
    // 97: sync.ltc.set and EventKind::LtcSync (ADR-0124).
    // 98: track.combine_stereo and track.split_mono (ADR-0279).
    // 99: overlapping groups (ADR-0287).
    // 100: session.consolidate tracks= (ADR-0288).
    // 101: devices.*, EventKind::DeviceSet, TrackMix input_unit (ADR-0289).
    // 102: DeviceSet unassigned and lost lines (ADR-0289 amendment).
    // 104: EventKind::MissingMedia and RelinkSource (ADR-0301).
    // 105: Load restore_autosave, DiscardAutosave, autosave_keep (ADR-0303).
    // 106: mix.plan.propose, mix.features, mix.plan.apply (ADR-0307).
    // 109: BounceState::FinishedWithDropouts and the bounce report (ADR-0306).
    // 110: the agent session and EventKind::AgentAudit/AgentState (ADR-0337).
    // 111: agent.command and AgentBegin.profile (ADR-0341).
    // 112: about.get and the capability "about" (ADR-0343).
    // 113: plugin.file.set/get and PluginLayoutKind::BandTrim (ADR-0345).
    // 114: mix_space notes and A/B (ADR-0347).
    // 115: AgentCommand target and destructive ops (ADR-0348).
    // 116: mix.refx.register (ADR-0349).
    // 117: four telemetry curves per plug-in (ADR-0352).
    // 118: operation SetPlaylistRegions (ADR-0353).
    // 120: loudness.monitor.source/reset and state layout 14 (ADR-0354).
    // 123: TrackMix::filters and track.hpf/lpf.toggle (ADR-0371).
    // 124: volume lanes are offsets, VolumeTrim refused (ADR-0373).
    // 125: agent Full by default, the commit's removed list (ADR-0380).
    // 126: EventKind::InterfaceCommand, the agent's relayed views (ADR-0380 U2).
    // 128: finisher.status and finisher.learn (ADR-0356 section 15).
    // 129: latency.report (plan engine.bounce_realtime_lead B1).
    // 135: balance.analysis.set/reset and BalanceSpectra (ADR-0419).
    CHECK(kProtocolVersion == 135);
    // Layout 6: kTransportRecordReady. Layout 5: "Locating…", the bus peaks
    // and the playback misses (ADR-0009 update of 2026-11-01).
    // Layout 8: the meters' loudness and kNonfinitePeak. Layout 9: the touch
    // counts (ADR-0012 amendment of 2026-11-15).
    // Layout 10: the aux returns and the Master's chain (ADR-0244).
    // Layout 11: the device set's interfaces (ADR-0289).
    CHECK(kStateLayoutVersion >= 11);
    Hello engine;
    engine.protocol_version = kProtocolVersion;
    engine.state_layout_version = kStateLayoutVersion;
    wire::encode(engine, bytes);
    CHECK(wire::decode_hello_versions(bytes, pv, lv, error));
    const std::string v17 = wire::version_mismatch(pv, lv, 17, kStateLayoutVersion);
    CHECK(mentions(v17, "the engine speaks control protocol version 135 and this interface "
                        "speaks version 17"));
    CHECK(mentions(v17, "same build"));
    // Bounce and Consolidate are the first two kinds past Latency, which a
    // version-42 decoder refuses by range.
    CHECK(static_cast<uint32_t>(EventKind::Consolidate) ==
          static_cast<uint32_t>(EventKind::Bounce) + 1);
    CHECK(static_cast<uint32_t>(EventKind::Bounce) ==
          static_cast<uint32_t>(EventKind::Latency) + 1);
    // And this interface refuses a version-17 engine the same way.
    CHECK(mentions(wire::version_mismatch(17, kStateLayoutVersion),
                   "the engine speaks control protocol version 17 and this interface "
                   "speaks version 135"));
    // A protocol 98 replica would refuse an overlapping SetGroup, or expand a
    // move through one group only (ADR-0287): it is refused at connect time.
    CHECK(mentions(wire::version_mismatch(98, kStateLayoutVersion),
                   "the engine speaks control protocol version 98 and this interface "
                   "speaks version 135"));
    // A protocol 100 peer would refuse a DeviceSet event as an unknown kind
    // (ADR-0289): it is refused at connect time.
    CHECK(mentions(wire::version_mismatch(100, kStateLayoutVersion),
                   "the engine speaks control protocol version 100 and this interface "
                   "speaks version 135"));
    // A protocol 102 peer would refuse a MissingMedia event and RelinkSource
    // as unknown kinds (ADR-0301): it is refused at connect time.
    CHECK(mentions(wire::version_mismatch(102, kStateLayoutVersion),
                   "the engine speaks control protocol version 102 and this interface "
                   "speaks version 135"));
    CHECK(wire::version_mismatch(kProtocolVersion, kStateLayoutVersion).empty());
}

// Protocol 49: a Bounce event carries the fraction in `frame`, the frames in
// `insert`, the state in `flags`; a state this version does not define is
// refused. The commands are in the catalog and are the engine's.
void bounce_event() {
    EngineEvent e;
    e.kind = EventKind::Bounce;
    e.insert = 96000;
    e.frame = 250;
    e.flags = static_cast<uint32_t>(BounceState::Failed);
    e.text = "stop recording before bouncing";
    std::string bytes, error;
    wire::encode(e, bytes);
    EngineEvent back;
    CHECK(wire::decode(bytes, back, error));
    CHECK(back.kind == EventKind::Bounce && back.insert == 96000 && back.frame == 250 &&
          back.flags == e.flags && back.text == e.text);
    e.flags = kLastBounceState + 1;
    wire::encode(e, bytes);
    CHECK(!wire::decode(bytes, back, error) && mentions(error, "bounce"));
    CHECK(find_command("mix.bounce") != nullptr && is_engine_command("mix.bounce"));
    CHECK(find_command("mix.bounce_cancel") != nullptr);
}

// Protocol 63: a Consolidate event carries the track in `insert`, the
// progress in `frame` (thousandths), the state in `flags`; a state this
// version does not define is refused.
// Protocol 100 (ADR-0288): tracks= puts the first track in track/playlist
// and the rest in extra; a one-track argument keeps extra empty and its form.
void consolidate_batch_argument() {
    std::string error;
    ConsolidateArgument a;
    a.track = 3;
    a.start = 10;
    a.end = 20;
    a.name = "Verse";
    a.extra = {{5, 9}, {7, 0}};
    const std::string text = format_consolidate_argument(a);
    CHECK(text == "tracks=3,5:9,7 start=10 end=20 name=Verse");
    ConsolidateArgument b;
    CHECK(parse_consolidate_argument(text, b, error));
    CHECK(b.track == 3 && b.playlist == 0 && b.start == 10 && b.end == 20 && b.name == "Verse" &&
          b.extra.size() == 2 && b.extra[0].track == 5 && b.extra[0].playlist == 9 &&
          b.extra[1].track == 7 && b.extra[1].playlist == 0);
    CHECK(parse_consolidate_argument("start=0 tracks=4:2,6 end=5", b, error) && b.track == 4 &&
          b.playlist == 2 && b.extra.size() == 1);
    CHECK(parse_consolidate_argument("track=4 start=0 end=5", b, error) && b.extra.empty());
    a.extra.clear();
    a.playlist = 8;
    CHECK(format_consolidate_argument(a) == "track=3 start=10 end=20 playlist=8 name=Verse");

    for (const char* bad : {"tracks=3 start=0 end=5", "tracks=3,3 start=0 end=5",
                            "tracks=3,0 start=0 end=5", "tracks=3,x start=0 end=5",
                            "tracks=3,4: start=0 end=5", "tracks=3,,4 start=0 end=5",
                            "tracks= start=0 end=5", "tracks=3,4 track=3 start=0 end=5",
                            "tracks=3,4 playlist=2 start=0 end=5",
                            "tracks=3,4 tracks=5,6 start=0 end=5", "tracks=3,4 start=5 end=5",
                            "tracks=3:1,3:2 start=0 end=5"}) {
        error.clear();
        CHECK(!parse_consolidate_argument(bad, b, error) && !error.empty());
    }
    std::string many = "tracks=1";
    for (std::size_t i = 2; i <= kConsolidateMaxTracks; ++i) many += "," + std::to_string(i);
    CHECK(parse_consolidate_argument(many + " start=0 end=5", b, error) &&
          b.extra.size() == kConsolidateMaxTracks - 1);
    many += "," + std::to_string(kConsolidateMaxTracks + 1);
    error.clear();
    CHECK(!parse_consolidate_argument(many + " start=0 end=5", b, error) && !error.empty());
}

void consolidate_event() {
    EngineEvent e;
    e.kind = EventKind::Consolidate;
    e.insert = 7;
    e.frame = 250;
    e.flags = kConsolidateFailed;
    e.text = "stop recording before consolidating";
    std::string bytes, error;
    wire::encode(e, bytes);
    EngineEvent back;
    CHECK(wire::decode(bytes, back, error));
    CHECK(back.kind == EventKind::Consolidate && back.insert == 7 && back.frame == 250 &&
          back.flags == kConsolidateFailed && back.text == e.text);
    e.flags = kConsolidateCancelled + 1;
    wire::encode(e, bytes);
    CHECK(!wire::decode(bytes, back, error) && mentions(error, "consolidate"));

    // The argument round-trips, a name with spaces and "=" included, and the
    // forms that cannot be understood are refused with a reason.
    ConsolidateArgument a;
    a.track = 12;
    a.playlist = 15;
    a.start = 48000;
    a.end = 96000;
    a.name = "Verse = comp 2";
    ConsolidateArgument b;
    CHECK(parse_consolidate_argument(format_consolidate_argument(a), b, error));
    CHECK(b.track == 12 && b.playlist == 15 && b.start == 48000 && b.end == 96000 &&
          b.name == a.name);
    CHECK(parse_consolidate_argument("end=9 start=3 track=1", b, error) && b.playlist == 0 &&
          b.name.empty());
    for (const char* bad : {"", "track=1 start=0", "track=1 start=0 end=0", "track=1 start=-1 end=5",
                            "track=0 start=0 end=5", "track=x start=0 end=5",
                            "track=1 track=2 start=0 end=5", "track=1 start=0 end=5 colour=3",
                            "track=1 start=0 end=5 junk"}) {
        error.clear();
        CHECK(!parse_consolidate_argument(bad, b, error) && !error.empty());
    }
    consolidate_batch_argument();
}

// Protocol 56: a Render event carries the fraction in `frame`, the track in
// `insert`, the state in `flags`; a state this version does not define is
// refused. The commands are in the catalog and are the engine's.
void render_event() {
    CHECK(static_cast<uint32_t>(EventKind::Render) == 10);
    EngineEvent e;
    e.kind = EventKind::Render;
    e.insert = 7;
    e.frame = 250;
    e.flags = static_cast<uint32_t>(RenderState::Failed);
    e.text = "Vox has no active plug-in insert";
    std::string bytes, error;
    wire::encode(e, bytes);
    EngineEvent back;
    CHECK(wire::decode(bytes, back, error));
    CHECK(back.kind == EventKind::Render && back.insert == 7 && back.frame == 250 &&
          back.flags == e.flags && back.text == e.text);
    e.flags = static_cast<uint32_t>(RenderState::Cancelled) + 1;
    wire::encode(e, bytes);
    CHECK(!wire::decode(bytes, back, error) && mentions(error, "render"));
    for (const char* id : {"track.freeze", "track.commit", "track.process_selection",
                           "track.unfreeze", "track.render_cancel"}) {
        CHECK(find_command(id) != nullptr && is_engine_command(id));
    }
}

void domains() {
    // The ids are the contract with every keymap: none may change here.
    CHECK(find_command("transport.toggle_record") != nullptr);
    CHECK(find_command("app.quit") != nullptr);
    for (const auto& spec : command_catalog()) {
        const std::string id = spec.id;
        const bool interface = id.rfind("tool.", 0) == 0 || id.rfind("zoom.", 0) == 0 ||
                               id.rfind("edit.mode.", 0) == 0 || id.rfind("focus.", 0) == 0 ||
                               id.rfind("tempo.", 0) == 0 ||
                               id == "app.quit" || id == "automation.thin" ||
                               id == "automation.write_selection" || id == "automation.snapshot" ||
                               id == "automation.dip" || id == "automation.dip.repeat" ||
                               id == "automation.clear_lane" || id == "automation.clear_track" ||
                               id == "edit.move_range_down" || id == "edit.move_range_up" ||
                               id == "edit.copy_range_down" || id == "edit.copy_range_up" ||
                               id == "automation.lane_zoom_in" || id == "automation.lane_zoom_out" ||
                               id == "automation.lane_fit" ||
                               id == "window.event_list" ||
                               id == "track.height" || id.rfind("track.height_", 0) == 0 ||
                               id == "track.hide" ||
                               id == "track.show_all" || id == "window.tracks_list" || id == "window.groups_list" ||
                               id == "automation.toggle_follows_edit" ||
                               id == "window.transport" ||
                               id == "window.undo_history" ||
                               id == "window.memory_locations" || id == "edit.sync_tracks" || id == "window.latency" || id == "window.preferences" ||
                               id == "window.bounce" || id == "window.drum_kits" || id == "window.step_sequencer" || id == "window.loops" ||
                               id == "window.configurations" || id == "window.config_store" ||
                               id == "window.config_recall" ||
                               id == "comp.toggle_lanes" || id == "comp.toggle_quick_swipe" ||
                               id == "app.save_as_template" || id == "app.new_from_template" ||
                               id == "session.import_audio" || id == "track.toggle_record_safe" ||
                               id == "track.hpf.toggle" || id == "track.lpf.toggle" ||
                               id == "track.hpf.set" || id == "track.lpf.set" ||
                               id == "track.polarity.toggle" || id == "track.trim" ||
                               id == "view.clip_gain_line" ||
                               id == "session.key" || id == "pitch.edit" ||
                               id == "session.remove_unused_audio" ||
                               id == "window.session_trash" || id == "edit.remove_unused_tracks" ||
                               id == "marker.recall" ||
                               id == "edit.cursor_next_clip_boundary" ||
                               id == "edit.cursor_prev_clip_boundary" ||
                               id.rfind("edit.extend_", 0) == 0 || id == "edit.toggle_snap" ||
                               id == "clip.warp" ||
                               id.rfind("slot.", 0) == 0;
        if (interface != (spec.domain == CommandDomain::Interface)) {
            std::fprintf(stderr, "FAIL %s is in the wrong domain\n", spec.id);
            ++failures;
        }
        CHECK(is_engine_command(id) == !interface);
    }
    CHECK(!is_engine_command("no.such.command"));
}

// The bytes a frame header holds, for building bad frames by hand.
std::string header(uint32_t total, uint32_t offset) {
    std::string h;
    for (int i = 0; i < 4; ++i) h.push_back(static_cast<char>((total >> (8 * i)) & 0xFF));
    for (int i = 0; i < 4; ++i) h.push_back(static_cast<char>((offset >> (8 * i)) & 0xFF));
    return h;
}

// A Snapshot of a large session is far over what one AF_UNIX datagram can
// carry (EMSGSIZE above the socket's send buffer, about 208 KiB by
// default), so every message crosses as frames of at most kMaxFrameBytes
// and is reassembled whole on the other side.
void frames_carry_large_messages() {
    std::string error;
    ModelUpdate u;
    u.kind = ModelUpdateKind::Snapshot;
    u.revision = 7;
    u.undo_floor = 3;
    u.next_id = 1000;
    u.bytes.resize(3 * 1024 * 1024 + 17);
    for (std::size_t i = 0; i < u.bytes.size(); ++i) {
        u.bytes[i] = static_cast<char>((i * 131) & 0xFF);
    }
    std::string message;
    wire::encode(u, message);
    std::vector<std::string> frames;
    CHECK(wire::split_frames(message, frames, error));
    CHECK(frames.size() > 1);
    std::size_t carried = 0;
    for (const std::string& f : frames) {
        CHECK(f.size() <= wire::kMaxFrameBytes);
        carried += f.size() - wire::kFrameHeaderBytes;
    }
    CHECK(carried == message.size());

    wire::Reassembler r;
    std::string whole;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const auto got = r.add(frames[i], whole, error);
        CHECK(got == (i + 1 < frames.size() ? wire::Reassembler::Result::Partial
                                            : wire::Reassembler::Result::Complete));
        CHECK(i + 1 == frames.size() || !r.idle());
    }
    CHECK(r.idle());
    CHECK(whole == message);
    ModelUpdate back;
    CHECK(wire::decode(whole, back, error));
    CHECK(back.bytes == u.bytes && back.revision == 7 && back.undo_floor == 3);

    // A small message is one frame.
    CommandRequest c;
    c.command = "transport.record";
    wire::encode(c, message);
    frames.clear();
    CHECK(wire::split_frames(message, frames, error));
    CHECK(frames.size() == 1);
    CHECK(r.add(frames[0], whole, error) == wire::Reassembler::Result::Complete);
    CHECK(whole == message);

    // Exactly one frame's worth, and one byte more.
    const std::size_t room = wire::kMaxFrameBytes - wire::kFrameHeaderBytes;
    frames.clear();
    CHECK(wire::split_frames(std::string(room, 'a'), frames, error) && frames.size() == 1);
    frames.clear();
    CHECK(wire::split_frames(std::string(room + 1, 'a'), frames, error) && frames.size() == 2);

    // Nothing to send, or more than any receiver holds, is refused.
    frames.clear();
    CHECK(!wire::split_frames("", frames, error) && frames.empty());
    CHECK(!wire::split_frames(std::string(wire::kMaxMessageBytes + 1, 'a'), frames, error));
    CHECK(frames.empty());
    CHECK(mentions(error, "cap"));
}

// Reassembly trusts nothing: a frame out of place, a length past the cap,
// a message that changes size, a frame too big for a datagram. Each is an
// error with a reason, leaves nothing half-held, and the next message
// reassembles cleanly. After M7 the socket is closed on an error.
void frames_refuse_what_is_out_of_place() {
    std::string error, whole;
    const auto refused = [&](std::vector<std::string> frames, const char* why) {
        wire::Reassembler r;
        wire::Reassembler::Result got = wire::Reassembler::Result::Partial;
        for (const std::string& f : frames) {
            got = r.add(f, whole, error);
            if (got != wire::Reassembler::Result::Partial) break;
        }
        bool ok = got == wire::Reassembler::Result::Error && r.idle() && mentions(error, why);
        // Recovers: a good message right after.
        std::vector<std::string> good;
        std::string e2;
        ok = wire::split_frames("x", good, e2) && ok;
        ok = r.add(good[0], whole, e2) == wire::Reassembler::Result::Complete && whole == "x" && ok;
        return ok;
    };
    CHECK(refused({"abc"}, "shorter than"));
    CHECK(refused({header(0, 0)}, "empty"));
    CHECK(refused({header(10, 0)}, "carries nothing"));
    CHECK(refused({header(static_cast<uint32_t>(wire::kMaxMessageBytes + 1), 0) + "a"}, "cap"));
    CHECK(refused({header(10, 4) + "abcd"}, "offset 4"));
    CHECK(refused({header(10, 0) + "abcd", header(10, 6) + "ef"}, "offset 6"));
    CHECK(refused({header(10, 0) + "abcd", header(12, 4) + "ef"}, "12 bytes"));
    CHECK(refused({header(4, 0) + "abcdef"}, "past"));
    CHECK(refused({header(10, 0) + "abcd", header(10, 4) + "efghijk"}, "past"));
    CHECK(refused({header(10, 0) + std::string(wire::kMaxFrameBytes, 'a')}, "frame of"));
    // A second message starting before the first ended.
    CHECK(refused({header(10, 0) + "abcd", header(3, 0) + "xyz"}, "offset 0"));
}

PluginCatalog sample_catalog() {
    PluginCatalog c;
    c.generation = 0x1122334455667788ull;
    c.plugins.resize(2);
    PluginInfo& a = c.plugins[0];
    a.format = PluginFormat::Lv2;
    a.id = "http://gareus.org/oss/lv2/dpl#mono";
    a.name = "x42-dpl \xC3\xA9";
    a.vendor = "x42";
    a.version = "0.9.2";
    a.categories = {"Dynamics", "Limiter"};
    a.inputs = a.outputs = 1;
    a.has_editor = true;
    PluginParam q;
    q.index = 0;
    q.key = "threshold";
    q.name = "Threshold";
    q.min = -10.0f;
    q.max = 0.0f;
    q.default_value = -1.0f;
    q.flags = kParamAutomatable | kParamLogarithmic;
    q.unit = "dB";
    a.params.push_back(q);
    q.index = 1;
    q.key = "enable";
    q.flags = kParamToggle | kParamPastCap;
    q.min = 0.0f;
    q.max = 1.0f;
    q.default_value = 1.0f;
    q.unit.clear();
    q.steps = 2;
    a.params.push_back(q);
    q.index = 2;
    q.key = "mode";
    q.flags = kParamEnum;
    q.max = 2.0f;
    q.default_value = 0.0f;
    q.steps = 3;
    q.labels = {"Peak", "RMS", "True peak"};
    a.params.push_back(q);
    PluginInfo& b = c.plugins[1];
    b.format = PluginFormat::Vst3;
    b.id = "565354436F6D703A6C73702D636F6D70";
    b.inputs = 2;
    b.outputs = 2;
    b.usable = false;
    b.refusal = "the scan timed out";
    b.bridge = PluginBridge::Yabridge;
    return c;
}

// Protocol 3 (ADR-0012 §8): the plugin messages, and the one inbox decoder
// every EngineControl shares.
void plugin_messages() {
    std::string bytes, error;
    {
        PluginParameterChange c;
        c.seq = 41;
        c.insert = 0x00ABCDEF01234567ull;
        c.key = "4294967295";
        c.value = -0.75f;
        wire::encode(c, bytes);
        PluginParameterChange back;
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.seq == 41 && back.insert == c.insert && back.key == "4294967295" &&
              back.value == -0.75f);
        CHECK(!wire::decode(bytes + "x", back, error) && mentions(error, "left over"));
        // A key no plugin has: longer than any LV2 symbol or ParamID needs.
        c.key.assign(wire::kMaxParamKeyBytes + 1, 'k');
        wire::encode(c, bytes);
        CHECK(!wire::decode(bytes, back, error) && mentions(error, "over the cap"));
    }
    const PluginCatalog c = sample_catalog();
    CHECK(wire::encode(c, bytes, error));
    PluginCatalog back;
    CHECK(wire::decode(bytes, back, error));
    CHECK(back.generation == c.generation && back.plugins.size() == 2);
    const PluginInfo& a = back.plugins[0];
    CHECK(a.format == PluginFormat::Lv2 && a.id == c.plugins[0].id && a.name == c.plugins[0].name);
    CHECK(a.vendor == "x42" && a.version == "0.9.2" && a.inputs == 1 && a.outputs == 1);
    CHECK(a.usable && a.refusal.empty() && a.has_editor && a.params.size() == 3);
    CHECK(a.bridge == PluginBridge::None);
    CHECK(a.categories == c.plugins[0].categories);
    CHECK(a.params[0].key == "threshold" && a.params[0].min == -10.0f &&
          a.params[0].max == 0.0f && a.params[0].default_value == -1.0f &&
          a.params[0].flags == (kParamAutomatable | kParamLogarithmic));
    CHECK(a.params[0].unit == "dB" && a.params[0].steps == 0 && a.params[0].labels.empty());
    CHECK(a.params[1].index == 1 && a.params[1].flags == (kParamToggle | kParamPastCap));
    CHECK(a.params[1].steps == 2 && a.params[1].labels.empty());
    CHECK(a.params[2].steps == 3 && a.params[2].labels == c.plugins[0].params[2].labels);
    const PluginInfo& b = back.plugins[1];
    CHECK(b.format == PluginFormat::Vst3 && !b.usable && b.refusal == "the scan timed out");
    CHECK(!b.has_editor && b.params.empty() && b.inputs == 2 && b.categories.empty());
    // Protocol 14 (ADR-0017 Y2): which plugins run under Wine survives.
    CHECK(b.bridge == PluginBridge::Yabridge);

    // Each refusal names what is wrong, and leaves the output alone.
    const auto refused = [&](PluginCatalog bad, const char* says) {
        std::string enc, err;
        if (!wire::encode(bad, enc, err)) return mentions(err, says);
        PluginCatalog out;
        out.generation = 7;
        return !wire::decode(enc, out, err) && mentions(err, says) && out.generation == 7;
    };
    PluginCatalog bad = c;
    bad.plugins[0].params[1].index = 5;
    CHECK(refused(bad, "dense index 5"));
    bad = c;
    bad.plugins[0].params[0].min = std::numeric_limits<float>::quiet_NaN();
    CHECK(refused(bad, "range"));
    bad = c;
    bad.plugins[0].params[0].max = -20.0f;
    CHECK(refused(bad, "range"));
    bad = c;
    bad.plugins[0].params[0].default_value = 3.0f;
    CHECK(refused(bad, "default"));
    bad = c;
    bad.plugins[0].params[0].flags = 1u << 9;
    CHECK(refused(bad, "flags"));
    bad = c;
    bad.plugins[0].format = static_cast<PluginFormat>(2);
    CHECK(refused(bad, "enum value 2"));
    bad = c;
    bad.plugins[1].bridge = static_cast<PluginBridge>(2);
    CHECK(refused(bad, "enum value 2"));
    bad = c;
    bad.plugins.resize(wire::kMaxCatalogPlugins + 1);
    CHECK(refused(bad, "over the cap"));
    // Steps and labels that cannot be drawn as a choice.
    bad = c;
    bad.plugins[0].params[2].steps = 1;
    bad.plugins[0].params[2].labels.resize(1);
    CHECK(refused(bad, "1 step"));
    bad = c;
    bad.plugins[0].params[2].labels.pop_back();
    CHECK(refused(bad, "2 labels for 3 steps"));
    bad = c;
    bad.plugins[0].params[0].labels = {"a"};
    CHECK(refused(bad, "1 labels for 0 steps"));
    bad = c;
    bad.plugins[0].params[2].steps = static_cast<uint32_t>(wire::kMaxParamLabels + 1);
    bad.plugins[0].params[2].labels.resize(wire::kMaxParamLabels + 1);
    CHECK(refused(bad, "over the cap"));
    bad = c;
    bad.plugins[0].categories.resize(wire::kMaxPluginCategories + 1);
    CHECK(refused(bad, "over the cap"));
    // A flag byte that is neither 0 nor 1. `usable` follows the outputs:
    // type, generation, count, format, four strings, categories (a count),
    // inputs, outputs, key_inputs (protocol 69).
    std::string enc;
    PluginCatalog one;
    one.plugins.resize(1);
    CHECK(wire::encode(one, enc, error));
    const std::size_t usable_at = 1 + 8 + 4 + 4 + 4 * 4 + 4 + 4 + 4 + 4;
    enc[usable_at] = 2;
    CHECK(!wire::decode(enc, back, error) && mentions(error, "a flag of 2"));
    // A count past the cap is refused before anything is reserved for it.
    enc.clear();
    CHECK(wire::encode(one, enc, error));
    enc[9] = '\xFF';
    enc[10] = '\xFF';
    CHECK(!wire::decode(enc, back, error) && mentions(error, "over the cap"));

    // decode_into: each message an engine sends lands in its list.
    Inbox inbox;
    CHECK(wire::encode(c, bytes, error) && wire::decode_into(bytes, inbox, error));
    CommandReply r;
    r.seq = 3;
    wire::encode(r, bytes);
    CHECK(wire::decode_into(bytes, inbox, error));
    EngineEvent e;
    e.kind = EventKind::PluginFault;
    e.insert = 9;
    e.text = "x42-dpl (slot J) crashed";
    wire::encode(e, bytes);
    CHECK(wire::decode_into(bytes, inbox, error));
    ModelUpdate m;
    m.revision = 4;
    wire::encode(m, bytes);
    CHECK(wire::decode_into(bytes, inbox, error));
    CHECK(inbox.catalogs.size() == 1 && inbox.catalogs[0].plugins.size() == 2);
    CHECK(inbox.replies.size() == 1 && inbox.replies[0].seq == 3);
    CHECK(inbox.events.size() == 1 && inbox.events[0].kind == EventKind::PluginFault &&
          inbox.events[0].insert == 9);
    CHECK(inbox.model.size() == 1 && inbox.model[0].revision == 4);
    // What a client sends is not for a client's inbox.
    PluginParameterChange pc;
    wire::encode(pc, bytes);
    CHECK(!wire::decode_into(bytes, inbox, error) && mentions(error, "not one an engine sends"));
    CHECK(!wire::decode_into("", inbox, error));
    inbox.clear();
    CHECK(inbox.catalogs.empty());
}

// Protocol 65 (ADR-0057): the descriptor's optional hints, the meters and
// curves a plugin publishes, and the telemetry message that carries values.
void plugin_telemetry_messages() {
    std::string bytes, error;
    // Absent hints are what a parameter was before protocol 65.
    {
        const PluginCatalog plain = sample_catalog();
        CHECK(wire::encode(plain, bytes, error));
        PluginCatalog back;
        CHECK(wire::decode(bytes, back, error));
        const PluginParam& q = back.plugins[0].params[0];
        CHECK(q.section.empty() && q.widget == static_cast<uint32_t>(PluginWidget::Auto) &&
              q.curve_source.empty());
        CHECK(back.plugins[0].meters.empty() && back.plugins[0].curves.empty());
    }
    PluginCatalog c = sample_catalog();
    PluginInfo& a = c.plugins[0];
    a.params[0].section = "Compressor";
    a.params[0].widget = static_cast<uint32_t>(PluginWidget::Fader);
    a.params[0].curve_source = "response";
    a.params[1].widget = static_cast<uint32_t>(PluginWidget::Switch);
    a.params[2].widget = static_cast<uint32_t>(PluginWidget::Choice);
    a.meters.push_back({0, "gr", "Gain reduction", "dB",
                        static_cast<uint32_t>(PluginMeterKind::GainReduction), 0.0f, 24.0f});
    a.meters.push_back({1, "in", "Input", "dB",
                        static_cast<uint32_t>(PluginMeterKind::InputLevel), -60.0f, 6.0f});
    a.curves.push_back({0, "response", "Response", "Hz", "dB", 128, true, 20.0f, 20000.0f,
                        -24.0f, 24.0f});
    {
        CHECK(wire::encode(c, bytes, error));
        PluginCatalog back;
        CHECK(wire::decode(bytes, back, error));
        const PluginInfo& b = back.plugins[0];
        CHECK(b.params[0].section == "Compressor" &&
              b.params[0].widget == static_cast<uint32_t>(PluginWidget::Fader) &&
              b.params[0].curve_source == "response");
        CHECK(b.params[1].widget == static_cast<uint32_t>(PluginWidget::Switch) &&
              b.params[2].widget == static_cast<uint32_t>(PluginWidget::Choice));
        CHECK(b.meters.size() == 2 && b.meters[0].id == "gr" && b.meters[0].unit == "dB" &&
              b.meters[0].kind == static_cast<uint32_t>(PluginMeterKind::GainReduction) &&
              b.meters[0].max == 24.0f && b.meters[1].slot == 1 && b.meters[1].min == -60.0f);
        CHECK(b.curves.size() == 1 && b.curves[0].id == "response" && b.curves[0].points == 128 &&
              b.curves[0].x_log && b.curves[0].x_min == 20.0f && b.curves[0].y_max == 24.0f);
    }
    // Each refusal names what is wrong and leaves the output alone.
    const auto refused = [&](PluginCatalog bad, const char* says) {
        std::string enc, err;
        if (!wire::encode(bad, enc, err)) return mentions(err, says);
        PluginCatalog out;
        out.generation = 7;
        return !wire::decode(enc, out, err) && mentions(err, says) && out.generation == 7;
    };
    PluginCatalog bad = c;
    bad.plugins[0].params[0].widget = 99;
    CHECK(refused(bad, "widget"));
    bad = c;
    bad.plugins[0].params[0].widget = static_cast<uint32_t>(PluginWidget::Switch);
    CHECK(refused(bad, "switch"));
    bad = c;
    bad.plugins[0].params[0].curve_source = "nothing";
    CHECK(refused(bad, "does not publish"));
    bad = c;
    bad.plugins[0].params[0].section.assign(wire::kMaxParamSectionBytes + 1, 's');
    CHECK(refused(bad, "section"));
    bad = c;
    bad.plugins[0].meters[1].slot = 4;
    CHECK(refused(bad, "slot 4"));
    bad = c;
    bad.plugins[0].meters[1].id = "gr";
    CHECK(refused(bad, "repeats"));
    bad = c;
    bad.plugins[0].meters[0].kind = 77;
    CHECK(refused(bad, "kind"));
    bad = c;
    bad.plugins[0].meters.assign(wire::kMaxPluginMeters + 1, a.meters[0]);
    CHECK(refused(bad, "meters"));
    bad = c;
    bad.plugins[0].curves[0].points = 1;
    CHECK(refused(bad, "points"));
    bad = c;
    bad.plugins[0].curves[0].points = wire::kMaxCurvePoints + 1;
    CHECK(refused(bad, "points"));
    bad = c;
    bad.plugins[0].curves[0].x_min = 0.0f;
    CHECK(refused(bad, "log axis"));

    PluginTelemetry t;
    t.insert = 0x00ABCDEF01234567ull;
    t.sequence = 12345;
    t.meter_mask = 0b101;
    t.meters = {-6.0f, 0.0f, 3.5f};
    t.curves = {std::vector<float>(128, 1.5f)};
    t.curves[0][127] = -2.0f;
    CHECK(wire::encode(t, bytes, error));
    PluginTelemetry back;
    CHECK(wire::decode(bytes, back, error));
    CHECK(back.insert == t.insert && back.sequence == 12345 && back.meter_mask == 0b101 &&
          back.meters == t.meters && back.curves == t.curves);
    Inbox inbox;
    CHECK(wire::decode_into(bytes, inbox, error));
    CHECK(inbox.telemetry.size() == 1 && inbox.telemetry[0].curves[0][127] == -2.0f);
    inbox.clear();
    CHECK(inbox.telemetry.empty());

    // What no engine sends is refused, and the output is left alone.
    const auto refuses = [&](PluginTelemetry m, const char* says) {
        std::string enc, err;
        if (!wire::encode(m, enc, err)) return mentions(err, says);
        PluginTelemetry out;
        out.sequence = 5;
        return !wire::decode(enc, out, err) && mentions(err, says) && out.sequence == 5;
    };
    PluginTelemetry m = t;
    m.meter_mask = 1u << 3;
    CHECK(refuses(m, "mask"));
    m = t;
    m.meters[1] = std::numeric_limits<float>::infinity();
    CHECK(refuses(m, "not finite"));
    m = t;
    m.curves[0][3] = std::numeric_limits<float>::quiet_NaN();
    CHECK(refuses(m, "not finite"));
    m = t;
    m.curves[0].resize(wire::kMaxCurvePoints + 1);
    CHECK(refuses(m, "over the cap"));
    m = t;
    m.meters.resize(wire::kMaxPluginMeters + 1);
    CHECK(refuses(m, "over the caps"));
    CHECK(wire::encode(t, bytes, error));
    CHECK(!wire::decode(bytes.substr(0, bytes.size() - 2), back, error));
    CHECK(!wire::decode(bytes + "x", back, error) && mentions(error, "left over"));

    // The throttle: a bounded rate, and nothing for a frame the client has.
    TelemetryThrottle th;
    const uint64_t step = TelemetryThrottle::kMinIntervalNs;
    CHECK(th.admit(1, 1, 0));
    CHECK(!th.admit(1, 1, step * 10));   // the same frame
    CHECK(!th.admit(1, 2, step - 1));    // too soon
    CHECK(th.admit(1, 2, step));
    CHECK(th.admit(2, 1, step));         // another insert has its own clock
    CHECK(th.admit(1, 1, step + 1));     // the sequence went back: a restart
    th.forget(1);
    CHECK(th.admit(1, 1, step + 2));
    CHECK(TelemetryThrottle::kMinIntervalNs * kTelemetryMaxHz <= 1000000000ull);
}

}  // namespace

int main() {
    round_trips();
    plugin_messages();
    plugin_telemetry_messages();
    refusals();
    version_check();
    bounce_event();
    consolidate_event();
    render_event();
    domains();
    frames_carry_large_messages();
    frames_refuse_what_is_out_of_place();
    if (failures) return EXIT_FAILURE;
    std::printf("api wire: ok\n");
    return EXIT_SUCCESS;
}
