#include "session_file_internal.h"

namespace sonora::model::sfio {

// A version 5 region's lists, which v5_to_v6 moved under "data.inline".
// Errors keep version 5's key paths, which are the file's.
bool read_inline_sequence(Reader& rd, const Value& data, const std::string& p, MidiRegion& r) {
    if (!rd.keys(data, p + ".data", {"inline"})) return false;
    const Value& lists = *data.find("inline");
    if (!rd.keys(lists, p, {"notes", "events", "sysex"})) return false;
    MidiLists seq;
    if (!read_rows(rd, lists, p, "notes", detail::read_note_rows, seq.notes)) return false;
    if (!read_rows(rd, lists, p, "events", detail::read_event_rows, seq.events)) return false;
    if (!read_rows(rd, lists, p, "sysex", detail::read_sysex_rows, seq.sysex)) return false;
    std::string where;
    if (!rd.checked(detail::sequence_problem(seq, where), lists, p, where)) return false;
    r.data = std::make_shared<const MidiSequence>(std::move(seq));
    return true;
}

bool read_sequence_ref(Reader& rd, const Value& data, const std::string& p, SequenceFiles& files,
                       MidiRegion& r) {
    const std::string dp = p + ".data";
    if (!rd.keys(data, dp, {"file", "sha256", "bytes", "notes", "events", "sysex"})) return false;
    SequenceFileRef ref;
    std::int64_t bytes = 0, notes = 0, events = 0, sysex = 0;
    if (!rd.text(data, dp, "file", ref.file) || !rd.text(data, dp, "sha256", ref.sha256) ||
        !rd.integer(data, dp, "bytes", kMaxInteger, bytes) ||
        !rd.integer(data, dp, "notes", kMaxInteger, notes) ||
        !rd.integer(data, dp, "events", kMaxInteger, events) ||
        !rd.integer(data, dp, "sysex", kMaxInteger, sysex)) {
        return false;
    }
    ref.bytes = static_cast<std::uint64_t>(bytes);
    ref.notes = static_cast<std::uint64_t>(notes);
    ref.events = static_cast<std::uint64_t>(events);
    ref.sysex = static_cast<std::uint64_t>(sysex);
    if (!rd.checked(detail::sequence_ref_problem(ref), data, dp, "")) return false;
    r.data = files.resolve(ref, p, r.source);
    return true;
}

// Absent, the region wears its track's colour; present, it is one of the
// palette's, so "the track's" has one spelling.
bool read_region_colour(Reader& rd, const Value& v, const std::string& p, std::uint8_t& out) {
    out = kTrackColour;
    const Value* c = v.find("colour");
    if (c == nullptr) return true;
    std::uint8_t n = 0;
    if (!rd.small(v, p, "colour", n)) return false;
    if (n >= kColours) {
        return rd.fail(*c, p + ".colour",
                       detail::track_colour_problem() + "; leave it out for the track's");
    }
    out = n;
    return true;
}

bool read_midi_region(Reader& rd, const Value& v, const std::string& p, const SourcePool& pool,
                      SequenceFiles& files, MidiRegion& r) {
    if (!rd.keys(v, p,
                 {"id", "name", "position_ticks", "length_ticks", "offset_ticks", "mute", "data"},
                 {"colour", "source"})) {
        return false;
    }
    if (!rd.id(v, p, "id", r.id)) return false;
    if (!rd.text(v, p, "name", r.name)) return false;
    if (!read_region_colour(rd, v, p, r.colour)) return false;
    if (!rd.frames(v, p, "position_ticks", r.position)) return false;
    if (!rd.frames(v, p, "length_ticks", r.length)) return false;
    if (!rd.frames(v, p, "offset_ticks", r.offset)) return false;
    if (!rd.flag(v, p, "mute", r.mute)) return false;
    if (const Value* src = v.find("source")) {
        if (!rd.id(v, p, "source", r.source)) return false;
        // One spelling for "none", so the writer stays canonical.
        if (r.source == 0) {
            return rd.fail(*src, p + ".source", "must be at least 1; leave it out for none");
        }
    }
    const Value& data = *v.find("data");
    if (!data.is_object()) return rd.fail(data, p + ".data", "must be an object");
    const bool ok = rd.version() < 6 ? read_inline_sequence(rd, data, p, r)
                                     : read_sequence_ref(rd, data, p, files, r);
    if (!ok) return false;
    return rd.checked(detail::midi_region_problem(r, pool), v, p, "");
}

bool read_midi_playlist(Reader& rd, const Value& v, const std::string& p, const SourcePool& pool,
                        SequenceFiles& files, MidiPlaylist& pl) {
    if (!rd.keys(v, p, {"id", "name", "regions"})) return false;
    if (!rd.id(v, p, "id", pl.id)) return false;
    if (!rd.text(v, p, "name", pl.name)) return false;
    if (!rd.claim(pl.id, v, p)) return false;
    const Value* regions = nullptr;
    if (!rd.array(v, p, "regions", regions)) return false;
    for (std::size_t i = 0; i < regions->items().size(); ++i) {
        const Value& rv = regions->items()[i];
        const std::string rp = index_path(p + ".regions", i);
        MidiRegion r;
        if (!read_midi_region(rd, rv, rp, pool, files, r)) return false;
        if (!rd.claim(r.id, rv, rp)) return false;
        pl.regions.push_back(std::move(r));
    }
    // Each region's sequence was checked as it was read.
    std::string where;
    return rd.checked(detail::midi_playlist_problem(pl, pool, false, where), v, p, where);
}

bool read_port(Reader& rd, const Value& track, const std::string& path, const char* key,
               std::string& port, std::uint8_t& channel) {
    const Value& v = *track.find(key);
    const std::string p = key_path(path, key);
    return rd.keys(v, p, {"port", "channel"}) && rd.text(v, p, "port", port) &&
           rd.small(v, p, "channel", channel);
}

bool read_fade(Reader& rd, const Value& region, const std::string& path, const char* key,
               Fade& f) {
    const Value& v = *region.find(key);
    const std::string p = key_path(path, key);
    if (!rd.keys(v, p, {"length", "shape"})) return false;
    if (!rd.frames(v, p, "length", f.length)) return false;
    return rd.choice(v, p, "shape", kShapes, f.shape);
}

bool read_region(Reader& rd, const Value& v, const std::string& p, Region& r) {
    if (!rd.keys(v, p,
                 {"id", "name", "position", "length", "source", "source_offset",
                  "gain_db", "mute", "fade_in", "fade_out"},
                 {"colour", "gain_line", "clip_group", "loop"})) {
        return false;
    }
    if (!rd.id(v, p, "id", r.id)) return false;
    if (!rd.text(v, p, "name", r.name)) return false;
    if (!read_region_colour(rd, v, p, r.colour)) return false;
    if (!rd.frames(v, p, "position", r.position)) return false;
    if (!rd.frames(v, p, "length", r.length)) return false;
    const Value* src = nullptr;
    if (!rd.array(v, p, "source", src)) return false;
    for (std::size_t c = 0; c < src->items().size(); ++c) {
        const Value& e = src->items()[c];
        const std::string sp = index_path(p + ".source", c);
        if (!rd.keys(e, sp, {"id", "channel"})) return false;
        SourceRef ref;
        if (!rd.id(e, sp, "id", ref.source)) return false;
        if (!rd.small(e, sp, "channel", ref.channel)) return false;
        r.channels.push_back(ref);
    }
    if (!rd.frames(v, p, "source_offset", r.source_offset)) return false;
    if (!rd.real(v, p, "gain_db", r.gain_db)) return false;
    if (v.find("gain_line") != nullptr) {
        const Value* line = nullptr;
        if (!rd.array(v, p, "gain_line", line)) return false;
        for (std::size_t i = 0; i < line->items().size(); ++i) {
            const Value& e = line->items()[i];
            const std::string gp = index_path(p + ".gain_line", i);
            GainPoint g;
            if (!rd.keys(e, gp, {"at", "db"}) || !rd.frames(e, gp, "at", g.at) ||
                !rd.real(e, gp, "db", g.db)) {
                return false;
            }
            r.gain_line.push_back(g);
        }
    }
    if (!rd.flag(v, p, "mute", r.mute)) return false;
    if (!read_fade(rd, v, p, "fade_in", r.fade_in)) return false;
    if (!read_fade(rd, v, p, "fade_out", r.fade_out)) return false;
    if (v.find("clip_group") != nullptr && !rd.id(v, p, "clip_group", r.clip_group)) return false;
    if (v.find("loop") != nullptr && !rd.small(v, p, "loop", r.loop)) return false;
    return true;
}

bool read_playlist(Reader& rd, const Value& v, const std::string& p,
                   const SourcePool& pool, std::uint16_t channels, Playlist& pl) {
    if (!rd.keys(v, p, {"id", "name", "regions", "crossfades"}, {"freeze"})) return false;
    if (!rd.id(v, p, "id", pl.id)) return false;
    if (!rd.text(v, p, "name", pl.name)) return false;
    if (!rd.claim(pl.id, v, p)) return false;
    if (const Value* fz = v.find("freeze")) {
        if (rd.version() < 23) {
            return rd.fail(*fz, key_path(p, "freeze"), "version 22 does not define a frozen playlist");
        }
        const std::string fp = key_path(p, "freeze");
        const Value* ins = nullptr;
        PlaylistFreeze f;
        if (!rd.keys(*fz, fp, {"from", "inserts"}) || !rd.id(*fz, fp, "from", f.from) ||
            !rd.array(*fz, fp, "inserts", ins)) {
            return false;
        }
        if (ins->items().size() > kInsertSlots) {
            return rd.fail(*ins, key_path(fp, "inserts"), "holds more inserts than a track has slots");
        }
        for (std::size_t i = 0; i < ins->items().size(); ++i) {
            const Value& e = ins->items()[i];
            std::int64_t n = 0;
            if (!e.is_integer_lexeme() || !e.to_int64(n) || n < 0 || n > kMaxInteger) {
                return rd.fail(e, index_path(key_path(fp, "inserts"), i), "must be an insert id");
            }
            f.inserts.push_back(static_cast<Id>(n));
        }
        pl.freeze = std::move(f);
    }
    const Value* regions = nullptr;
    if (!rd.array(v, p, "regions", regions)) return false;
    for (std::size_t i = 0; i < regions->items().size(); ++i) {
        const Value& rv = regions->items()[i];
        const std::string rp = index_path(p + ".regions", i);
        Region r;
        if (!read_region(rd, rv, rp, r)) return false;
        if (!rd.claim(r.id, rv, rp)) return false;
        pl.regions.push_back(std::move(r));
    }
    const Value* xfades = nullptr;
    if (!rd.array(v, p, "crossfades", xfades)) return false;
    for (std::size_t i = 0; i < xfades->items().size(); ++i) {
        const Value& xv = xfades->items()[i];
        const std::string xp = index_path(p + ".crossfades", i);
        if (!rd.keys(xv, xp, {"left", "right", "length", "align", "shape"})) return false;
        Crossfade x;
        if (!rd.id(xv, xp, "left", x.left)) return false;
        if (!rd.id(xv, xp, "right", x.right)) return false;
        if (!rd.frames(xv, xp, "length", x.length)) return false;
        if (!rd.choice(xv, xp, "align", kAligns, x.align)) return false;
        if (!rd.choice(xv, xp, "shape", kShapes, x.shape)) return false;
        pl.crossfades.push_back(x);
    }
    // Before PR #69 an edge edit or a crossfade clear could leave a fade
    // running into the crossfade at its region's other end, and the
    // interface saved it. The file still opens, with the fade shortened as
    // the edits now shorten it ("Backward compatibility: always").
    for (const detail::FadeFit& f : detail::fit_fades_to_crossfades(pl)) {
        rd.repaired({index_path(p + ".regions", f.region) +
                         (f.fade_in ? ".fade_in.length" : ".fade_out.length"),
                     std::to_string(f.from) + " frames", std::to_string(f.to) + " frames",
                     std::string("the fade ran into the crossfade at the region's ") +
                         (f.fade_in ? "end" : "start") +
                         ", which the engine would otherwise multiply with it"});
    }
    std::string where;
    std::string why = detail::playlist_problem(pl, pool, channels, where);
    // A script that writes session files need not know the list has an order,
    // and the order says nothing the regions do not.
    if (why == detail::kCrossfadesUnsorted) {
        detail::sort_crossfades(pl);
        rd.repaired({p + ".crossfades", "out of order", "in the order of their regions",
                     "a session keeps its crossfades sorted by position"});
        why = detail::playlist_problem(pl, pool, channels, where);
    }
    return rd.checked(why, v, p, where);
}

}  // namespace sonora::model::sfio
