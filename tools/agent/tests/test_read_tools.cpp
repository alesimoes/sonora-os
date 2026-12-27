// SPDX-License-Identifier: GPL-3.0-or-later
//
// The read tools (slice T2) over a hand-built staged session of 120 tracks:
// every list pages and stays inside its byte budget, ids are the opaque ids
// of ADR-0337, a name that is not in the session is refused with the
// invalid-arguments word, and the resources equal their tool's first page.
// No engine: the source is a fake that hands the document.
#include <set>
#include <string>

#include "../ssp/read_common.h"
#include "../ssp/read_provider.h"
#include "../ssp/refusal.h"
#include "../ssp/schema.h"
#include "../ssp/schema_catalog.h"
#include "fakes.h"

using namespace sonora::agent;
using sonora::json::Value;

namespace {

constexpr int kTracks = 120;

Value make_insert(int slot, int params) {
    Value in = Value::object();
    in.set("id", Value::integer(1000 + slot));
    in.set("slot", Value::integer(slot));
    Value plugin = Value::object();
    plugin.set("format", Value::string("lv2"));
    plugin.set("id", Value::string("urn:test:eq"));
    plugin.set("name", Value::string("Test EQ"));
    in.set("plugin", std::move(plugin));
    in.set("active", Value::boolean(true));
    in.set("bypass", Value::boolean(false));
    Value list = Value::array();
    for (int i = 0; i < params; ++i) {
        Value p = Value::object();
        p.set("key", Value::string("p" + std::to_string(i)));
        p.set("value", Value::number_float(0.5f));
        list.push(std::move(p));
    }
    in.set("params", std::move(list));
    return in;
}

Value make_track(int id) {
    Value t = Value::object();
    t.set("id", Value::integer(id));
    t.set("kind", Value::string("audio"));
    t.set("name", Value::string("Track " + std::to_string(id)));
    t.set("channels", Value::integer(id % 2 == 0 ? 2 : 1));
    Value input = Value::array();
    input.push(Value::integer(id % 8));
    t.set("input", std::move(input));
    t.set("monitor", Value::string("auto"));
    t.set("gain_db", Value::number_float(-3.0f));
    t.set("pan", Value::number_float(0.0f));
    t.set("mute", Value::boolean(id == 2));
    if (id == 2) {
        // The strip filters (ADR-0371), as the session file writes them.
        Value hp = Value::object();
        hp.set("on", Value::boolean(true));
        hp.set("hz", Value::integer(120));
        hp.set("slope", Value::integer(24));
        Value f = Value::object();
        f.set("hp", hp);
        t.set("filters", f);
    }
    t.set("solo", Value::boolean(false));
    t.set("active_playlist", Value::integer(5000 + id));
    Value inserts = Value::array();
    inserts.push(make_insert(0, 40));
    inserts.push(make_insert(1, 3));
    t.set("inserts", std::move(inserts));
    Value sends = Value::array();
    Value send = Value::object();
    send.set("id", Value::integer(7000 + id));
    send.set("slot", Value::integer(0));
    send.set("bus", Value::integer(9001));
    send.set("level_db", Value::number_float(-6.0f));
    sends.push(std::move(send));
    t.set("sends", std::move(sends));
    t.set("output", Value::integer(0));
    t.set("automation_mode", Value::string("read"));
    Value lanes = Value::array();
    Value lane = Value::object();
    lane.set("param", Value::string("volume"));
    Value points = Value::array();
    for (int i = 0; i < 10; ++i) {
        Value pt = Value::array();
        pt.push(Value::integer(i * 100));
        pt.push(Value::number_float(-1.0f * i));
        points.push(std::move(pt));
    }
    lane.set("points", std::move(points));
    lanes.push(std::move(lane));
    Value plugin_lane = Value::object();
    plugin_lane.set("param", Value::string("plugin"));
    plugin_lane.set("insert", Value::integer(1001));
    plugin_lane.set("key", Value::string("p1"));
    plugin_lane.set("points", Value::array());
    lanes.push(std::move(plugin_lane));
    t.set("automation", std::move(lanes));
    Value playlists = Value::array();
    for (int pid : {5000 + id, 6000 + id}) {
        Value pl = Value::object();
        pl.set("id", Value::integer(pid));
        pl.set("name", Value::string("pl " + std::to_string(pid)));
        Value regions = Value::array();
        for (int r = 0; r < 3; ++r) {
            Value region = Value::object();
            region.set("id", Value::integer(pid * 10 + r));
            region.set("name", Value::string("take"));
            region.set("position", Value::integer(r * 48000));
            region.set("length", Value::integer(48000));
            Value refs = Value::array();
            Value ref = Value::object();
            ref.set("id", Value::integer(7));
            ref.set("channel", Value::integer(0));
            refs.push(std::move(ref));
            region.set("source", std::move(refs));
            regions.push(std::move(region));
        }
        pl.set("regions", std::move(regions));
        pl.set("crossfades", Value::array());
        playlists.push(std::move(pl));
    }
    t.set("playlists", std::move(playlists));
    return t;
}

Value members_of(std::initializer_list<int> ids) {
    Value a = Value::array();
    for (int i : ids) a.push(Value::integer(i));
    return a;
}

Value make_session() {
    Value doc = Value::object();
    doc.set("sonora_session", Value::integer(34));
    doc.set("name", Value::string("Big Session"));
    doc.set("sample_rate", Value::integer(48000));
    doc.set("audio_format", Value::string("int24"));
    Value transport = Value::object();
    transport.set("pre_roll", Value::integer(96000));
    transport.set("loop_playback", Value::boolean(false));
    doc.set("transport", std::move(transport));
    Value master = Value::object();
    master.set("gain_db", Value::number_float(0.0f));
    Value mins = Value::array();
    mins.push(make_insert(0, 2));
    master.set("inserts", std::move(mins));
    doc.set("monitor_bus", std::move(master));
    Value tempo = Value::array();
    for (int i = 0; i < 3; ++i) {
        Value e = Value::object();
        e.set("at", Value::integer(i * 480000));
        e.set("bpm", Value::number_float(120.0f + static_cast<float>(i)));
        tempo.push(std::move(e));
    }
    doc.set("tempo", std::move(tempo));
    Value tracks = Value::array();
    for (int id = 1; id <= kTracks; ++id) tracks.push(make_track(id));
    doc.set("tracks", std::move(tracks));
    Value buses = Value::array();
    Value bus = Value::object();
    bus.set("id", Value::integer(9001));
    bus.set("name", Value::string("Verb"));
    bus.set("gain_db", Value::number_float(-3.0f));
    bus.set("sends", Value::array());
    buses.push(std::move(bus));
    doc.set("buses", std::move(buses));
    Value groups = Value::array();
    Value g = Value::object();
    g.set("id", Value::integer(8001));
    g.set("name", Value::string("Drums"));
    g.set("members", members_of({1, 2, 3}));
    g.set("active", Value::boolean(true));
    groups.push(std::move(g));
    doc.set("groups", std::move(groups));
    Value vcas = Value::array();
    Value v = Value::object();
    v.set("id", Value::integer(8101));
    v.set("name", Value::string("VCA 1"));
    v.set("members", members_of({3, 4}));
    v.set("gain_db", Value::number_float(0.0f));
    vcas.push(std::move(v));
    doc.set("vcas", std::move(vcas));
    Value folders = Value::array();
    Value fo = Value::object();
    fo.set("id", Value::integer(8201));
    fo.set("name", Value::string("Drums folder"));
    fo.set("members", members_of({1, 2}));
    folders.push(std::move(fo));
    doc.set("folders", std::move(folders));
    Value markers = Value::array();
    Value m = Value::object();
    m.set("id", Value::integer(40));
    m.set("position", Value::integer(9600000));
    m.set("name", Value::string("Chorus"));
    m.set("length", Value::integer(0));
    markers.push(std::move(m));
    doc.set("markers", std::move(markers));
    Value sources = Value::array();
    for (int i = 1; i <= 60; ++i) {
        Value s = Value::object();
        s.set("id", Value::integer(i));
        s.set("path", Value::string("Audio Files/Audio " + std::to_string(i) + ".wav"));
        s.set("channels", Value::integer(1));
        s.set("length", Value::integer(2880000));
        s.set("kind", Value::string("recorded"));
        s.set("take", Value::integer(2));
        s.set("recorded_on_track", Value::integer(3));
        sources.push(std::move(s));
    }
    doc.set("sources", std::move(sources));
    return doc;
}

class FakeSource final : public ssp::SessionSource {
public:
    Value doc = make_session();
    bool open = true;
    int fetches = 0;
    bool fetch(Value& out, ssp::ToolResult& refusal) override {
        ++fetches;
        if (!open) {
            refusal.is_error = true;
            refusal.word = sonora::api::kAgentNoSession;
            refusal.message = "call agent_begin first";
            return false;
        }
        out = doc;
        return true;
    }
};

struct Rig {
    ssp::SchemaCatalog catalog;
    FakeSource source;
    ssp::ReadProvider provider{catalog, source};
    testing::NeverCancelledCtx ctx;

