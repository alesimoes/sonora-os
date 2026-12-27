// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session document (brain/specs/timeline-model.md, ADR-0009).
//
// Never on the audio thread (ADR-0007 §2): these types allocate, share
// ownership and hold strings. The audio thread sees only the plan that
// engine/control builds from a Snapshot. Standard C++17 only (ADR-0008): no
// file, no clock, no thread.
//
// Everything reachable from a Snapshot is immutable once built. An edit
// builds a new EditState that shares every track and playlist it did not
// touch with the one before, which is what makes undo a pointer and lets a
// saver or a plan builder read a snapshot while the next edit is applied.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstddef>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "sonora/midi/notes.h"
#include "sonora/model/click_bus.h"
#include "sonora/model/session_key.h"
#include "sonora/model/input_stage.h"
#include "sonora/model/track_filters.h"

namespace sonora::model {

using Id = std::uint64_t;      // one counter for every object; 0 is "none"
using Frames = std::int64_t;   // samples at the session rate, never negative
// MIDI positions, lengths and offsets (ADR-0014 §2). The same type as
// Frames: what keeps the two apart is a playlist's Timebase, which apply()
// checks, not the compiler.
using Ticks = std::int64_t;

// Pro Tools' published internal resolution. What decides it is that a tick
// is shorter than a frame above 3 bpm at 48 kHz, so a recorded event comes
// back to its frame (midi.md §1).
constexpr Ticks kTicksPerQuarter = 960'000;

// Integers in the session file stay inside what jq, Python and JavaScript
// read exactly (session-format.md, "Numbers").
constexpr std::int64_t kMaxInteger = (std::int64_t{1} << 53) - 1;

enum class FadeShape : std::uint8_t { Linear, EqualPower, SCurve };
enum class Align : std::uint8_t { Centre, Pre, Post };
enum class AudioFormat : std::uint8_t { Int24, Float32 };
enum class SourceKind : std::uint8_t { Recorded, Imported };
enum class MonitorMode : std::uint8_t { Auto, Input, Off };
enum class Fps : std::uint8_t { F23_976, F24, F25, F29_97, F29_97df, F30 };
// Audio plays the track's own regions; Midi sends its regions to an
// external port; Instrument plays them through a hosted instrument
// (ADR-0014 §1).
enum class TrackKind : std::uint8_t { Audio, Midi, Instrument };
// A playlist's unit: frames for audio, ticks for MIDI. Every region
// operation that carries a position says which it means, so a sender that
// got it wrong is refused instead of moving a region by about 25 times.
enum class Timebase : std::uint8_t { Frames, Ticks };

struct SourceRef {
    Id source = 0;
    std::uint16_t channel = 0;
    bool operator==(const SourceRef& o) const {
        return source == o.source && channel == o.channel;
    }
};

struct Fade {
    Frames length = 0;
    FadeShape shape = FadeShape::Linear;
    bool operator==(const Fade& o) const {
        return length == o.length && shape == o.shape;
    }
};

// Every gain the document holds (track, bus, region), in dB. The audio
// thread multiplies by 10^(dB/20) with no check of its own, so the range is
// what keeps inf (and the NaN that inf times silence makes) and subnormals
// out of it: the ends are about 15.8 and 6.3e-8.
inline constexpr float kMinGainDb = -144.0f;
inline constexpr float kMaxGainDb = 24.0f;
// A Volume lane's offset range (ADR-0373): wide enough that every absolute
// lane a file older than 36 holds migrates exactly, whatever its fader. An
// offset that takes fader + offset to kMinGainDb or below is silence.
inline constexpr float kMinOffsetDb = kMinGainDb - kMaxGainDb;
inline constexpr float kMaxOffsetDb = kMaxGainDb - kMinGainDb;
// The monitor bus's pan law at centre, in dB: 0 (balance) down to this. A
// positive law is a negative exponent, which is inf at a hard pan.
inline constexpr float kMinPanLawDb = -12.0f;

// Colours (ADR-0023, update of 2026-11-02): an index into the interface's
// palette, never a display position, so a track keeps its colour when it
// moves. A new track takes one of the first kAutoColours by how many tracks
// the session already has, so tracks added in turn get what the window
// showed by display position before colours were stored.
inline constexpr std::uint8_t kColours = 16;
inline constexpr std::uint8_t kAutoColours = 8;
// A region's colour when it wears its track's, as Pro Tools' clips do until
// one is coloured on its own.
inline constexpr std::uint8_t kTrackColour = 0xFF;
// A bus the operator has not coloured.
inline constexpr std::uint8_t kNoBusColour = 0xFF;
inline constexpr std::uint8_t auto_colour(std::size_t display_index) {
    return static_cast<std::uint8_t>(display_index % kAutoColours);
}

// One point of a clip's gain line (Pro Tools' Clip Gain, Logic's region
// gain): `at` is a SOURCE frame, not a timeline one, so moving, trimming or
// splitting the region never has to rewrite the line. The gain between two
// points is linear in amplitude; before the first and after the last it is
// held. `db` is added to the region's gain_db.
struct GainPoint {
    Frames at = 0;
    float db = 0.0f;
    bool operator==(const GainPoint& o) const { return at == o.at && db == o.db; }
};
inline constexpr std::size_t kMaxGainPoints = 256;
// Empty when `line` is a valid gain line: strictly increasing, non-negative
// frames, finite dB within the gain range, at most kMaxGainPoints points.
std::string gain_line_problem(const std::vector<GainPoint>& line);

struct Region {
    Id id = 0;
    std::string name;
    std::uint8_t colour = kTrackColour;
    Frames position = 0;       // timeline frame of the region's first frame
    Frames length = 0;         // > 0
    Frames source_offset = 0;  // the source frame that plays at `position`
    std::vector<SourceRef> channels;  // one per track channel
    float gain_db = 0.0f;
    // Strictly increasing `at`, at most kMaxGainPoints; empty is a flat clip.
    std::vector<GainPoint> gain_line;
    bool mute = false;
    Fade fade_in, fade_out;
    // Clip groups and loops (ADR-0052). Regions of one playlist that carry
    // the same non-zero `clip_group` move together. The group's id is the id
    // of one of its member regions, so none is reserved for it. `loop` is 0
    // for a region the operator made and k >= 1 for the k-th repeat Loop
    // Clip placed; a repeat always has a group.
    Id clip_group = 0;
    std::uint16_t loop = 0;

