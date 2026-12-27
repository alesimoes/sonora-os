// SPDX-License-Identifier: GPL-3.0-or-later
//
// Session info, tracks, regions and groups: what the session is made of.
#include <map>
#include <string>
#include <vector>

#include "read_common.h"
#include "read_strips.h"
#include "read_views.h"

namespace sonora::agent::ssp::read {
namespace {

std::size_t count_of(const json::Value& doc, const char* key) {
    const json::Value* a = array_of(doc, key);
    return a ? a->items().size() : 0;
}

json::Value info_object(const json::Value& doc) {
    json::Value info = json::Value::object();
    copy_keys(doc, info, {"name", "sample_rate", "audio_format", "key", "session_id",
                          "save_generation", "sonora_session"});
    json::Value counts = json::Value::object();
    for (const char* k : {"tracks", "buses", "vcas", "groups", "folders", "markers", "sources"})
        counts.set(k, integer(static_cast<std::int64_t>(count_of(doc, k))));
    info.set("counts", std::move(counts));
    return info;
}

// Where each track sits: its folder, groups and VCAs, from their member lists.
struct Membership {
    std::map<std::int64_t, std::string> folder;
    std::map<std::int64_t, std::vector<std::string>> groups, vcas;

    explicit Membership(const json::Value& doc) {
        scan(doc, "groups", "grp:", [&](std::int64_t t, const std::string& id) { groups[t].push_back(id); });
        scan(doc, "vcas", "vca:", [&](std::int64_t t, const std::string& id) { vcas[t].push_back(id); });
        scan(doc, "folders", "fld:", [&](std::int64_t t, const std::string& id) { folder[t] = id; });
    }

