// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild's fine curves (ADR-0379 §5): the grid, the checks, the
// residual and the JSON form.
#include "guitar_rebuild_curve_wire.h"

#include <cmath>
#include <utility>

namespace sonora::api {

namespace {

bool refuse(std::string& why, const std::string& what) {
    why = what;
    return false;
}

}  // namespace

std::size_t rebuild_curve_points(double ppo) {
    if (!std::isfinite(ppo) || ppo < kMinRebuildCurvePointsPerOctave ||
        ppo > kMaxRebuildCurvePointsPerOctave)
        return 0;
    // The tiny bias keeps an exact octave multiple from rounding one short.
    const double span = std::log2(kRebuildCurveHighHz / kRebuildCurveLowHz) * ppo;
    return static_cast<std::size_t>(std::floor(span + 1e-9)) + 1;
}

double rebuild_curve_hz(double ppo, std::size_t i) {
    return kRebuildCurveLowHz * std::exp2(static_cast<double>(i) / ppo);
}

bool validate_rebuild_curve(const RebuildCurve& c, bool allow_empty, const char* where,
                            std::string& why) {
    const std::string at = std::string(where) + " curve ";
    if (c.db.empty() && allow_empty) return true;
    const std::size_t n = rebuild_curve_points(c.points_per_octave);
    if (n == 0) return refuse(why, at + "points_per_octave is outside 96..288");
    if (c.db.size() != n)
        return refuse(why, at + "needs " + std::to_string(n) + " points, has " +
                               std::to_string(c.db.size()));
    for (const double d : c.db)
        if (!std::isfinite(d) || std::fabs(d) > kMaxRebuildCurveDb)
            return refuse(why, at + "has a point out of range");
    return true;
}

bool rebuild_curve_residual(const RebuildCurve& target, const RebuildCurve& predicted,
                            RebuildCurve& out) {
    if (target.db.empty() || target.points_per_octave != predicted.points_per_octave ||
        target.db.size() != predicted.db.size())
        return false;
    out.points_per_octave = target.points_per_octave;
    out.db.resize(target.db.size());
    for (std::size_t i = 0; i < target.db.size(); ++i) out.db[i] = target.db[i] - predicted.db[i];
    return true;
}

void write_rebuild_curve(std::string& o, const RebuildCurve& c) {
    o += "{\"points_per_octave\":";
    json_lite::write_number(o, c.points_per_octave);
    o += ",\"db\":[";
    for (std::size_t i = 0; i < c.db.size(); ++i) {
        if (i) o += ',';
        json_lite::write_number(o, c.db[i]);
    }
    o += "]}";
}

bool read_rebuild_curve(const json_lite::Value& v, const char* where, RebuildCurve& out,
                        std::string& why) {
    using json_lite::Value;
    const std::string at = std::string(where) + " curve ";
    if (v.type != Value::Type::Object) return refuse(why, at + "is not an object");
    const Value* ppo = nullptr;
    const Value* db = nullptr;
    for (const auto& m : v.members) {
        if (m.first == "points_per_octave") ppo = &m.second;
        else if (m.first == "db") db = &m.second;
        else return refuse(why, at + m.first + " is an unknown key");
    }
    if (!ppo || !db) return refuse(why, at + "is missing points_per_octave or db");
    if (ppo->type != Value::Type::Number || db->type != Value::Type::Array)
        return refuse(why, at + "has the wrong type");
    if (db->items.size() > kMaxRebuildCurvePoints)
        return refuse(why, at + "has more than 2048 points");
    RebuildCurve c;
    c.points_per_octave = ppo->number;
    c.db.reserve(db->items.size());
    for (const Value& x : db->items) {
        if (x.type != Value::Type::Number) return refuse(why, at + "db has the wrong type");
        c.db.push_back(x.number);
    }
    out = std::move(c);
    return true;
}

}  // namespace sonora::api