    Frames end() const { return position + length; }
    bool operator==(const Region& o) const;
};

// Joins two regions that butt on one playlist, drawing on each one's handle
// (session-format.md, "Crossfades"). Named by its two regions; it has no id.
struct Crossfade {
    Id left = 0;
    Id right = 0;
    Frames length = 0;
    Align align = Align::Centre;
    FadeShape shape = FadeShape::EqualPower;
    bool operator==(const Crossfade& o) const {
        return left == o.left && right == o.right && length == o.length &&
               align == o.align && shape == o.shape;
    }
};

// The span a crossfade covers either side of the cut: it runs over
// [cut - before, cut + after). An odd centred length puts the extra frame
// after the cut.
void crossfade_extent(const Crossfade& x, Frames& before, Frames& after);

struct SourcePool;

// What a crossfade at the cut between `left` and `right` may draw on: the
// source frames `right` has before its start (played before the cut) and
// `left` has past its end (played after it). 0 for a missing source.
void crossfade_handles(const Region& left, const Region& right, const SourcePool& pool,
                       Frames& before, Frames& after);

// The crossfade a gesture places on short handles (ADR-0021): x keeps its
// placement and is shortened until it needs at most `before` frames before
// the cut and `after` after it. A centred one with nothing on one side
// moves to the side that has material, as pre or post. False, x untouched,
// when no length fits. The model itself never shortens (ADR-0009, "Fail
// loudly").
bool fit_crossfade(Crossfade& x, Frames before, Frames after);

// A playlist made by Track Freeze (ADR-0051, session format 23): it holds the
// rendered audio of the playlist `from` through the inserts `inserts`, which
// the freeze made inactive. Unfreeze reactivates them and returns to `from`;
// Track Commit makes a playlist with no such record.
struct PlaylistFreeze {
    Id from = 0;
    std::vector<Id> inserts;   // in slot order, as they were when frozen
    bool operator==(const PlaylistFreeze& o) const {
        return from == o.from && inserts == o.inserts;
    }
};

struct Playlist {
    Id id = 0;
    std::string name;
    std::vector<Region> regions;         // sorted by position, never overlapping
    std::vector<Crossfade> crossfades;   // sorted by the left region's position
    std::optional<PlaylistFreeze> freeze;   // set only on a freeze's playlist
    bool operator==(const Playlist& o) const;
};

// --- MIDI regions (ADR-0014 §1, brain/specs/midi.md §3) --------------------

// The largest SysEx message a region stores, F0 to F7. Larger ones are not
// stored: import reports each one, never truncates it (midi.md §4.4).
inline constexpr std::size_t kMaxSysexBytes = 4096;

// A channel message other than a note on or off: status 0xA0 to 0xEF, data
// bytes 0 to 127, data2 0 for the two-byte messages (program change,
// channel pressure).
struct MidiEvent {
    Ticks tick = 0;
    std::uint8_t status = 0xB0;
    std::uint8_t data1 = 0;
    std::uint8_t data2 = 0;
    bool operator==(const MidiEvent& o) const {
        return tick == o.tick && status == o.status && data1 == o.data1 && data2 == o.data2;
    }
};

struct MidiSysEx {
    Ticks tick = 0;
    std::vector<std::uint8_t> bytes;   // the whole message, 0xF0 to 0xF7
    bool operator==(const MidiSysEx& o) const { return tick == o.tick && bytes == o.bytes; }
};

// A sequence's file beside the session, "MIDI Sequences/<sha256>.msq"
// (ADR-0015 §3): what a MIDI region's "data" key holds. Named by the hash
// of its bytes, so regions and saves that hold one sequence share one file.
struct SequenceFileRef {
    std::string file;     // midi_sequence_file(sha256)
    std::string sha256;   // 64 lower-case hex digits
    std::uint64_t bytes = 0;
    std::uint64_t notes = 0;
    std::uint64_t events = 0;
    std::uint64_t sysex = 0;
    bool operator==(const SequenceFileRef& o) const {
        return file == o.file && sha256 == o.sha256 && bytes == o.bytes && notes == o.notes &&
               events == o.events && sysex == o.sysex;
    }
};

// "MIDI Sequences/<sha256>.msq"
std::string midi_sequence_file(const std::string& sha256);

// A sequence's contents as three flat lists: what an operation, a sequence
// file and a format-5 session file carry, and what a MidiSequence is built
// from.
struct MidiLists {
    std::vector<midi::Note> notes;   // midi::sort_notes() order
    // By tick; at one tick in stored order, which is meaning (a bank
    // select before its program change).
    std::vector<MidiEvent> events;
    std::vector<MidiSysEx> sysex;    // by tick, at one tick in stored order
    std::uint64_t entries() const { return notes.size() + events.size() + sysex.size(); }
    bool empty() const { return entries() == 0; }
    bool operator==(const MidiLists& o) const {
        return notes == o.notes && events == o.events && sysex == o.sysex;
    }
};

// ADR-0015 §1: a chunk spans four quarter notes of data ticks, not bars, so
// a meter change never re-chunks.
inline constexpr Ticks kMidiChunkTicks = 4 * kTicksPerQuarter;
// The spine has two levels, a leaf per this many chunk indices. One level
// would charge a drag the whole spine, 40 bytes a chunk: 70.3 KiB for a
// 60-minute region at 120 bpm, past the 64 KiB at which ADR-0015
// Unverified 1 calls for a second level.
inline constexpr std::int64_t kMidiLeafChunks = 64;

// The chunk a data tick (a note's start) belongs to.
inline std::int64_t midi_chunk_of(Ticks tick) { return tick / kMidiChunkTicks; }

// What a sequence holds at data ticks [index * kMidiChunkTicks,
// (index + 1) * kMidiChunkTicks), in MidiLists' orders. Never empty inside a
// sequence: an empty chunk is absent. Immutable once shared, by undo steps
// and by the sequences an edit made from one another.
struct MidiChunk {
    std::int64_t index = 0;
    MidiLists data;
};

struct MidiSpineEntry {
    std::shared_ptr<const MidiChunk> chunk;
    // What the chunks before this one in its leaf hold.
    std::uint64_t notes = 0;
    std::uint64_t events = 0;
    std::uint64_t sysex = 0;
};

// The chunks whose index is in [index * kMidiLeafChunks, (index + 1) *
// kMidiLeafChunks), by index. Never empty inside a sequence.
struct MidiSpineLeaf {
    std::int64_t index = 0;
    std::vector<MidiSpineEntry> chunks;
    // What the whole leaf holds.
    std::uint64_t notes = 0;
    std::uint64_t events = 0;
    std::uint64_t sysex = 0;
};

struct MidiSpineNode {
    std::shared_ptr<const MidiSpineLeaf> leaf;
    // What the leaves before this one hold: an index maps to its chunk by
    // two binary searches.
    std::uint64_t notes = 0;
    std::uint64_t events = 0;
    std::uint64_t sysex = 0;
};

// What one region plays, in data ticks (ADR-0015 §1): a spine of canonical
// chunks. Immutable once a region holds it, and shared: by the regions a
// split, duplicate or paste makes, and by every snapshot that did not edit
// it. An edit shares every chunk and leaf it did not touch.
//
// The chunking is a function of the contents alone, never of the edits that
// led there, so the engine's apply and a replica's build the same chunks,
// and equal sequences have equal spines.
class MidiSequence {
public:
    // The notes, events or SysEx messages in order, read through the spine.
    // Random access is two binary searches; iteration walks the chunks.
    template <typename T>
    class List;