    template <typename F>
    static void scan(const json::Value& doc, const char* key, const char* prefix, F&& add) {
        const json::Value* list = array_of(doc, key);
        if (!list) return;
        for (const json::Value& g : list->items()) {
            const std::string id = opaque(prefix, g.find("id"));
            const json::Value* members = array_of(g, "members");
            if (id.empty() || !members) continue;
            for (const json::Value& m : members->items()) add(number_of(&m, -1), id);
        }
    }
};

json::Value id_list(const std::vector<std::string>* ids) {
    json::Value a = json::Value::array();
    if (ids)
        for (const std::string& s : *ids) a.push(text(s));
    return a;
}

const std::vector<std::string>* lookup(const std::map<std::int64_t, std::vector<std::string>>& m,
                                       std::int64_t track) {
    const auto it = m.find(track);
    return it == m.end() ? nullptr : &it->second;
}

std::size_t size_of(const json::Value& v, const char* key) {
    const json::Value* a = array_of(v, key);
    return a ? a->items().size() : 0;
}

const json::Value* active_playlist(const json::Value& track) {
    const std::int64_t active = number_of(track.find("active_playlist"), -1);
    const json::Value* pls = array_of(track, "playlists");
    if (!pls) return nullptr;
    for (const json::Value& p : pls->items())
        if (number_of(p.find("id"), -2) == active) return &p;
    return nullptr;
}

json::Value track_line(const json::Value& t, const Membership& who) {
    json::Value out = json::Value::object();
    const std::int64_t id = number_of(t.find("id"), -1);
    out.set("id", text(opaque("trk:", t.find("id"))));
    copy_keys(t, out, {"kind", "name", "colour", "channels"});
    const std::int64_t channels = number_of(t.find("channels"), 0);
    if (channels > 0) out.set("layout", text(channels == 2 ? "stereo" : "mono"));
    copy_keys(t, out, {"input", "input_unit", "monitor", "mute", "solo", "solo_safe",
                       "record_safe", "track_punch", "automation_mode", "filters",
                       "input_stage"});
    if (const json::Value* o = t.find("output"))
        out.set("output", text(number_of(o) > 0 ? opaque("bus:", o) : "master"));
    const std::string pl = opaque("pl:", t.find("active_playlist"));
    if (!pl.empty()) out.set("active_playlist", text(pl));
    out.set("playlist_count", integer(static_cast<std::int64_t>(size_of(t, "playlists"))));
    out.set("insert_count", integer(static_cast<std::int64_t>(size_of(t, "inserts"))));
    out.set("send_count", integer(static_cast<std::int64_t>(size_of(t, "sends"))));
    if (const json::Value* a = active_playlist(t))
        out.set("region_count", integer(static_cast<std::int64_t>(size_of(*a, "regions"))));
    if (const auto f = who.folder.find(id); f != who.folder.end()) out.set("folder", text(f->second));
    out.set("groups", id_list(lookup(who.groups, id)));
    out.set("vcas", id_list(lookup(who.vcas, id)));
    return out;
}

const json::Value* find_track(const json::Value& doc, const std::string& ref) {
    std::int64_t id = 0;
    const json::Value* list = array_of(doc, "tracks");
    if (!list || !parse_opaque(ref, "trk:", id)) return nullptr;
    for (const json::Value& t : list->items())
        if (number_of(t.find("id"), -1) == id) return &t;
    return nullptr;
}

std::string text_arg(const json::Value& args, const char* key) {
    const json::Value* v = args.find(key);
    return v && v->is_string() ? v->text() : std::string();
}

// What each channel plays, in region.place's own shape, so a region read can
// be placed again as it is.
json::Value region_channels(const json::Value& refs) {
    json::Value out = json::Value::array();
    for (const json::Value& ref : refs.items()) {
        const std::string id = opaque("src:", ref.find("id"));
        if (id.empty()) continue;
        json::Value c = json::Value::object();
        c.set("source", text(id));
        c.set("channel", integer(number_of(ref.find("channel"), 0)));
        out.push(std::move(c));
    }
    return out;
}

json::Value region_line(const json::Value& r) {
    json::Value out = json::Value::object();
    out.set("id", text(opaque("rgn:", r.find("id"))));
    copy_keys(r, out, {"name", "colour", "position", "length", "source_offset", "gain_db", "mute",
                       "fade_in", "fade_out", "position_ticks", "length_ticks", "source"});
    if (const json::Value* refs = array_of(r, "source")) out.set("channels", region_channels(*refs));
    return out;
}

json::Value playlist_line(const json::Value& p, bool active) {
    json::Value out = json::Value::object();
    out.set("id", text(opaque("pl:", p.find("id"))));
    copy_keys(p, out, {"name"});
    out.set("active", json::Value::boolean(active));
    out.set("region_count", integer(static_cast<std::int64_t>(size_of(p, "regions"))));
    out.set("crossfade_count", integer(static_cast<std::int64_t>(size_of(p, "crossfades"))));
    return out;
}

json::Value source_line(const json::Value& s) {
    json::Value out = json::Value::object();
    out.set("id", text(opaque("src:", s.find("id"))));
    copy_keys(s, out, {"path", "channels", "length", "format", "time_reference", "kind", "take"});
    const std::string track = opaque("trk:", s.find("recorded_on_track"));
    if (!track.empty()) out.set("recorded_on_track", text(track));
    return out;
}

json::Value group_line(const json::Value& g, const char* kind, const char* prefix) {
    json::Value out = json::Value::object();
    out.set("id", text(opaque(prefix, g.find("id"))));
    out.set("kind", text(kind));
    copy_keys(g, out, {"name", "attrs", "relative", "active", "gain_db", "mute"});
    json::Value members = json::Value::array();
    const json::Value* src = array_of(g, "members");
    for (std::size_t i = 0; src && i < src->items().size() && i < 256; ++i)
        members.push(text(opaque("trk:", &src->items()[i])));
    out.set("members", std::move(members));
    out.set("member_count", integer(static_cast<std::int64_t>(src ? src->items().size() : 0)));
    return out;
}

}  // namespace

ToolResult session_info(const json::Value& doc) { return ok(info_object(doc)); }

ToolResult session_overview(const json::Value& doc, const json::Value& args) {
    const std::vector<Strip> strips = strips_of(doc);
    std::vector<const json::Value*> refs;
    std::map<const json::Value*, const Strip*> by_value;
    for (const Strip& s : strips) {
        refs.push_back(s.value);
        by_value[s.value] = &s;
    }
    json::Value out = json::Value::object();
    out.set("session", info_object(doc));
    out.set("strips", paged(refs, page_of(args), [&](const json::Value& v) {
                const Strip& s = *by_value.at(&v);
                json::Value line = json::Value::object();
                line.set("id", text(s.id));
                line.set("role", text(s.kind));
                copy_keys(v, line, {"name", "gain_db", "pan", "mute", "solo"});
                return line;
            }));
    return ok(std::move(out));
}

ToolResult tracks_list(const json::Value& doc, const json::Value& args) {
    const Membership who(doc);
    return ok(paged(pointers(array_of(doc, "tracks")), page_of(args),
                    [&](const json::Value& t) { return track_line(t, who); }));
}

ToolResult track_get(const json::Value& doc, const json::Value& args) {
    const std::string ref = text_arg(args, "track");
    const json::Value* t = find_track(doc, ref);
    if (!t) return bad_argument("no track " + ref + " in the session (ids look like trk:12)");
    const Membership who(doc);
    json::Value out = track_line(*t, who);
    const std::int64_t active = number_of(t->find("active_playlist"), -1);
    json::Value pls = json::Value::array();
    if (const json::Value* list = array_of(*t, "playlists"))
        for (const json::Value& p : list->items())
            pls.push(playlist_line(p, number_of(p.find("id"), -2) == active));
    out.set("playlists", std::move(pls));
    // Inserts, sends and lanes in full are mixer.read, insert.get and
    // automation.read: one track's page stays small.
    return ok(std::move(out));
}

ToolResult regions_list(const json::Value& doc, const json::Value& args) {
    const std::string ref = text_arg(args, "track");
    const json::Value* t = find_track(doc, ref);
    if (!t) return bad_argument("no track " + ref + " in the session (ids look like trk:12)");
    const std::string want = text_arg(args, "playlist");
    std::int64_t id = number_of(t->find("active_playlist"), -1);
    if (!want.empty() && !parse_opaque(want, "pl:", id))
        return bad_argument("playlist ids look like pl:11");
    const json::Value* chosen = nullptr;
    if (const json::Value* list = array_of(*t, "playlists"))
        for (const json::Value& p : list->items())
            if (number_of(p.find("id"), -2) == id) chosen = &p;
    if (!chosen) return bad_argument("no playlist pl:" + std::to_string(id) + " on " + ref);
    json::Value out = json::Value::object();
    out.set("playlist", text("pl:" + std::to_string(id)));
    copy_keys(*chosen, out, {"name"});
    out.set("regions", paged(pointers(array_of(*chosen, "regions")), page_of(args), region_line));
    return ok(std::move(out));
}

ToolResult sources_list(const json::Value& doc, const json::Value& args) {
    return ok(paged(pointers(array_of(doc, "sources")), page_of(args), source_line));
}

ToolResult groups_list(const json::Value& doc, const json::Value& args) {
    std::vector<json::Value> lines;
    const struct { const char* key; const char* kind; const char* prefix; } kinds[] = {
        {"groups", "group", "grp:"}, {"vcas", "vca", "vca:"}, {"folders", "folder", "fld:"}};
    for (const auto& k : kinds)
        if (const json::Value* list = array_of(doc, k.key))
            for (const json::Value& g : list->items()) lines.push_back(group_line(g, k.kind, k.prefix));
    std::vector<const json::Value*> refs;
    for (const json::Value& l : lines) refs.push_back(&l);
    return ok(paged(refs, page_of(args), [](const json::Value& v) { return v; }));
}

}  // namespace sonora::agent::ssp::read
