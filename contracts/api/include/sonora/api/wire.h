// SPDX-License-Identifier: GPL-3.0-or-later
//
// The wire codec: every message in messages.h to bytes and back.
//
// A message is a type byte, then the fields in declaration order. Integers are little-endian whatever the
// host; a string is a u32 length and its bytes. Decoding never trusts its
// input: a short buffer, trailing bytes, a length past the cap, an enum
// value this version does not know, or the wrong type byte is an error with
// a reason, never a crash and never a partial message.
//
// A message crosses the transport as one or more frames (below), never as
// one datagram: M7's AF_UNIX SOCK_SEQPACKET socket refuses a datagram larger
// than its send buffer with EMSGSIZE, and a session's Snapshot is larger.
//
// Not on the audio thread: everything here allocates.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "sonora/api/messages.h"
#include "sonora/api/state_block.h"

namespace sonora::api::wire {

enum class Type : uint8_t {
    Hello = 1,
    CommandRequest = 2,
    ParameterChange = 3,
    ModelRequest = 4,
    CommandReply = 5,
    EngineEvent = 6,
    ModelUpdate = 7,
    PluginParameterChange = 8,   // protocol 3
    PluginCatalog = 9,           // protocol 3
    PluginTelemetry = 10,        // protocol 65
    EngineSettingsSet = 11,      // protocol 71
    EngineSettingsReport = 12,   // protocol 71
    BalanceSpectra = 13,         // protocol 135
};

// A message's text fields; a session snapshot gets the larger cap.
constexpr std::size_t kMaxText = std::size_t{64} << 10;
constexpr std::size_t kMaxModelBytes = std::size_t{64} << 20;
// One part of a Snapshot or a Load in parts (ADR-0015 §4): common/model's
// kMaxChunkPartBytes, which this module may not see. A part is a message
// like any other, so the 64 MiB cap still bounds what a peer can send.
constexpr std::size_t kMaxPartBytes = std::size_t{16} << 20;
constexpr std::size_t kMaxListEntries = 4096;
// A catalog's plugins, and one plugin's parameters: the chain cap of
// ADR-0012 §5.1, which no one insert can pass either.
constexpr std::size_t kMaxCatalogPlugins = 4096;
constexpr std::size_t kMaxPluginParams = 8192;
// An enum parameter's labels, and a plugin's categories: far past any
// plugin's, short of a list that would make a catalog unreadable.
constexpr std::size_t kMaxParamLabels = 4096;
constexpr std::size_t kMaxPluginCategories = 16;
// A parameter key: an LV2 port symbol or a VST3 ParamID in decimal (ten
// digits). No real one comes near it.
constexpr std::size_t kMaxParamKeyBytes = 256;
// ADR-0057: a parameter's section, and what a plugin publishes. The meter and
// curve counts are the telemetry region's (contracts/plugin/telemetry.h),
// restated because this module may not include it.
constexpr std::size_t kMaxParamSectionBytes = 64;
constexpr std::size_t kMaxPluginMeters = 16;  // protocol 136 (ADR-0396 section 7)
constexpr std::size_t kMaxPluginCurves = 4;  // protocol 117 (ADR-0352)
constexpr std::size_t kMaxCurvePoints = 128;

// The type byte, or false for an empty buffer.
bool peek_type(std::string_view bytes, Type& out);

void encode(const Hello& m, std::string& out);
void encode(const CommandRequest& m, std::string& out);
void encode(const ParameterChange& m, std::string& out);
void encode(const ModelRequest& m, std::string& out);
void encode(const CommandReply& m, std::string& out);
void encode(const EngineEvent& m, std::string& out);
void encode(const ModelUpdate& m, std::string& out);
void encode(const PluginParameterChange& m, std::string& out);
// Refuses (false, `error`) a catalog past the caps above, which no receiver
// would take; nothing else in a catalog can fail to encode.
bool encode(const PluginCatalog& m, std::string& out, std::string& error);
// Refuses (false, `error`) more meters or curves than the region holds.
bool encode(const PluginTelemetry& m, std::string& out, std::string& error);

bool decode(std::string_view bytes, Hello& out, std::string& error);
bool decode(std::string_view bytes, CommandRequest& out, std::string& error);
bool decode(std::string_view bytes, ParameterChange& out, std::string& error);
bool decode(std::string_view bytes, ModelRequest& out, std::string& error);
bool decode(std::string_view bytes, CommandReply& out, std::string& error);
bool decode(std::string_view bytes, EngineEvent& out, std::string& error);
bool decode(std::string_view bytes, ModelUpdate& out, std::string& error);
bool decode(std::string_view bytes, PluginParameterChange& out, std::string& error);
// Also refuses a catalog that would mislead an interface: a dense index out
// of place, a non-finite or inverted range, a flag this version does not
// define, one step, labels that are not one per step.
bool decode(std::string_view bytes, PluginCatalog& out, std::string& error);
// Also refuses a mask naming a meter that is not there, a value that is not
// finite, a curve of more than kMaxCurvePoints points, a spectrum that is
// neither empty nor kSpectrumBins long, and a history past kGrHistoryPoints
// (plugin_telemetry_wire.cpp; protocol 95 for the last two).
bool decode(std::string_view bytes, PluginTelemetry& out, std::string& error);

// Protocol 71 (engine_settings_wire.cpp). The decoders check the shape only:
// a value out of range still decodes, so the engine can refuse it with a
// reason (validate()) instead of dropping the connection. They refuse a
// device id over kMaxDeviceIdBytes, a refusal code or pending flag this
// version does not define, and a report whose refusal and reason disagree
// (one without the other).
void encode(const EngineSettingsSet& m, std::string& out);
void encode(const EngineSettingsReport& m, std::string& out);
bool decode(std::string_view bytes, EngineSettingsSet& out, std::string& error);
bool decode(std::string_view bytes, EngineSettingsReport& out, std::string& error);

// Protocol 135 (balance_analysis_wire.cpp). Both refuse more sources than
// kMaxBalanceSources and a power that is negative or not finite; the decoder
// also refuses a state or a source kind this version does not know.
bool encode(const BalanceSpectra& m, std::string& out, std::string& error);
bool decode(std::string_view bytes, BalanceSpectra& out, std::string& error);

// A client's half: whatever the engine sends to a client (a reply, an
// event, a model update, a catalog), decoded and appended to the inbox.
// False, with `error`, for what does not decode or is not a message an
// engine sends; the inbox is then untouched. Every EngineControl shares it,
// so a message kind added later reaches all of them at once.
bool decode_into(std::string_view bytes, Inbox& inbox, std::string& error);

// Reads only the two version fields at the head of a Hello. They come first
// so that a client can name the mismatch even when everything after them
// changed shape in a newer engine.
bool decode_hello_versions(std::string_view bytes, uint32_t& protocol_version,
                           uint32_t& state_layout_version, std::string& error);

// The client's half of the version check, in words an operator can act on.
// Empty when the versions match. The first two are the engine's Hello's; the
// last two are this client's, and only a test of what an older client
// would say passes them.
std::string version_mismatch(uint32_t protocol_version, uint32_t state_layout_version,
                             uint32_t client_protocol_version = kProtocolVersion,
                             uint32_t client_state_layout_version = kStateLayoutVersion);

// --- ModelAction::Save's `op` -------------------------------------------------
//
// The session file's path, a NUL byte, then the session file's bytes: a path
// holds no NUL, so the first one ends it. The path is at most kMaxSavePath
// bytes and not empty; the bytes may be anything (the engine parses them).
constexpr std::size_t kMaxSavePath = 4096;
std::string encode_save(std::string_view file, std::string_view session);
bool decode_save(std::string_view op, std::string& file, std::string& session,
                 std::string& error);

// --- ModelAction::SaveAs's `op` (protocol 29) ----------------------------------
//
// As a save's, with the flags between: the path, a NUL, the kSaveAs* flags
// in decimal, a NUL, then the session file's bytes. Flags outside
// kSaveAsFlags are refused, so a later flag is never silently ignored.
std::string encode_save_as(std::string_view file, uint32_t flags, std::string_view session);
bool decode_save_as(std::string_view op, std::string& file, uint32_t& flags, std::string& session,
                    std::string& error);

// --- ModelAction::Load's `op` (protocol 16) ------------------------------------
//
// As a save's: the session file's path, a NUL byte, then what Load carried
// before 16 (a bundle, or encode_load_parts()'s bytes). The path may be
// empty, for a new session, or (protocol 20) name a folder with no session
// file, an unsaved recording; it is at most kMaxSavePath bytes. `load` views
// `op`, so it is valid only while `op` is.
std::string encode_load(std::string_view file, std::string_view load);
bool decode_load(std::string_view op, std::string& file, std::string_view& load,
                 std::string& error);

// --- frames ------------------------------------------------------------------
//
// One frame is one datagram: a u32 length of the whole message, a u32
// offset of this frame's bytes in it, then those bytes. A sender writes all
// of a message's frames, in order, before the next message's; SOCK_SEQPACKET
// keeps both the order and the boundaries, so a receiver reassembles one
// message at a time and never holds two.
//
// Frames rather than a memfd per large payload: the same code runs in
// process (InProcessEngine, FakeEngine) as across the socket, so it is
// exercised on every run, and no message brings a descriptor a receiver
// must remember to close.
//
// 64 KiB: under the default send buffer (net.core.wmem_default and
// wmem_max, 212992 bytes) with room for the kernel's per-datagram overhead,
// which counts against the buffer too.
constexpr std::size_t kMaxFrameBytes = std::size_t{64} << 10;
constexpr std::size_t kFrameHeaderBytes = 8;
// The most a receiver holds for one message: a Snapshot at kMaxModelBytes
// and its fixed fields, with room to spare. Checked against the first
// frame's header, before anything is held.
constexpr std::size_t kMaxMessageBytes = kMaxModelBytes + (std::size_t{1} << 20);

// Appends `message`'s frames to `frames`. Refuses an empty message and one
// over kMaxMessageBytes, which no receiver would take.
bool split_frames(std::string_view message, std::vector<std::string>& frames,
                  std::string& error);

class Reassembler {
public:
    enum class Result { Partial, Complete, Error };

    // Complete: `message` is the whole message. Error: the frame is out of
    // place (not where the message being reassembled goes on, a length over
    // the cap, a frame larger than one may be), `error` says how, and what
    // was held is dropped. The transport then closes the connection: a peer
    // that frames wrongly cannot be resynchronised.
    Result add(std::string_view frame, std::string& message, std::string& error);
    // No message half-received.
    bool idle() const { return expected_ == 0; }

private:
    Result fail(std::string& error, std::string why);

    std::string partial_;
    std::size_t expected_ = 0;
};

}  // namespace sonora::api::wire