    MidiSequence() = default;
    // Each list in MidiLists' order; sequence_problem() of the lists says
    // whether they are. Elements are placed by the chunk of their tick,
    // keeping their order within a chunk.
    explicit MidiSequence(MidiLists lists);
    // From leaves that are canonical: by index, each leaf's chunks by index,
    // inside the leaf's span and none empty. False, with `why`, otherwise.
    static bool from_leaves(std::vector<std::shared_ptr<const MidiSpineLeaf>> leaves,
                            MidiSequence& out, std::string& why);
    // A leaf of `chunks`, which must be by index, in one leaf's span and none
    // empty. False, with `why`, otherwise.
    static bool make_leaf(std::vector<std::shared_ptr<const MidiChunk>> chunks,
                          std::shared_ptr<const MidiSpineLeaf>& out, std::string& why);
    // `base` with the chunks at the indices in `replace` (by index, no index
    // twice) replaced by those: an empty one removes the chunk there. Every
    // other chunk, and every leaf none of them falls in, is shared.
    static MidiSequence replaced(const MidiSequence& base,
                                 const std::vector<std::shared_ptr<const MidiChunk>>& replace);

    std::size_t note_count() const { return static_cast<std::size_t>(notes_); }
    std::size_t event_count() const { return static_cast<std::size_t>(events_); }
    std::size_t sysex_count() const { return static_cast<std::size_t>(sysex_); }
    // Notes, events and SysEx messages: what ADR-0015 §5's budget counts.
    std::uint64_t entries() const { return notes_ + events_ + sysex_; }
    bool empty() const { return entries() == 0; }

    List<midi::Note> notes() const;
    List<MidiEvent> events() const;
    List<MidiSysEx> sysex() const;
    // A flat copy.
    MidiLists lists() const;

    const std::vector<MidiSpineNode>& spine() const { return spine_; }
    // The chunk at `index`, or null.
    const MidiChunk* chunk_at(std::int64_t index) const;

    // Set when the file this sequence was saved in was missing or damaged at
    // open (ADR-0015 owner decision O2): the sequence is empty, its regions
    // are silent and not editable but keep their windows, and a save writes
    // this reference back unchanged so the file can still be restored
    // beside it.
    std::optional<SequenceFileRef> missing;

    bool operator==(const MidiSequence& o) const;

private:
    void count();

    std::vector<MidiSpineNode> spine_;
    std::uint64_t notes_ = 0;
    std::uint64_t events_ = 0;
    std::uint64_t sysex_ = 0;
};

namespace detail {

template <typename T>
struct ChunkList;
template <>
struct ChunkList<midi::Note> {
    static const std::vector<midi::Note>& of(const MidiChunk& c) { return c.data.notes; }
    template <typename N>
    static std::uint64_t before(const N& n) { return n.notes; }
};
template <>
struct ChunkList<MidiEvent> {
    static const std::vector<MidiEvent>& of(const MidiChunk& c) { return c.data.events; }
    template <typename N>
    static std::uint64_t before(const N& n) { return n.events; }
};
template <>
struct ChunkList<MidiSysEx> {
    static const std::vector<MidiSysEx>& of(const MidiChunk& c) { return c.data.sysex; }
    template <typename N>
    static std::uint64_t before(const N& n) { return n.sysex; }
};

}  // namespace detail

template <typename T>
class MidiSequence::List {
    using Of = detail::ChunkList<T>;

public:
    class iterator {
    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = T;
        using difference_type = std::ptrdiff_t;
        using pointer = const T*;
        using reference = const T&;

        iterator() = default;
        const T& operator*() const { return Of::of(*chunk())[e_]; }
        const T* operator->() const { return &**this; }
        iterator& operator++() {
            ++e_;
            settle();
            return *this;
        }
        iterator operator++(int) {
            iterator before = *this;
            ++*this;
            return before;
        }
        bool operator==(const iterator& o) const {
            return leaf_ == o.leaf_ && entry_ == o.entry_ && e_ == o.e_;
        }
        bool operator!=(const iterator& o) const { return !(*this == o); }

    private:
        friend class List;
        iterator(const std::vector<MidiSpineNode>* spine, std::size_t leaf)
            : spine_(spine), leaf_(leaf) {
            settle();
        }
        const MidiChunk* chunk() const {
            return (*spine_)[leaf_].leaf->chunks[entry_].chunk.get();
        }
        // Past the chunks that hold none of T, onto the next element or the end.
        void settle() {
            while (leaf_ < spine_->size()) {
                const MidiSpineLeaf& l = *(*spine_)[leaf_].leaf;
                if (entry_ < l.chunks.size()) {
                    if (e_ < Of::of(*l.chunks[entry_].chunk).size()) return;
                    ++entry_;
                    e_ = 0;
                    continue;
                }
                ++leaf_;
                entry_ = 0;
                e_ = 0;
            }
        }

        const std::vector<MidiSpineNode>* spine_ = nullptr;
        std::size_t leaf_ = 0;
        std::size_t entry_ = 0;
        std::size_t e_ = 0;
    };

    std::size_t size() const { return size_; }
    bool empty() const { return size_ == 0; }
    iterator begin() const { return iterator(spine_, 0); }
    iterator end() const { return iterator(spine_, spine_->size()); }
    const T& front() const { return (*this)[0]; }
    const T& back() const { return (*this)[size_ - 1]; }

    // `i` below size().
    const T& operator[](std::size_t i) const {
        const std::uint64_t at = i;
        // The first leaf, then chunk, whose elements reach past `at`.
        std::size_t lo = 0, hi = spine_->size();
        while (lo < hi) {
            const std::size_t mid = (lo + hi) / 2;
            const MidiSpineNode& n = (*spine_)[mid];
            if (Of::before(n) + Of::before(*n.leaf) > at) {
                hi = mid;
            } else {
                lo = mid + 1;
            }
        }
        const MidiSpineNode& node = (*spine_)[lo];
        const std::uint64_t in_leaf = at - Of::before(node);
        const std::vector<MidiSpineEntry>& cs = node.leaf->chunks;
        std::size_t a = 0, b = cs.size();
        while (a < b) {
            const std::size_t mid = (a + b) / 2;
            if (Of::before(cs[mid]) + Of::of(*cs[mid].chunk).size() > in_leaf) {
                b = mid;
            } else {
                a = mid + 1;
            }
        }
        return Of::of(*cs[a].chunk)[static_cast<std::size_t>(in_leaf - Of::before(cs[a]))];
    }

