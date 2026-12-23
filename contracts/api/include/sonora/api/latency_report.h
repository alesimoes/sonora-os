// SPDX-License-Identifier: GPL-3.0-or-later
//
// latency.report (protocol 129, plan engine.bounce_realtime_lead B1): a
// read-only report of the delay compensation the playing plan applies, by
// the numbers. Nothing here computes latency: every value is one the state
// block already publishes (ADR-0012 §7.3), read in one StateView frame, so
// the report and the red shortfall the interface draws never disagree.
//
// Strips are named by the model id and name, as mixer.read names them; the
// state block carries only indices, so the caller pairs each index with its
// identity (LatencyStripIdentity) from the document it read.
//
// The answer's JSON is docs/protocol/ssp/v1/resource.latency_report.schema.json;
// the request takes no argument (latency.report.schema.json). Served as the
// engine command "latency.report" (engine/control/src/latency_report_command.cpp).
#pragma once

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "sonora/api/state_view.h"

namespace sonora::api {

enum class LatencyStripKind : uint32_t { Track = 0, Bus = 1, Master = 2 };

inline const char* latency_strip_kind_name(LatencyStripKind k) {
    switch (k) {
    case LatencyStripKind::Bus: return "bus";
    case LatencyStripKind::Master: return "master";
    case LatencyStripKind::Track: break;
    }
    return "track";
}

struct LatencyInsert {
    uint32_t slot = 0;   // 0 is slot A
    std::string plugin;
    uint32_t latency_frames = 0;
    bool bypassed = false;
};

struct LatencyStrip {
    LatencyStripKind kind = LatencyStripKind::Track;
    std::string id;
    std::string name;
    // How early this strip reaches the bus because compensation fell short.
    // The block flags a short track and publishes one header shortfall, so a
    // short TRACK reports that (an upper bound). A bus or the Master reports
    // 0, which means unknown there, never "no shortfall".
    uint32_t shortfall_frames = 0;
    std::vector<LatencyInsert> inserts;   // present slots only, slot order
};

struct LatencyReport {
    uint32_t sample_rate = 0;
    uint32_t compensation_frames = 0;
    uint32_t compensation_shortfall_frames = 0;
    uint32_t master_latency_frames = 0;
    std::vector<LatencyStrip> strips;   // tracks, then buses, then the Master
};

// No fields: the report is the whole session's.
struct LatencyReportRequest {};

// What the document says of one strip, for the strip at the same position
// (track index, bus index, or the Master). `plugins[slot]` names the insert
// in that slot; a slot past its end, or empty, is named "".
struct LatencyStripIdentity {
    LatencyStripKind kind = LatencyStripKind::Track;
    std::string id;
    std::string name;
    std::vector<std::string> plugins;
};

namespace latency_detail {

inline std::vector<LatencyInsert> inserts_of(const std::array<InsertSnapshot, kInsertSlots>& in,
                                             const std::vector<std::string>& plugins) {
    std::vector<LatencyInsert> out;
    for (uint32_t s = 0; s < kInsertSlots; ++s) {
        if (!in[s].present()) continue;
        LatencyInsert i;
        i.slot = s;
        if (s < plugins.size()) i.plugin = plugins[s];
        i.latency_frames = in[s].latency_frames;
        i.bypassed = (in[s].flags & kInsertBypassed) != 0;
        out.push_back(std::move(i));
    }
    return out;
}

inline void append_escaped(std::string& out, const std::string& s) {
    out += '"';
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (u < 0x20) {
            char buf[8];
            std::snprintf(buf, sizeof buf, "\\u%04x", u);
            out += buf;
        } else {
            out += c;
        }
    }
    out += '"';
}

inline void append_field(std::string& out, const char* key, uint32_t v) {
    out += '"';
    out += key;
    out += "\":";
    out += std::to_string(v);
}

}  // namespace latency_detail

// The report of one frame. `identities` lists the tracks (frame.tracks
// order), then the buses, then the Master; a strip without an identity is
// left out, and the Master is reported only when an identity names it.
inline LatencyReport make_latency_report(const StateFrame& frame, uint32_t sample_rate,
                                         const std::vector<LatencyStripIdentity>& identities) {
    LatencyReport r;
    r.sample_rate = sample_rate;
    r.compensation_frames = frame.transport.compensation_frames;
    r.compensation_shortfall_frames = frame.transport.compensation_shortfall_frames;
    r.master_latency_frames = frame.master.latency_frames;
    std::size_t track = 0, bus = 0;
    for (const LatencyStripIdentity& who : identities) {
        LatencyStrip s;
        s.kind = who.kind;
        s.id = who.id;
        s.name = who.name;
        if (who.kind == LatencyStripKind::Track) {
            if (track >= frame.tracks.size()) continue;
            const TrackSnapshot& t = frame.tracks[track++];
            if (t.compensation_short()) s.shortfall_frames = r.compensation_shortfall_frames;
            s.inserts = latency_detail::inserts_of(t.inserts, who.plugins);
        } else if (who.kind == LatencyStripKind::Bus) {
            if (bus >= frame.buses.size()) continue;
            s.inserts = latency_detail::inserts_of(frame.buses[bus++].inserts, who.plugins);
        } else {
            s.inserts = latency_detail::inserts_of(frame.master.inserts, who.plugins);
        }
        r.strips.push_back(std::move(s));
    }
    return r;
}

// The answer as JSON, compact, keys in the schema's order.
inline std::string latency_report_json(const LatencyReport& r) {
    using latency_detail::append_escaped;
    using latency_detail::append_field;
    std::string out = "{";
    append_field(out, "sample_rate", r.sample_rate);
    out += ',';
    append_field(out, "compensation_frames", r.compensation_frames);
    out += ',';
    append_field(out, "compensation_shortfall_frames", r.compensation_shortfall_frames);
    out += ',';
    append_field(out, "master_latency_frames", r.master_latency_frames);
    out += ",\"strips\":[";
    for (std::size_t i = 0; i < r.strips.size(); ++i) {
        const LatencyStrip& s = r.strips[i];
        if (i) out += ',';
        out += "{\"kind\":";
        append_escaped(out, latency_strip_kind_name(s.kind));
        out += ",\"id\":";
        append_escaped(out, s.id);
        out += ",\"name\":";
        append_escaped(out, s.name);
        out += ',';
        append_field(out, "shortfall_frames", s.shortfall_frames);
        out += ",\"inserts\":[";
        for (std::size_t j = 0; j < s.inserts.size(); ++j) {
            const LatencyInsert& in = s.inserts[j];
            if (j) out += ',';
            out += '{';
            append_field(out, "slot", in.slot);
            out += ",\"plugin\":";
            append_escaped(out, in.plugin);
            out += ',';
            append_field(out, "latency_frames", in.latency_frames);
            out += ",\"bypassed\":";
            out += in.bypassed ? "true" : "false";
            out += '}';
        }
        out += "]}";
    }
    out += "]}";
    return out;
}

}  // namespace sonora::api
