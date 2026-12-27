// SPDX-License-Identifier: GPL-3.0-or-later
//
// Transport settings, tempo map and markers.
#include "read_common.h"
#include "read_views.h"

namespace sonora::agent::ssp::read {

ToolResult transport_read(const json::Value& doc) {
    json::Value out = json::Value::object();
    copy_keys(doc, out, {"sample_rate"});
    if (const json::Value* t = doc.find("transport"); t && t->is_object()) out.set("settings", *t);
    if (const json::Value* tc = doc.find("timecode")) out.set("timecode", *tc);
    // The staged copy holds the saved settings only. Playing, recording,
    // armed tracks and the playhead are the live engine's, which no agent
    // request reads yet (gap in docs/protocol/ssp/v1/READS.md).
    json::Value live = json::Value::object();
    live.set("available", json::Value::boolean(false));
    out.set("live", std::move(live));
    return ok(std::move(out));
}

ToolResult timeline_read(const json::Value& doc, const json::Value& args) {
    const Page page = page_of(args);
    json::Value out = json::Value::object();
    copy_keys(doc, out, {"sample_rate", "key"});
    out.set("tempo", paged(pointers(array_of(doc, "tempo")), page,
                           [](const json::Value& v) { return v; }));
    out.set("markers", paged(pointers(array_of(doc, "markers")), page, [](const json::Value& m) {
                json::Value line = json::Value::object();
                line.set("id", text(opaque("mrk:", m.find("id"))));
                copy_keys(m, line, {"position", "length", "name"});
                return line;
            }));
    return ok(std::move(out));
}

}  // namespace sonora::agent::ssp::read