    std::vector<T> to_vector() const { return std::vector<T>(begin(), end()); }
    bool operator==(const std::vector<T>& v) const {
        return v.size() == size_ && std::equal(v.begin(), v.end(), begin());
    }
    bool operator!=(const std::vector<T>& v) const { return !(*this == v); }

private:
    friend class MidiSequence;
    List(const std::vector<MidiSpineNode>* spine, std::size_t size)
        : spine_(spine), size_(size) {}

    const std::vector<MidiSpineNode>* spine_;
    std::size_t size_;
};

inline MidiSequence::List<midi::Note> MidiSequence::notes() const {
    return List<midi::Note>(&spine_, note_count());
}
inline MidiSequence::List<MidiEvent> MidiSequence::events() const {
    return List<MidiEvent>(&spine_, event_count());
}
inline MidiSequence::List<MidiSysEx> MidiSequence::sysex() const {
    return List<MidiSysEx>(&spine_, sysex_count());
}

inline std::uint64_t midi_entries(const MidiSequence& s) { return s.entries(); }

// A window onto a sequence, as an audio region is onto its source. A note
// is heard if its start is in [offset, offset + length); notes outside stay
// in `data`, so an undone or dragged-back trim brings them back.
struct MidiRegion {
    Id id = 0;
    std::string name;
    std::uint8_t colour = kTrackColour;
    Ticks position = 0;   // timeline tick of the window's start
    Ticks length = 0;     // > 0
    Ticks offset = 0;     // the data tick shown at `position`
    bool mute = false;
    Id source = 0;        // the MIDI source it came from; 0 for none
    std::shared_ptr<const MidiSequence> data;   // never null