    Rig() {
        std::string why;
        if (!catalog.load(SSP_SCHEMA_DIR, why)) std::fprintf(stderr, "schemas: %s\n", why.c_str());
    }
    ssp::ToolResult call(const std::string& tool, const char* args) {
        return provider.call(tool, testing::parse_or_null(args), ctx);
    }
};

std::size_t encoded_size(const Value& v) {
    std::string out, why;
    return sonora::json::write(v, out, why) ? out.size() : 0;
}

const Value* items_of(const ssp::ToolResult& r) {
    return r.data.find("items");
}

int test_tools_and_resources() {
    Rig rig;
    const auto tools = rig.provider.tools();
    CHECK(tools.size() == 12);
    for (const auto& t : tools) {
        CHECK(t.kind == "read");
        const Value* ro = t.annotations.find("readOnlyHint");
        CHECK(ro && ro->as_bool());
        std::string why;
        CHECK(ssp::check_schema(t.input_schema, why));
    }
    CHECK(rig.provider.resources().size() == 7);
    return 0;
}

int test_arguments_are_checked_by_the_schema() {
    Rig rig;
    std::string why;
    const auto* list = rig.catalog.find("tracks.list");
    CHECK(list != nullptr);
    CHECK(ssp::validate(list->input_schema, testing::parse_or_null(R"({"limit":200})"), why));
    CHECK(!ssp::validate(list->input_schema, testing::parse_or_null(R"({"limit":201})"), why));
    CHECK(!ssp::validate(list->input_schema, testing::parse_or_null(R"({"offset":-1})"), why));
    const auto* mixer = rig.catalog.find("mixer.read");
    CHECK(mixer && !ssp::validate(mixer->input_schema, testing::parse_or_null(R"({"limit":101})"), why));
    return 0;
}

// 120 tracks: three pages of 50, 50, 20; every id once, in order.
int test_tracks_page_through_a_big_session() {
    Rig rig;
    std::set<std::string> seen;
    std::string next = "0";
    int pages = 0;
    while (next != "null") {
        const ssp::ToolResult r = rig.call("tracks.list", ("{\"offset\":" + next + "}").c_str());
        CHECK(!r.is_error);
        CHECK(r.data.find("total")->text() == "120");
        for (const Value& t : items_of(r)->items()) seen.insert(t.find("id")->text());
        CHECK(encoded_size(r.data) < ssp::read::kPageBytes + 8 * 1024);
        const Value* n = r.data.find("next_offset");
        next = n->is_null() ? "null" : n->text();
        CHECK(++pages <= 10);
    }
    CHECK(seen.size() == 120 && seen.count("trk:1") && seen.count("trk:120"));
    CHECK(pages == 3);
    return 0;
}

int test_track_lines() {
    Rig rig;
    const ssp::ToolResult r = rig.call("tracks.list", R"({"limit":4})");
    const auto& items = items_of(r)->items();
    CHECK(items.size() == 4);
    CHECK(items[0].find("layout")->text() == "mono" && items[1].find("layout")->text() == "stereo");
    CHECK(items[1].find("mute")->as_bool());
    CHECK(items[1].find("filters") != nullptr && items[0].find("filters") == nullptr);
    CHECK(items[1].find("filters")->find("hp")->find("on")->as_bool());
    CHECK(items[0].find("folder")->text() == "fld:8201");
    CHECK(items[2].find("folder") == nullptr);
    CHECK(items[0].find("groups")->items()[0].text() == "grp:8001");
    CHECK(items[2].find("vcas")->items()[0].text() == "vca:8101");
    CHECK(items[0].find("output")->text() == "master");
    CHECK(items[0].find("region_count")->text() == "3");
    CHECK(items[0].find("insert_count")->text() == "2");
    CHECK(r.data.find("next_offset")->text() == "4");
    return 0;
}

int test_track_get_and_regions() {
    Rig rig;
    const ssp::ToolResult t = rig.call("track.get", R"({"track":"trk:7"})");
    CHECK(!t.is_error);
    const auto& pls = t.data.find("playlists")->items();
    CHECK(pls.size() == 2 && pls[0].find("active")->as_bool() && !pls[1].find("active")->as_bool());

    const ssp::ToolResult none = rig.call("track.get", R"({"track":"trk:999"})");
    CHECK(none.is_error && none.word == ssp::kWordInvalidArguments);
    CHECK(rig.call("track.get", R"({"track":"bogus"})").is_error);

    const ssp::ToolResult r = rig.call("regions.list", R"({"track":"trk:7","limit":2})");
    CHECK(!r.is_error && r.data.find("playlist")->text() == "pl:5007");
    const Value* regions = r.data.find("regions");
    CHECK(regions->find("items")->items().size() == 2 && regions->find("next_offset")->text() == "2");
    CHECK(regions->find("items")->items()[0].find("id")->text() == "rgn:50070");
    const Value& channel = regions->find("items")->items()[0].find("channels")->items()[0];
    CHECK(channel.find("source")->text() == "src:7" && channel.find("channel")->text() == "0");
    const ssp::ToolResult other = rig.call("regions.list", R"({"track":"trk:7","playlist":"pl:6007"})");
    CHECK(!other.is_error && other.data.find("playlist")->text() == "pl:6007");
    CHECK(rig.call("regions.list", R"({"track":"trk:7","playlist":"pl:1"})").is_error);
    return 0;
}

int test_mixer_is_bounded_and_insert_get_is_complete() {
    Rig rig;
    const ssp::ToolResult r = rig.call("mixer.read", R"({"limit":100})");
    CHECK(!r.is_error && r.data.find("total")->text() == "123");
    // 100 were asked for; the byte budget cut the page short and said where to go on.
    CHECK(items_of(r)->items().size() < 100 && !r.data.find("next_offset")->is_null());
    CHECK(encoded_size(r.data) < ssp::read::kPageBytes + 16 * 1024);
    const Value& first = items_of(r)->items()[0];
    CHECK(first.find("id")->text() == "trk:1" && first.find("sends")->items().size() == 1);
    CHECK(first.find("sends")->items()[0].find("bus")->text() == "bus:9001");
    const Value& insert = first.find("inserts")->items()[0];
    CHECK(insert.find("id")->text() == "ins:1/0" && insert.find("plugin")->find("id")->text() == "urn:test:eq");
    CHECK(insert.find("param_count")->text() == "40" && insert.find("params")->items().size() == 8);
    CHECK(insert.find("params_truncated")->as_bool());

    const ssp::ToolResult full = rig.call("insert.get", R"({"insert":"ins:1/0"})");
    CHECK(!full.is_error && full.data.find("params")->items().size() == 40);
    CHECK(!full.data.find("params_truncated")->as_bool() && full.data.find("strip")->text() == "trk:1");
    CHECK(rig.call("insert.get", R"({"insert":"ins:1/9"})").is_error);
    CHECK(rig.call("insert.get", R"({"insert":"nonsense"})").is_error);
    CHECK(!rig.call("insert.get", R"({"insert":"ins:master/0"})").is_error);

    // The last strips: the aux bus, the VCA and the master close the list.
    const ssp::ToolResult tail = rig.call("mixer.read", R"({"offset":120})");
    CHECK(items_of(tail)->items().size() == 3);
    CHECK(items_of(tail)->items()[2].find("id")->text() == "master");
    CHECK(tail.data.find("next_offset")->is_null());
    return 0;
}

int test_automation() {
    Rig rig;
    const ssp::ToolResult r = rig.call("automation.read", R"({"strip":"trk:3","points":4})");
    CHECK(!r.is_error && r.data.find("automation_mode")->text() == "read");
    const auto& lanes = r.data.find("lanes")->find("items")->items();
    CHECK(lanes.size() == 2);
    CHECK(lanes[0].find("point_count")->text() == "10" && lanes[0].find("points")->items().size() == 4);
    CHECK(lanes[0].find("points_truncated")->as_bool());
    CHECK(lanes[1].find("insert")->text() == "ins:3/1" && lanes[1].find("key")->text() == "p1");
    CHECK(rig.call("automation.read", R"({"strip":"trk:9999"})").is_error);
    return 0;
}

int test_session_transport_timeline_groups() {
    Rig rig;
    const ssp::ToolResult info = rig.call("session.info", "{}");
    CHECK(info.data.find("name")->text() == "Big Session");
    CHECK(info.data.find("counts")->find("tracks")->text() == "120");

    const ssp::ToolResult all = rig.call("session.read", R"({"limit":200})");
    CHECK(all.data.find("strips")->find("total")->text() == "123");
    CHECK(encoded_size(all.data) < ssp::read::kPageBytes + 8 * 1024);

    const ssp::ToolResult tr = rig.call("transport.read", "{}");
    CHECK(tr.data.find("settings")->find("pre_roll")->text() == "96000");
    CHECK(!tr.data.find("live")->find("available")->as_bool());

    const ssp::ToolResult tl = rig.call("timeline.read", R"({"limit":2})");
    CHECK(tl.data.find("tempo")->find("items")->items().size() == 2);
    CHECK(tl.data.find("tempo")->find("next_offset")->text() == "2");
    CHECK(tl.data.find("markers")->find("items")->items()[0].find("id")->text() == "mrk:40");

    const ssp::ToolResult groups = rig.call("groups.list", "{}");
    const auto& lines = items_of(groups)->items();
    CHECK(lines.size() == 3 && lines[0].find("kind")->text() == "group");
    CHECK(lines[1].find("kind")->text() == "vca" && lines[2].find("kind")->text() == "folder");
    CHECK(lines[0].find("members")->items()[0].text() == "trk:1");
    return 0;
}

int test_sources() {
    Rig rig;
    const ssp::ToolResult r = rig.call("sources.list", R"({"offset":6,"limit":2})");
    CHECK(!r.is_error && r.data.find("total")->text() == "60");
    CHECK(items_of(r)->items().size() == 2);
    const Value& s = items_of(r)->items()[0];
    CHECK(s.find("id")->text() == "src:7" && s.find("path")->text() == "Audio Files/Audio 7.wav");
    CHECK(s.find("recorded_on_track")->text() == "trk:3" && s.find("length")->text() == "2880000");
    return 0;
}

// A resource is not only its first page: the address names the page the
// tool's arguments would.
int test_resources_page_by_their_address() {
    Rig rig;
    Value out;
    std::string error;
    CHECK(rig.provider.read("ssp://tracks?offset=50&limit=20", out, error));
    CHECK(out == rig.call("tracks.list", R"({"offset":50,"limit":20})").data);
    CHECK(out.find("next_offset")->text() == "70");
    CHECK(rig.provider.read("ssp://sources?offset=50", out, error));
    CHECK(out.find("items")->items().size() == 10 && out.find("next_offset")->is_null());
    for (const char* bad : {"ssp://tracks?page=2", "ssp://tracks?offset=-1", "ssp://tracks?offset",
                            "ssp://tracks?offset=1&offset=2", "ssp://transport?offset=1"}) {
        error.clear();
        CHECK(!rig.provider.read(bad, out, error) && !error.empty());
    }
    for (const auto& r : rig.provider.resources()) CHECK(r.paged == (r.uri != "ssp://transport"));
    return 0;
}

int test_refusal_passes_through_and_resources() {
    Rig rig;
    rig.source.open = false;
    const ssp::ToolResult r = rig.call("tracks.list", "{}");
    CHECK(r.is_error && r.word == sonora::api::kAgentNoSession);
    Value out;
    std::string error;
    CHECK(!rig.provider.read("ssp://tracks", out, error) && !error.empty());
    rig.source.open = true;
    CHECK(rig.provider.read("ssp://tracks", out, error));
    CHECK(out == rig.call("tracks.list", "{}").data);
    CHECK(rig.provider.read("ssp://transport", out, error) && out.find("live") != nullptr);
    CHECK(!rig.provider.read("ssp://nothing", out, error));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_tools_and_resources();
    failed += test_arguments_are_checked_by_the_schema();
    failed += test_tracks_page_through_a_big_session();
    failed += test_track_lines();
    failed += test_track_get_and_regions();
    failed += test_mixer_is_bounded_and_insert_get_is_complete();
    failed += test_automation();
    failed += test_session_transport_timeline_groups();
    failed += test_sources();
    failed += test_resources_page_by_their_address();
    failed += test_refusal_passes_through_and_resources();
    if (failed) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::puts("agent_read_tools: ok");
    return 0;
}
