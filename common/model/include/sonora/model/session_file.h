// SPDX-License-Identifier: GPL-3.0-or-later
//
// The native session file (brain/specs/session-format.md): a Snapshot to
// canonical JSON bytes and back. No I/O: serialize() returns bytes and
// deserialize() takes them. Writing them durably is engine/control's job,
// through common/platform (ADR-0009 §5).
#pragma once

#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/model/sequence_file.h"

namespace sonora::model {

// The format version this program writes, and the newest it reads.
// 2: plugin inserts on tracks (ADR-0012 §6.2).
// 3: solo safe on tracks (BACKLOG Track 2 item 5).
// 4: the tempo map inside the bounds musical time needs (ADR-0014 §2,
//    brain/specs/midi.md §2.4); a version 3 map is brought inside them.
// 5: MIDI (ADR-0014 §3, midi.md §4): track kinds, MIDI playlists and
//    regions in ticks with their events inline, MIDI routing by port name,
//    midi_sources. A version 4 track is an audio track.
// 6: each MIDI sequence in its own file, "MIDI Sequences/<sha256>.msq",
//    and a region's "data" a reference to it (ADR-0015 §3). A version 5
//    file's inline sequences open as they were and move to files at the
//    first save, which keeps the version 5 file as its backup.
// 7: "session_id", which every take's Description carries, and
//    "left_takes", the take files the operator left unplaced. A version 6
//    session has no id until its first save in this version.
// 8: "transport.count_off_bars" (ADR-0020 §3).
// 9: "transport.loop_playback", the loop on switch apart from the range
//    (ADR-0016). A version 8 file with a loop range opens with it on.
// 10: "transport.loop_record", Pro Tools' Loop Record apart from Loop
//    Playback (ADR-0016). A version 9 file opens with it as loop playback.
// 11: "buses", the aux buses with their returns and sends, and "sends" on
//    every track with audio (ADR-0022). A version 10 file opens with none.
// 12: "output" on every track with audio and every bus, "solo" on every bus
//    (ADR-0024). A version 11 file opens with every strip on the Master.
// 13: "automation" (breakpoint lanes) and "automation_mode" on every track
//    with audio (ADR-0027). A version 12 file opens with no lanes, in read.
// 14: a lane may be a plugin parameter's, keyed by "insert" and "key"
//    (ADR-0027 §5, update of 2026-11-01). A version 13 file opens as it was.
// 15: "colour" on every track, and optionally on a region (ADR-0023, update
//    of 2026-11-02). A version 14 file opens with the colours its window
//    showed, each track's by its position.
// 16: a lane may be "volume_trim", a relative dB lane, and a track's
//    "automation_mode" "write_trim" (ADR-0027 §8 slice 5). A version 15
//    file opens unchanged.
// 17: an insert's "state" may name "files", the plugin files an LV2 state
//    saved under "Plugin Files/" (ADR-0029 slice 2). A version 16 file
//    opens unchanged: its states name none.
// 18: a lane may be "mute", "send_level" or "send_pan", the last two with
//    "send"; every bus and "monitor_bus" carry "automation" (ADR-0027 §9).
//    A version 17 file opens with none.
// 19: the session-model train, one version for three features. The session may
//    hold "groups" (ADR-0041), only when it has some; a region may carry
//    "gain_line", the points of its clip gain (source frame, dB; ADR-0042);
//    "transport.input_only", "transport.rolls_on", "transport.quick_punch" and
//    "track_punch" on every audio track (ADR-0043). A version 18 file opens
//    with no groups, no gain lines, Auto Input, the rolls on, no QuickPunch
//    and every track in the punch.
// 20 (ADR-0048): the session may hold "vcas" (each with its dB and mute) and
//    "folders", only when it has some. A version 19 file has none.
// 23 (ADR-0051): a playlist may carry "freeze", the record of Track Freeze
//    (the playlist it was made from, the inserts it made inactive). A version
//    22 file opens with none.
// 24 (clip groups and loops, ADR-0052; 21 to 23 are other work's): a region may
//    carry "clip_group" and "loop", only when it has them. A version 19 file
//    opens with no groups.
// 25 (ADR-0060, hardware output paths): an aux bus may carry "hardware", the
//    first of the pair of device outputs it plays on, only when it is a
//    path. A version 24 file opens with none.
// 26 (ADR-0058, side-chain keys): an insert may carry "key_bus", the aux bus
//    whose sum keys its side-chain input, only when it is keyed. A version 25
//    file opens with every insert unkeyed.
// 27 (ADR-0244, aux and Master inserts): an aux bus and "monitor_bus" may
//    carry "inserts", as a track's, only when they hold one. A version 26
//    file opens with none.
// 28 (ADR-0245, record safe): an audio track may carry
//    "record_safe": true, only when it is safe. An older file opens with no
//    track safe.
// 29 (ADR-0247, session key): the session may carry "key", "A minor", only
//    when it has one. An older file opens with no key.
// 30 (ADR-0273, direct hardware outputs): an output path's "hardware" may be
//    any output, and the bus may carry "hardware_width": 1 (omitted when 2)
//    and "implicit": true, only when it is a path. An older file opens as it
//    did; one that holds either key, or an odd "hardware", is refused.
// 31 (ADR-0287, overlapping groups): a track may be a member of more than one
//    group. Nothing else is written differently. A version 30 file opens as
//    it did; one that names a track in two groups is refused, as a reader of
//    that version would. A build of 30 or older refuses a version 31 file
//    whole, so it never mis-applies an overlap it cannot read.
// 32 (ADR-0289, two or more audio interfaces): an audio track may carry
//    "input_unit", the boot-stable unit key of the interface its "input"
//    channels are on, only when that is not the clock master. A version 31
//    file opens unchanged, every track on the master as before; one that
//    holds the key is refused. A build of 31 or older refuses a version 32
//    file whole, so it never records a track from the wrong interface.
// 33 (ADR-0355, the click strip): the session may carry "click", its fader
//    ("gain_db"), "mute" and hardware route ("hardware", "hardware_width"),
//    only when it is not the default. A version 32 file opens with the click
//    at 0 dB on the Master, as before; one that holds the key is refused.
// 34 is reserved for another change (open PR "colour plugins open at 4x");
//    a build of this one reads a 34 file as a 33.
// 35 (ADR-0371, strip filters): an audio track may carry "filters", its
//    high-pass and low-pass ({"hp": {"on", "hz", "slope"}, "lp": ..}), only
//    when not the default. An older file opens with both out; one that
//    holds the key is refused.
// 36 (ADR-0373): a Volume lane's points are an
//    offset in dB on the strip's fader, not an absolute level, and no lane is
//    "volume_trim". An older file's Volume lane becomes v - fader, with its
//    VolumeTrim lane summed in, so it plays as it did; a fader at -inf under
//    a lane is raised to the lane's loudest point (a held repair). A file at
//    36 that holds "volume_trim" is refused.
// 37 (ADR-0027 §10): every aux bus and the monitor bus carry
//    "automation_mode" (off, read, touch, latch or write; no trim mode). An
//    older file opens with each at "read", which is how it played; one that
//    already holds the key keeps it, checked as a current file's.
// 38 (bus colours and bus group members): an aux bus may carry "colour",
//    only when set, and a group's "members" may name an explicit aux bus. A
//    version 37 file opens unchanged; one that holds the colour key is
//    refused.
// 39 (ADR-0387, input trim and phase): an audio track may carry
//    "input_stage" ({"trim_db", "invert"}), only when not the default. An
//    older file opens at unity, not inverted; one that holds the key is
//    refused.
constexpr std::int64_t kFormatVersion = 39;

// The version a session file declares, read without migrating or checking
// anything else: what a saver needs to know whether the file it is about to
// replace must first be kept as a pre-migration backup
// (session-format.md, "Versioning"). False when the bytes are not a session
// file at all.
bool file_format_version(std::string_view bytes, std::int64_t& version);
// The save_generation a session file declares, read the same way: what an
// autosave needs to be offered over the file it was made after
// (session-format.md, "Autosave"). False when the bytes are not a session
// file or carry no such number.
bool file_save_generation(std::string_view bytes, std::uint64_t& generation);

struct WriteInfo {
    std::string written_by;          // "sonora-engine 0.2.0"; diagnostic only
    std::uint64_t save_generation = 0;
};

// Canonical: the same snapshot and WriteInfo always give the same bytes.
// Refuses a snapshot that breaks an invariant rather than write a file that
// would not load. The file names each sequence by its hash; `digests`, a
// saver's own, spares hashing again what an earlier save hashed. Writing
// the sequence files themselves, before this file, is the saver's
// (named_sequences(), sequence_file.h).
bool serialize(const Snapshot& s, const WriteInfo& info, std::string& out,
               std::string& error, SequenceDigests* digests = nullptr);

// One value the loader changed so that a file an older build wrote still
// opens. The opener shows each on its own, held until dismissed (ui/qt
// SessionModel::repairs), so the parts are kept apart rather than joined
// into a sentence a status line would elide.
struct Repair {
    std::string path;  // the key changed: "tempo[1].bpm"
    std::string was;   // as the file holds it: "2400.0 bpm"
    std::string now;   // as it opens: "1000 bpm"
    std::string why;   // why it could not open as it was
    // "tempo[1].bpm: 2400.0 bpm -> 1000 bpm (why)", for a log or a test.
    std::string text() const { return path + ": " + was + " -> " + now + " (" + why + ")"; }
};

// Where deserialize() reads the sequence files a session names. The model
// does no I/O: the opener reads them from the session folder, and a Load
// over the control socket from the bundle that carried them.
class SequenceSource {
public:
    virtual ~SequenceSource() = default;
    // `file` is relative to the session folder, "MIDI Sequences/<sha>.msq".
    // False, with `why`, when it is not there or cannot be read.
    virtual bool read(const std::string& file, std::string& bytes, std::string& why) = 0;
    // The sequence whose file has this hash, already verified and decoded
    // (a Load in parts), with the file's size; null when this source reads
    // files instead.
    virtual std::shared_ptr<const MidiSequence> decoded(const std::string& sha256,
                                                        std::uint64_t& bytes) {
        (void)sha256;
        (void)bytes;
        return nullptr;
    }
};

// A sequence file that was not there or did not verify at open (ADR-0015
// owner decision O2). Its regions opened silent, with their windows, and
// the file's reference kept for the next save.
struct MissingSequence {
    SequenceFileRef ref;
    std::string why;                    // "the file is not there", "its checksum does not match"
    std::vector<std::string> regions;   // key paths: "tracks[2].playlists[0].regions[1]"
    // The MIDI sources those regions came from: a take file to rebuild them
    // from, which the opener offers. Empty when none came from one.
    std::vector<Id> sources;
};

struct Loaded {
    Snapshot snapshot;               // revision 0, next_id = max(id) + 1
    std::string written_by;
    std::uint64_t save_generation = 0;
    std::int64_t file_version = 0;   // before migration
    // What the loader changed so that a file an older build wrote still
    // opens, for the opener to show. Empty for a file this build would
    // have written.
    std::vector<Repair> repairs;
    std::vector<MissingSequence> missing_sequences;
    // The hashes of the sequence files that were read and verified: what a
    // saver may take as already on disk (SequenceFileSet::wrote()).
    std::set<std::string> verified_sequences;
};

struct LoadError {
    std::string message;
    std::string path;    // "tracks[3].playlists[0].regions[12].length", or empty
    int line = 0;        // 0 when the problem has no single place in the text
    int column = 0;
    // "line 12, column 9: tracks[3].name: must be a string"
    std::string text() const;
};

// Strict: unknown, duplicate and missing keys, wrong types, out-of-range
// integers and every invariant are errors with a key path. A file whose
// version is newer than kFormatVersion is refused before anything else is
// read, naming both versions. An older one is migrated in memory first.
//
// Each sequence file is read once from `sequences`, however many regions
// share it, and checked against its reference: size, hash, a strict
// decode, counts. One that is not there or does not verify is a
// MissingSequence, never an error: the session opens. Without `sequences`
// every one is missing.
bool deserialize(std::string_view bytes, Loaded& out, LoadError& error,
                 SequenceSource* sequences = nullptr);

// A session file together with the sequence files it names, in one blob:
// what ModelAction::Load carries (protocol 8), because the engine reads no
// file of the interface's. A sequence whose file is missing travels as its
// reference alone, and opens missing on the other side too.
bool encode_session_bundle(const Snapshot& s, const WriteInfo& info, std::string& out,
                           std::string& error, SequenceDigests* digests = nullptr);
// Takes a bundle or a bare session file, which is a bundle that carries no
// sequence file: every file of format 5 or older is one.
bool decode_session_bundle(std::string_view bytes, Loaded& out, LoadError& error);

// A Load in parts (ADR-0015 §4, protocol 10). The sequences travel ahead as
// a chunk table in the Snapshot's own parts (encode_chunk_parts: "SWCP",
// whole chunks, at most `max_part_bytes` each), each sequence's chunks
// after the one before's, so a sequence file of any size crosses and only a
// chunk is bounded. `load` is what the Load carries: an index of how many
// chunks each sequence holds, then the bare session file. A missing
// sequence travels as its reference alone.
bool encode_load_parts(const Snapshot& s, const WriteInfo& info, std::string& load,
                       std::vector<std::string>& parts, std::string& error,
                       SequenceDigests* digests = nullptr,
                       std::size_t max_part_bytes = kMaxChunkPartBytes);
// Whether a Load's bytes are encode_load_parts()'s, not a bundle.
bool is_load_in_parts(std::string_view load);

// The engine's half: each part's chunks decoded and checked as the part
// arrives, so only one part's bytes are held, and the decoded chunks are
// bounded by the MIDI budget. open() rebuilds the sequences from them, then
// deserialize() reads them from here.
class LoadParts : public SequenceSource {
public:
    explicit LoadParts(std::uint64_t max_entries);
    // False, with `why`, for a part that does not decode or follow the one
    // before, or chunks past `max_entries` together; what earlier parts
    // brought is kept as it was.
    bool add(std::string_view part, std::string& why);
    // Takes the index off `load`, which must be encode_load_parts()'s, and
    // rebuilds, checks and hashes each sequence from its chunks, which must
    // be every chunk the parts brought. `session_file` is the rest, a view
    // into `load`.
    bool open(std::string_view load, std::string_view& session_file, std::string& why);
    bool read(const std::string& file, std::string& bytes, std::string& why) override;
    std::shared_ptr<const MidiSequence> decoded(const std::string& sha256,
                                                std::uint64_t& bytes) override;
    std::size_t chunks() const { return table_.size(); }
    std::size_t files() const { return files_.size(); }
    std::uint64_t entries() const { return entries_; }

private:
    struct File {
        std::uint64_t bytes = 0;
        std::shared_ptr<const MidiSequence> seq;
    };
    std::vector<std::shared_ptr<const MidiChunk>> table_;
    std::unordered_map<std::string, File> files_;   // by hash, once opened
    std::uint64_t entries_ = 0;
    std::uint64_t max_entries_;
};

}  // namespace sonora::model