    Ticks end() const { return position + length; }
    bool operator==(const MidiRegion& o) const;
};

// The rules of Playlist, in ticks: sorted, never overlapping, overwrite on
// placement. No crossfades and no fades.
struct MidiPlaylist {
    Id id = 0;
    std::string name;
    std::vector<MidiRegion> regions;
    bool operator==(const MidiPlaylist& o) const {
        return id == o.id && name == o.name && regions == o.regions;
    }
};

// --- plugin inserts (ADR-0012 §6, session format version 2) ---------------

// Pro Tools' A to J: the most inserts one chain carries (ADR-0012 §2).
inline constexpr std::uint8_t kInsertSlots = 10;
// The chain cap of ADR-0012 §5.1, so one insert never holds more values
// than its chain can automate.
inline constexpr std::size_t kMaxInsertParams = 8192;

enum class PluginFormat : std::uint8_t { Lv2, Vst3 };

// `id` is the plugin's identity. `name` and `version` are what the scan said
// when the insert was made: shown when the plugin is missing, read by no
// logic.
struct PluginRef {
    PluginFormat format = PluginFormat::Lv2;
    std::string id;   // the LV2 plugin URI, or the VST3 class id as 32 upper-case hex digits
    std::string name;
    std::string version;
    bool operator==(const PluginRef& o) const {
        return format == o.format && id == o.id && name == o.name && version == o.version;
    }
};

// By stable key, never by port index or dense index: both change between
// plugin versions and scans.
struct ParamValue {
    std::string key;      // LV2 port symbol, or the VST3 ParamID in decimal
    float value = 0.0f;   // format-native (ADR-0012 §5.2): LV2 plain, VST3 normalised
    bool operator==(const ParamValue& o) const { return key == o.key && value == o.value; }
};

// The plugin's own state lives in a file beside the session, never inline:
// some run to megabytes, and the document crosses the control socket whole
// with every Snapshot.
// A file an LV2 state names (ADR-0029 §6, session format 17): saved by the
// plugin host into the session folder, content-addressed, never rewritten.
// `path` is plugin_files_path(sha256, basename), relative to the session
// folder: a received session is untrusted, so nothing absolute, no "..",
// one basename (plugin_file_problem).
struct PluginFileRef {
    std::string path;
    std::string sha256;   // 64 lower-case hex digits: the path's directory
    std::uint64_t bytes = 0;
    bool operator==(const PluginFileRef& o) const {
        return path == o.path && sha256 == o.sha256 && bytes == o.bytes;
    }
};

// What one state may name: the host's kMaxStateFiles.
constexpr std::size_t kMaxPluginFiles = 1024;
// The host's kMaxStateFileBytes and kMaxStateCopyBytes (contracts/plugin
// host_control.h), held here too: a received session is untrusted, and one
// naming 1,024 files of any size would have Save As copy all of them.
constexpr std::uint64_t kMaxPluginFileBytes = std::uint64_t{1} << 30;
constexpr std::uint64_t kMaxPluginFilesBytes = std::uint64_t{4} << 30;

struct StateRef {
    std::string file;     // plugin_state_file(sha256)
    std::string sha256;   // 64 lower-case hex digits
    std::uint64_t bytes = 0;
    std::vector<PluginFileRef> files;   // at most kMaxPluginFiles, no path twice
    bool operator==(const StateRef& o) const {
        return file == o.file && sha256 == o.sha256 && bytes == o.bytes && files == o.files;
    }
};

// "Plugin State/<sha256>.state": where a state file with this digest lives
// in the session folder.
std::string plugin_state_file(const std::string& sha256);

// "Plugin Files/<sha256>/<basename>", relative to the session folder.
std::string plugin_files_path(const std::string& sha256, const std::string& basename);
// Empty when `f` may be named by a session; else why not. The path is
// exactly plugin_files_path(f.sha256, basename) for one basename that is a
// single component: not empty, ".", "..", no '/', '\\', NUL or control
// byte, valid UTF-8, at most 255 bytes, and not a host's ".incoming-" tmp;
// `bytes` at most kMaxPluginFileBytes.
std::string plugin_file_problem(const PluginFileRef& f);
// Empty when one state may name all of `files` together: at most
// kMaxPluginFiles, no path twice, kMaxPluginFilesBytes at most in all.
// Each one's own rule is plugin_file_problem.
std::string plugin_files_problem(const std::vector<PluginFileRef>& files);

// Which plugin sits in which slot, and whether it is in the chain.
struct Insert {
    Id id = 0;
    std::uint8_t slot = 0;   // below kInsertSlots; unique on the track, gaps allowed
    PluginRef plugin;
    bool active = true;      // false: not instantiated, not in the chain, no latency
    // The aux bus whose sum keys its side-chain input (ADR-0058), 0 for none.
    // Structure, set by SetInsertKey. An id no bus has (an old file) is kept
    // and played as a silent key, so the warning shows instead of the mix
    // changing.
    Id key_bus = 0;
    bool operator==(const Insert& o) const {
        return id == o.id && slot == o.slot && plugin == o.plugin && active == o.active &&
               key_bus == o.key_bus;
    }
};

// --- sends and aux buses (ADR-0022, session format version 11) -------------

// Pro Tools' sends A to J, on a track or an aux bus (ADR-0022 §2).
inline constexpr std::uint8_t kSendSlots = 10;
// The most aux buses one session holds. The engine sizes for fewer
// (PlaybackConfig::max_buses) and refuses an AddBus past its own count.
inline constexpr std::size_t kMaxBuses = 256;

// A send's structure: which slot of its strip, which bus it feeds. Its
// level, pan, mute and pre/post are a SendMix, because a fader move is not
// an edit (ADR-0022 §3).
struct Send {
    Id id = 0;
    std::uint8_t slot = 0;   // below kSendSlots; unique on the strip, gaps allowed
    Id bus = 0;              // an aux bus; a strip sends to a bus at most once
    bool operator==(const Send& o) const {
        return id == o.id && slot == o.slot && bus == o.bus;
    }
};

// A strip's output (ADR-0024 §2): kMasterOutput, the monitor bus, or the id
// of an aux bus.
inline constexpr Id kMasterOutput = 0;

// A hardware output path (ADR-0060, session format 25; ADR-0273, format 30):
// an aux bus whose return plays on the device's outputs from `hardware`
// (counted from 0, any channel) over `hardware_width` channels, 1 or 2,
// instead of feeding the Master. Paths may overlap one another and the
// Master's pair; the engine adds them. The model does not know how many
// outputs the device has; the engine says so in Hello and plays a channel
// past them nowhere.
inline constexpr std::uint16_t kNoHardwareOut = 0xFFFF;
inline constexpr std::uint16_t kMaxOutputChannels = 64;

struct AutomationLane;

// An aux bus and its return strip, one object (ADR-0022 §1): stereo, fed by
// sends and by strips whose output it is, returned to its own output. Its
// sends and its output feed other buses; the buses never form a loop.
struct Bus {
    Id id = 0;
    std::string name;
    std::vector<Send> sends;   // sorted by slot
    Id output = kMasterOutput;
    // kNoHardwareOut, or the first channel of the pair this bus plays on;
    // `output` is then the Master and not followed (ADR-0060).
    std::uint16_t hardware = kNoHardwareOut;
    // 1 (mono: the return folds to (L+R) x 0.7071) or 2; meaningful only on
    // a path (ADR-0273).
    std::uint8_t hardware_width = 2;
    // Made by RouteToHardware, hidden from the aux strips and I/O Setup, and
    // removed when nothing uses it; SetBusPath makes it explicit. Only a
    // path is implicit.
    bool implicit = false;
    // Below kColours, or kNoBusColour: the interface then derives one from
    // the bus's place, as before buses had colours (session format 38).
    std::uint8_t colour = kNoBusColour;
    // The return's lanes, as a track's AutomationLanes: Volume, Pan, Mute
    // and its sends' (ADR-0027 §9).
    std::vector<std::shared_ptr<const AutomationLane>> automation;
    // The return's insert chain, between its sum and its fader (ADR-0244,
    // session format 27): stereo, sorted by slot, as a track's. No insert
    // here is keyed and none carries a plugin lane.
    std::vector<Insert> inserts;
    bool operator==(const Bus& o) const;
};

// --- VCA masters and folders (ADR-0048, session format version 19) -------

inline constexpr std::size_t kMaxVcas = 32;
inline constexpr std::size_t kMaxFolders = 64;

// A VCA master: a fader and a mute with no audio, that scale the tracks
// `members` by the same dB. A track may be on several VCAs; their dB add.
// The members and the name are structure, so undoable; the fader and the
// mute are a VcaMix, saved and not undone, as every fader is.
struct Vca {
    Id id = 0;
    std::string name;
    std::vector<Id> members;   // track ids; none is allowed
    bool operator==(const Vca& o) const {
        return id == o.id && name == o.name && members == o.members;
    }
};

// A folder: tracks kept together under a name, as Pro Tools' basic folder
// track. A track is in at most one. Whether it is shown open is the
// interface's, not the session's.
struct Folder {
    Id id = 0;
    std::string name;
    std::vector<Id> members;   // track ids, in no required order
    bool operator==(const Folder& o) const {
        return id == o.id && name == o.name && members == o.members;
    }
};

// --- groups (ADR-0041, session format version 19) --------------------------

inline constexpr std::size_t kMaxGroups = 64;

// What a group links, as Pro Tools' Mix/Edit Groups attributes do. Volume,
// Mute, Solo and Arm are the mix side; Selection and Edit the edit side.
inline constexpr std::uint8_t kGroupVolume = 1;
inline constexpr std::uint8_t kGroupMute = 2;
inline constexpr std::uint8_t kGroupSolo = 4;
inline constexpr std::uint8_t kGroupArm = 8;
inline constexpr std::uint8_t kGroupSelection = 16;
inline constexpr std::uint8_t kGroupEdit = 32;
inline constexpr std::uint8_t kGroupAllAttributes = 63;

// A set of tracks and aux buses that share the attributes in `attrs`. A track may be in
// several groups (ADR-0287; groups.h says how they combine). Structure, so
// undoable; a group's effect on the faders is never stored: it is a SetMix
// per member (groups.h).
struct Group {
    Id id = 0;
    std::string name;
    // Track ids and explicit bus ids (ids are unique across both), at least two.
    std::vector<Id> members;
    std::uint8_t attrs = kGroupVolume | kGroupMute | kGroupSolo | kGroupArm;
    // Volume only: a move shifts every member by the same dB (Pro Tools'
    // Relative) rather than setting them all to one value (Absolute).
    bool relative = true;
    // Pro Tools' group suspend: kept, but links nothing.
    bool active = true;
    bool operator==(const Group& o) const {
        return id == o.id && name == o.name && members == o.members && attrs == o.attrs &&
               relative == o.relative && active == o.active;
    }
};

// --- automation (ADR-0027) --------------------------------------------------

// What a lane drives. Volume is an offset in dB on the strip's fader,
// kMinOffsetDb to kMaxOffsetDb: the strip plays fader dB + lane dB, clamped
// to kMinGainDb..kMaxGainDb, and a missing lane is 0 (ADR-0373, format 36;
// before it the lane was the absolute level). Pan is -1 (left) to +1
// (right); a plugin parameter is format-native, as ParamValue's value is
// (ADR-0027 §5, update of 2026-11-01). VolumeTrim is decode-only: a file
// older than 36 may hold it and the loader folds it into Volume; nothing
// writes one any more. Appended, so the lane order of a file written before
// it does not change. Mute is 0 or 1 and changes only at a step, so read
// linearly it is a switch; SendLevel is a send's absolute dB, SendPan its
// pan, both keyed by the send (ADR-0027 §9, format 18).
enum class AutomationParam : std::uint8_t {
    Volume,
    Pan,
    Plugin,
    VolumeTrim,
    Mute,
    SendLevel,
    SendPan
};
// Off plays the static fader and pan; Read, Touch and Latch play the lanes
// until a parameter is touched; Write writes the live values from play to
// stop (ADR-0027 §3). A fader ride writes the Volume lane as an offset:
// the offset at the touch plus how far the fader moved (ADR-0373 §7). Trim
// adds the fader's movement to the Volume lane's existing offsets over the
// touched span, pan as in Touch; WriteTrim does so from play to stop, pan as
// in Write, and falls back to Trim after a pass, as Write falls back to Latch.
enum class AutomationMode : std::uint8_t { Off, Read, Touch, Latch, Write, Trim, WriteTrim };

// The range a VolumeTrim lane of a file older than 36 holds (ADR-0027 §8),
// and the taper the Volume lane's offset scale draws (ADR-0373).
inline constexpr float kMinTrimDb = -60.0f;
inline constexpr float kMaxTrimDb = 12.0f;

inline constexpr std::size_t kMaxAutomationPoints = 65536;

struct AutomationPoint {
    Frames at = 0;
    float value = 0.0f;
    bool operator==(const AutomationPoint& o) const { return at == o.at && value == o.value; }
};

// Points sorted by `at`, at most two at one frame (a step: the value before
// it, then the value after), never empty, each before kMaxInteger so the
// whole-lane EditAutomation [0, kMaxInteger) reaches it. Linear between
// points in the lane's unit, held before the first and after the last.
struct AutomationLane {
    AutomationParam param = AutomationParam::Volume;
    std::vector<AutomationPoint> points;
    // Plugin only: an insert on the lane's track and its ParamValue key, so
    // the lane survives a plugin version that renumbers its ports. Zero and
    // empty for volume and pan. Initialised, as EditAutomation's are, so
    // {param, points} stays warning-free.
    Id insert = 0;
    std::string key{};
    // SendLevel and SendPan only: a send on the lane's strip. Zero for
    // every other param.
    Id send = 0;
    bool operator==(const AutomationLane& o) const {
        return param == o.param && points == o.points && insert == o.insert && key == o.key &&
               send == o.send;
    }
};

// A strip's lanes, sorted by lane_before, one each; shared, so an undo step
// copies only the lanes it changes.
using AutomationLanes = std::vector<std::shared_ptr<const AutomationLane>>;

// The order of a strip's lanes: by param, then insert, then send, then key.
bool lane_before(const AutomationLane& a, const AutomationLane& b);
// The lane of `lanes` with `which`'s param, insert, send and key, or nullptr.
const AutomationLane* find_lane(const AutomationLanes& lanes, const AutomationLane& which);
// The same lanes, each the same pointer or an equal value.
bool same_lanes(const AutomationLanes& a, const AutomationLanes& b);

// The undoable part of a track. Input, monitor mode and the mix live in
// TrackMix, because a fader move is not an edit.
struct TrackEdit {
    Id id = 0;
    std::string name;
    std::uint8_t colour = 0;   // below kColours
    std::uint16_t channels = 1;
    Id active_playlist = 0;
    std::vector<std::shared_ptr<const Playlist>> playlists;
    // Sorted by slot; signal flows in slot order, pre-fader. Here and not in
    // MixState because insert structure is undoable (owner decision O1's
    // default, ADR-0012). If the owner rules otherwise this list moves to
    // MixState and the session file stays as it is.
    std::vector<Insert> inserts;
    // Audio tracks hold `playlists`; MIDI and instrument tracks hold
    // `midi_playlists` instead, and `active_playlist` names one of those. A
    // MIDI track has no audio: `channels` is 0 and it holds no insert.
    TrackKind kind = TrackKind::Audio;
    std::vector<std::shared_ptr<const MidiPlaylist>> midi_playlists;
    // Sorted by slot. A MIDI track has no audio, and so no send.
    std::vector<Send> sends;
    // Where the track's fader feeds (ADR-0024 §2); a MIDI track's is the
    // Master, unused.
    Id output = kMasterOutput;
    // Undoable, as Pro Tools' automation edits are (ADR-0027 §1). Sorted by
    // lane_before, one lane each; shared, so an undo step copies only the
    // lanes it changes. A MIDI track holds none.
    AutomationLanes automation;
    // Nullptr when the track has no lane for `param`, one of the params
    // that name no insert and no send.
    const AutomationLane* lane(AutomationParam param) const;
    // The plugin lane of `insert`'s parameter `key`, or nullptr.
    const AutomationLane* lane(Id insert, const std::string& key) const;
    bool operator==(const TrackEdit& o) const;
};

struct Marker {
    Id id = 0;
    Frames position = 0;
    std::string name;
    Frames length = 0;   // > 0 makes it a range
    bool operator==(const Marker& o) const {
        return id == o.id && position == o.position && name == o.name &&
               length == o.length;
    }
};

struct MarkerList {
    std::vector<Marker> markers;   // sorted by (position, id)
};

// One undo step's worth of state.
struct EditState {
    std::vector<std::shared_ptr<const TrackEdit>> tracks;   // display order
    std::shared_ptr<const MarkerList> markers;
    std::vector<Bus> buses;   // display order
    std::vector<Vca> vcas;          // creation order (ADR-0048)
    std::vector<Folder> folders;    // creation order
    // The Master's lanes: Volume only (ADR-0027 §9).
    AutomationLanes master_automation;
    // The Master's insert chain, between its sum and its fader (ADR-0244):
    // stereo, sorted by slot; structure, so undoable, as a track's. Ops name
    // the Master as kMasterOutput.
    std::vector<Insert> master_inserts;
    std::vector<Group> groups;   // creation order
    bool operator==(const EditState& o) const;
};

struct Source {
    Id id = 0;
    std::string path;           // relative to the session folder, '/'-separated
    std::uint16_t channels = 1;
    Frames length = 0;
    AudioFormat format = AudioFormat::Int24;
    std::int64_t time_reference = 0;
    std::string umid;           // 64 lower-case hex digits, or empty if none
    SourceKind kind = SourceKind::Recorded;
    // Recorded sources only.
    std::int64_t take = 0;
    Id recorded_on_track = 0;
    Frames latency_compensation = 0;
    bool operator==(const Source& o) const;
};

// A MIDI take or an imported SMF beside the session (midi.md §4.2). The
// regions hold their own events, so a source missing or changed at open
// changes nothing that plays: it says where a region came from.
struct MidiSource {
    Id id = 0;
    std::string path;              // "MIDI Files/<name>.mid", relative, '/'-separated
    Frames length = 0;             // frames from the take's start to its end
    std::uint64_t events = 0;      // what the file held, checked at open
    std::int64_t time_reference = 0;   // samples since midnight at its tick 0
    SourceKind kind = SourceKind::Recorded;
    // Recorded sources only.
    std::int64_t take = 0;
    Id recorded_on_track = 0;
    Frames latency_compensation = 0;
    bool operator==(const MidiSource& o) const;
};

// Append-only: undo never removes a source (session-format.md, rule 2).
struct SourcePool {
    std::vector<Source> sources;            // sorted by id
    std::vector<MidiSource> midi_sources;   // sorted by id, in the same id space
    const Source* find(Id id) const;
    const MidiSource* find_midi(Id id) const;
    bool operator==(const SourcePool& o) const {
        return sources == o.sources && midi_sources == o.midi_sources;
    }
};

// Where a MIDI or instrument track's MIDI comes from and goes. Saved and
// not undoable, like `input` (owner question O5). Ports are named, not
// numbered: a MIDI port is a device that comes and goes while the session
// runs, and an index would point at another one after a replug.
inline constexpr const char* kAllMidiInputs = "all";
inline constexpr const char* kNoMidiOutput = "none";
struct MidiRouting {
    std::string in_port = kAllMidiInputs;   // "all", or a port name
    std::uint8_t in_channel = 0;            // 0 all, else 1 to 16
    std::string out_port = kNoMidiOutput;   // MIDI tracks only: "none", or a port name
    std::uint8_t out_channel = 0;           // 0 as recorded, else 1 to 16
    bool operator==(const MidiRouting& o) const {
        return in_port == o.in_port && in_channel == o.in_channel && out_port == o.out_port &&
               out_channel == o.out_channel;
    }
};

struct TrackMix {
    Id track = 0;
    std::vector<std::uint16_t> input;   // one capture channel per track channel
    // The interface `input` counts channels on, by its boot-stable unit key
    // (ADR-0289, session format 32). Empty: the clock master's, which is the
    // one device every older session recorded from. Audio tracks only.
    std::string input_unit;
    MonitorMode monitor = MonitorMode::Auto;
    float gain_db = 0.0f;
    float pan = 0.0f;
    bool mute = false;
    bool solo = false;
    // Never implicitly muted by another track's solo, as Pro Tools' solo
    // safe; the track's own mute still silences it.
    bool solo_safe = false;
    // MIDI and instrument tracks; an audio track's is the default.
    MidiRouting midi;
    // A strip setting, saved and not undone, as in Pro Tools (ADR-0027 §1).
    AutomationMode automation = AutomationMode::Read;
    // Pro Tools' TrackPunch, per track: whether this track's record-enable
    // holds in a punch take. An armed track with it off sits the punch out
    // (no file, playback heard) and records in plain takes as any other.
    // Audio tracks only; saved and not undoable, like `monitor`.
    bool track_punch = true;
    // Pro Tools' Record Safe (ADR-0245): the track cannot be record-armed, so
    // an Arm All or a stray arm key never records over a finished take.
    // Audio tracks only; saved and not undoable, like `track_punch`.
    bool record_safe = false;
    // The strip's high-pass and low-pass (ADR-0371). Audio tracks only;
    // saved and not undone, like the fader.
    TrackFilters filters;
    // The input trim and the phase switch, before the filters (ADR-0387).
    // Audio tracks only; saved and not undone, like the fader.
    InputStage input_stage;
    bool operator==(const TrackMix& o) const;
};

struct MonitorBus {
    std::array<std::uint16_t, 2> outputs{{0, 1}};
    float gain_db = 0.0f;
    float pan_law_db = -3.0f;
    // A strip setting, as TrackMix::automation (ADR-0027 §10, format 37).
    // No trim mode: the Master has no trim lane.
    AutomationMode automation = AutomationMode::Read;
    bool operator==(const MonitorBus& o) const {
        return outputs == o.outputs && gain_db == o.gain_db &&
               pan_law_db == o.pan_law_db && automation == o.automation;
    }
};

// A send's values: saved and not undoable, like a fader (ADR-0022 §3).
struct SendMix {
    Id send = 0;
    // Pro Tools' default for a new send, which the interface sends; the
    // model holds whatever AddSend carried.
    float level_db = kMinGainDb;
    float pan = 0.0f;
    // Pro Tools' FMP: the send pans as its strip does, and `pan` is kept
    // for when it is turned off.
    bool follow_pan = true;
    bool mute = false;
    bool pre = false;   // pre-fader: post-insert, before the fader and the pan
    bool operator==(const SendMix& o) const {
        return send == o.send && level_db == o.level_db && pan == o.pan &&
               follow_pan == o.follow_pan && mute == o.mute && pre == o.pre;
    }
};

// An aux bus's return strip.
struct BusMix {
    Id bus = 0;
    float gain_db = 0.0f;
    float pan = 0.0f;   // balance: the bus is stereo
    bool mute = false;
    // Solos what feeds the bus as well (ADR-0024 §4); the return itself is
    // never muted by a solo.
    bool solo = false;
    // As MonitorBus::automation (ADR-0027 §10): no trim mode on a return.
    AutomationMode automation = AutomationMode::Read;
    bool operator==(const BusMix& o) const {
        return bus == o.bus && gain_db == o.gain_db && pan == o.pan && mute == o.mute &&
               solo == o.solo && automation == o.automation;
    }
};

// A VCA master's fader and mute: saved and not undoable (ADR-0048).
struct VcaMix {
    Id vca = 0;
    float gain_db = 0.0f;
    bool mute = false;
    bool operator==(const VcaMix& o) const {
        return vca == o.vca && gain_db == o.gain_db && mute == o.mute;
    }
};

// An insert's values: saved and not undoable, like a fader (ADR-0012 §6.1).
struct InsertMix {
    Id insert = 0;
    bool bypass = false;   // still delayed by its latency, so a toggle never shifts timing
    std::vector<ParamValue> params;   // keys unique
    std::optional<StateRef> state;
    bool operator==(const InsertMix& o) const {
        return insert == o.insert && bypass == o.bypass && params == o.params &&
               state == o.state;
    }
};

// Saved, never undone.
struct MixState {
    MonitorBus bus;
    // Keyed by track id. An entry outlives an undone AddTrack, so redo
    // brings the track back with its faders where they were.
    std::vector<TrackMix> tracks;
    // Keyed by insert id, and outliving an undone AddInsert or a
    // RemoveInsert the same way, so undo and redo bring a plugin back with
    // its settings. Unlike a track's, an entry goes once no step in the undo
    // window holds its insert (History::prune_insert_values): an insert
    // carries up to kMaxInsertParams values.
    std::vector<InsertMix> inserts;
    // Keyed by bus and by send id, outliving an undone add as a track's do.
    std::vector<BusMix> buses;
    std::vector<SendMix> sends;
    // Keyed by VCA id; a VCA with no entry is at 0 dB, unmuted.
    std::vector<VcaMix> vcas;
    const TrackMix* find(Id track) const;
    const InsertMix* find_insert(Id insert) const;
    const BusMix* find_bus(Id bus) const;
    const SendMix* find_send(Id send) const;
    const VcaMix* find_vca(Id vca) const;
    bool operator==(const MixState& o) const {
        return bus == o.bus && tracks == o.tracks && inserts == o.inserts &&
               buses == o.buses && sends == o.sends && vcas == o.vcas;
    }
};

struct Timecode {
    std::int64_t origin = 172'800'000;   // 01:00:00:00 at 48 kHz
    Fps fps = Fps::F25;
    bool operator==(const Timecode& o) const {
        return origin == o.origin && fps == o.fps;
    }
};

struct TempoEntry {
    Frames at = 0;
    float bpm = 120.0f;
    std::array<std::uint32_t, 2> meter{{4, 4}};
    bool operator==(const TempoEntry& o) const {
        return at == o.at && bpm == o.bpm && meter == o.meter;
    }
};

struct Transport {
    std::array<Frames, 2> loop{{0, 0}};    // [0, 0] is unset
    std::array<Frames, 2> punch{{0, 0}};
    Frames pre_roll = 96000;
    Frames post_roll = 48000;
    Frames punch_crossfade = 240;
    // Bars of click before a take started stopped, when count-off is on
    // (ADR-0020 §3): Pro Tools' default, 1 to kMaxCountOffBars.
    std::uint32_t count_off_bars = 2;
    // Pro Tools' Loop Playback, Logic's Cycle: a mode apart from the range,
    // so turning it off keeps the range. Off in a new session, as in both
    // (ADR-0016, update "the loop on switch"). It gates loop record too.
    bool loop_playback = false;
    // Pro Tools' Loop Record, a record mode apart from Loop Playback: a take
    // is a loop take only with it on and a range set. Logic's Cycle sets
    // both together (transport.toggle_cycle). ADR-0016, update "loop record
    // as a record mode".
    bool loop_record = false;
    // Pro Tools' Input Only Monitoring against Auto Input (the default):
    // with it on, an armed track is heard from its input whatever the
    // transport does, a punch included (ADR-0043).
    bool input_only = false;
    // Pro Tools' Pre/Post-Roll switch: off, a take or a punch starts at the
    // record point and a punch stops the roll at B, the rolls kept for when
    // it is turned on again.
    bool rolls_on = true;
    // Pro Tools' QuickPunch record mode: the record key punches in and out on
    // the fly, the punch range is not used, and every pass is a take of its
    // own, kept in the track's take history (ADR-0043).
    bool quick_punch = false;
    bool operator==(const Transport& o) const {
        return loop == o.loop && punch == o.punch && pre_roll == o.pre_roll &&
               post_roll == o.post_roll && punch_crossfade == o.punch_crossfade &&
               count_off_bars == o.count_off_bars && loop_playback == o.loop_playback &&
               loop_record == o.loop_record && input_only == o.input_only &&
               rolls_on == o.rolls_on && quick_punch == o.quick_punch;
    }
};
inline constexpr std::uint32_t kMaxCountOffBars = 99;
// The longest pre- or post-roll transport.set_pre_roll/set_post_roll set: a
// typo of 200 for 2.00 would locate minutes before the punch. The commands
// refuse past it; the model does not, so a session saved with a longer roll
// still loads.
inline constexpr int kMaxRollSeconds = 60;

// The most take files a session remembers as left (left_takes).
inline constexpr std::size_t kMaxLeftTakes = 4096;

struct SessionSettings {
    std::string name;
    std::uint32_t sample_rate = 48000;
    AudioFormat audio_format = AudioFormat::Int24;
    Timecode timecode;
    std::vector<TempoEntry> tempo{TempoEntry{}};
    Transport transport;
    // Which session this is, written into every take's Description, so a
    // take is told from another session's of the same name (two unsaved
    // "Untitled" ones). Made with the document (new_session_id()) and kept
    // by every save; empty for a session saved before version 7 until its
    // next save gives it one.
    std::string session_id;
    // Take files in "Audio Files/" the operator chose to leave when they
    // were offered for recovery: never offered again. Sorted, no repeats.
    std::vector<std::string> left_takes;
    // The key the music is in (ADR-0247), or none: what every AS Tuner's
    // Key and Scale are set to when it changes. Outside edit undo, as every
    // setting is.
    SessionKey key;
    // The click's strip (ADR-0355): a setting, like the key.
    ClickBus click;
    bool operator==(const SessionSettings& o) const {
        return name == o.name && sample_rate == o.sample_rate &&
               audio_format == o.audio_format && timecode == o.timecode &&
               tempo == o.tempo && transport == o.transport &&
               session_id == o.session_id && left_takes == o.left_takes && key == o.key &&
               click == o.click;
    }
};

// A fresh session id: 128 random bits as a lowercase RFC 4122 version 4
// UUID. Not on the audio thread: it reads the system's entropy source.
std::string new_session_id();
// Empty, or 1 to 64 of [0-9a-f-]: one word of a take's Description.
bool valid_session_id(const std::string& id);

// What a save, a plan build or a replica reads.
struct Snapshot {
    std::shared_ptr<const EditState> edit;
    std::shared_ptr<const SourcePool> sources;
    MixState mix;
    SessionSettings settings;
    // Bumped by every applied operation, undo and redo. A replica checks
    // each message's revision is the next one.
    std::uint64_t revision = 0;
    // Every id an operation introduces must be at least this, which makes
    // uniqueness an O(1) check. Not saved: a load resumes at max(id) + 1.
    Id next_id = 1;
};

// An empty session with these settings: no track, no source, no marker.
Snapshot new_session(const SessionSettings& settings);

// Everything a replica must agree on, revision and id counter included.
bool operator==(const Snapshot& a, const Snapshot& b);
inline bool operator!=(const Snapshot& a, const Snapshot& b) { return !(a == b); }

// What the session file holds: the edit, the pool, the settings and the
// mix of the tracks that exist. Not the revision, the id counter, or a mix
// entry left behind by an undone AddTrack.
bool same_document(const Snapshot& a, const Snapshot& b);

// Every invariant of the session format (session-format.md) over the whole
// snapshot. On failure `error` names the object by its key path, as the
// file would ("tracks[1].playlists[0].regions[3]: ...").
bool check_invariants(const Snapshot& s, std::string& error);

}  // namespace sonora::model
