// SPDX-License-Identifier: GPL-3.0-or-later
//
// A plug-in's file slots from the interface (ADR-0345, protocol 113): the
// file a plug-in loads beside its parameters (a target curve, an impulse
// response), chosen by the operator in the plug-in's panel. Before this the
// only way to set a slot was a preset or a state load (ADR-0029).
//
//   Command  "plugin.file.set"  no target; argument encode_plugin_file_set()
//            ("plugin.file.set" text): the insert's model id, the slot id,
//            an absolute path, or an empty path for the plug-in's default.
//            Ok: the reply's message is encode_insert_info() of that insert
//            after the load, so the panel shows what is now loaded. Failed:
//            the argument does not decode, the insert or the slot is not
//            there, or the load failed; the message is the reason (the
//            plug-in's own words for a load), and the slot keeps what it
//            had. One undo step, like a state change; the file is copied
//            into the session and named by hash (ADR-0029 section 6), so it
//            is saved with the session.
//   Command  "plugin.file.get"  no target; argument: the insert's model id
//            in decimal. Ok: encode_insert_info() of it. Failed: not a
//            number, no such insert.
//   Capability "plugin.files" in Hello::capabilities. An engine without it
//            answers both UnknownCommand; the panel then hides the chooser.
//
// Both texts are line based, "key=value\n", the first line naming the
// text's format ("plugin.file.set=1", "insert.info=1") so a field can be
// added later without a protocol bump: a decoder ignores a key it does not
// know and refuses a known key twice or missing, a control byte or a value
// over its cap. A slot in insert.info is one "file=" line whose four fields
// are split by a tab: slot id, name, the extensions joined by ',', the
// path (empty: the default). No field may hold a control byte, so the tab
// cannot be part of one.
//
// The engine forwards a set to the insert's plug-in host as HostControl's
// SetFile (contracts/plugin/set_file.h, wire 7). Answered on the engine's
// control thread; nothing here is on the audio thread (it allocates).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace sonora::api {

inline constexpr const char* kCapabilityPluginFiles = "plugin.files";
inline constexpr const char* kCommandPluginFileSet = "plugin.file.set";
inline constexpr const char* kCommandPluginFileGet = "plugin.file.get";
inline constexpr uint32_t kPluginFileSetFormat = 1;
inline constexpr uint32_t kInsertInfoFormat = 1;

inline constexpr std::size_t kMaxFileSlots = 16;            // per insert
inline constexpr std::size_t kMaxFileSlotIdBytes = 64;      // "target", "ir"
inline constexpr std::size_t kMaxFileSlotNameBytes = 64;    // "Target curve"
inline constexpr std::size_t kMaxFileExtensions = 8;
inline constexpr std::size_t kMaxFileExtensionBytes = 16;   // "json", "wav"
inline constexpr std::size_t kMaxFilePathBytes = 4096;      // PATH_MAX
inline constexpr std::size_t kMaxPluginFilesTextBytes =
    std::size_t{1024} + kMaxFileSlots * (kMaxFilePathBytes + 512);

struct PluginFileSet {
    uint64_t insert = 0;   // the insert's model id, never 0
    std::string slot;      // a slot id the plug-in declares
    std::string path;      // absolute; empty: the plug-in's default

    bool operator==(const PluginFileSet& o) const {
        return insert == o.insert && slot == o.slot && path == o.path;
    }
};

// One slot a plug-in declares, and what it holds now.
struct PluginFileSlotInfo {
    std::string id;
    std::string name;                     // what the panel calls it
    std::vector<std::string> extensions;  // lower case, no dot; empty: any
    // The file it holds, as the operator chose it (absolute), or the
    // session's copy once saved; empty: the plug-in's default.
    std::string path;

    bool operator==(const PluginFileSlotInfo& o) const {
        return id == o.id && name == o.name && extensions == o.extensions && path == o.path;
    }
};

struct InsertInfo {
    uint64_t insert = 0;
    std::vector<PluginFileSlotInfo> files;  // at most kMaxFileSlots, no id twice

    bool operator==(const InsertInfo& o) const { return insert == o.insert && files == o.files; }
};

// True for "/x", "C:/x" and "C:\x": the engine never resolves a path
// against its own working directory.
bool is_absolute_file_path(std::string_view path);

// Fields are not checked by the encoders: validate first.
std::string encode_plugin_file_set(const PluginFileSet& m);
std::string encode_insert_info(const InsertInfo& info);

// Empty when every field may go on the wire; otherwise words naming the
// first that may not.
std::string validate_plugin_file_set(const PluginFileSet& m);
std::string validate_insert_info(const InsertInfo& info);

// The text back, or false with `why`: over kMaxPluginFilesTextBytes, a
// first line other than "<format key>=<n>" with n >= 1, a line without
// '=', a known key twice or missing, and whatever the validator refuses.
bool decode_plugin_file_set(std::string_view text, PluginFileSet& out, std::string& why);
bool decode_insert_info(std::string_view text, InsertInfo& out, std::string& why);

// True when `path`'s extension (after the last '.', compared lower case) is
// one of `slot.extensions`, or the slot names none.
bool file_fits_slot(const PluginFileSlotInfo& slot, std::string_view path);

}  // namespace sonora::api
