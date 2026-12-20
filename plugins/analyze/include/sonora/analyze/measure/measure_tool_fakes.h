// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fake handlers for the proposed SSP v1 agent tools of plan
// finisher.role_rack 11b layer 3 (docs/protocol/ssp/v1/proposed/): the
// shapes an agent sees before PR4 wires them to the engine. Arguments are
// assumed already checked against the tool's schema (the server does that);
// measurement tools answer with a sonora.measure_report v1 from the fakes.
#pragma once

#include <string>

#include "sonora/analyze/measure/measure_fakes.h"
#include "sonora/json/json.h"

namespace sonora::analyze::measure {

class FakeMeasureTools {
public:
    static constexpr const char* kTools[] = {"render.subset",   "render.solo",  "measure.file",
                                             "measure.stem",    "measure.compare",
                                             "role.profile",    "finisher.apply"};

    bool call(const std::string& tool, const json::Value& args, json::Value& out,
              std::string& error) {
        using json::Value;
        if (tool == "render.subset" || tool == "render.solo") {
            out = Value::object();
            out.set("render", Value::string("render:" + std::to_string(next_render_++)));
            return true;
        }
        MeasureReport r;
        if (tool == "measure.file" || tool == "measure.stem") {
            MeasureRequest req = request(args, tool == "measure.file" ? "render" : "strip");
            if (!measurer_.measure(req, r, error)) return false;
        } else if (tool == "measure.compare") {
            if (!measurer_.compare(request(args, "a"), request(args, "b"), r, error)) return false;
        } else if (tool == "role.profile") {
            RoleProfileRequest req;
            req.role = text(args, "role");
            req.raw = request(args, "strip");
            if (!profiler_.profile(req, r, error)) return false;
        } else if (tool == "finisher.apply") {
            out = Value::object();
            out.set("strip", Value::string(text(args, "strip")));
            out.set("role", Value::string(text(args, "role")));
            out.set("undo_steps", Value::integer(1));
            return true;
        } else {
            error = tool + ": unknown tool";
            return false;
        }
        out = to_json(r);
        return validate(out, error);
    }

private:
    static std::string text(const json::Value& args, const char* key) {
        const json::Value* v = args.find(key);
        return v && v->is_string() ? v->text() : std::string();
    }

    static MeasureRequest request(const json::Value& args, const char* source_key) {
        MeasureRequest req;
        req.source = text(args, source_key);
        if (const json::Value* secs = args.find("sections")) {
            for (const json::Value& s : secs->items()) {
                Section sec;
                if (const json::Value* a = s.find("start_s")) a->to_double(sec.start_s);
                if (const json::Value* b = s.find("end_s")) b->to_double(sec.end_s);
                req.sections.push_back(sec);
            }
        }
        return req;
    }

    FakeMeasurer measurer_;
    FakeRoleProfiler profiler_;
    int next_render_ = 1;
};

}  // namespace sonora::analyze::measure
