// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/tonaltrim/match_target.h"

#include <algorithm>
#include <cmath>

#include "sonora/json/json.h"
#include "sonora/tonaltrim/target.h"

namespace sonora::tonaltrim {
namespace {

bool read_array(const json::Value* a, std::vector<double>& out) {
    if (a == nullptr || !a->is_array() || a->items().size() > kMaxMatchFilePoints) return false;
    out.clear();
    out.reserve(a->items().size());
    for (const auto& item : a->items()) {
        double d = 0.0;
        if (!item.is_number() || !item.to_double(d) || !std::isfinite(d)) return false;
        out.push_back(d);
    }
    return true;
}

// Linear in log frequency between the file's points, the end values held.
double interpolate(const std::vector<double>& hz, const std::vector<double>& v, std::size_t& j, double f) {
    if (f <= hz.front()) return v.front();
    if (f >= hz.back()) return v.back();
    while (hz[j + 1] < f) ++j;
    const double t = std::log(f / hz[j]) / std::log(hz[j + 1] / hz[j]);
    return v[j] + t * (v[j + 1] - v[j]);
}

}  // namespace

bool match_target_from_points(const std::vector<double>& hz, const std::vector<double>& db,
                              const std::vector<double>& weight, const std::vector<double>& grid_hz,
                              MatchTarget& out, std::string& error) {
    if (hz.size() != db.size() || (!weight.empty() && weight.size() != hz.size())) {
        error = "target: bands_hz, db and weight differ in length";
        return false;
    }
    if (hz.size() < kMinTargetPoints || hz.size() > kMaxMatchFilePoints) {
        error = "target: needs 8 to 16384 points";
        return false;
    }
    for (std::size_t i = 0; i < hz.size(); ++i) {
        const bool w_ok = weight.empty() || (std::isfinite(weight[i]) && weight[i] >= 0.0 && weight[i] <= 1.0);
        if (!std::isfinite(hz[i]) || !std::isfinite(db[i]) || hz[i] <= 0.0 || (i > 0 && hz[i] <= hz[i - 1]) ||
            !w_ok) {
            error = "target: frequencies must be positive and strictly ascending, levels finite, weights in 0 .. 1";
            return false;
        }
    }
    out.db.assign(grid_hz.size(), 0.0);
    out.weight.assign(grid_hz.size(), 1.0);
    std::size_t jd = 0, jw = 0;
    for (std::size_t i = 0; i < grid_hz.size(); ++i) {
        out.db[i] = interpolate(hz, db, jd, grid_hz[i]);
        if (!weight.empty()) out.weight[i] = std::clamp(interpolate(hz, weight, jw, grid_hz[i]), 0.0, 1.0);
    }
    return true;
}

bool parse_match_reference_json(std::string_view text, const std::vector<double>& grid_hz, MatchTarget& out,
                                std::string& error) {
    json::Value root;
    json::Error e;
    if (!json::parse(text, root, e)) {
        error = "reference spectrum: " + e.message;
        return false;
    }
    const json::Value* bands = root.is_object() ? root.find("bands_hz") : nullptr;
    const json::Value* levels = root.is_object() ? root.find("reference_db") : nullptr;
    if (bands == nullptr || levels == nullptr || !bands->is_array() || !levels->is_array() ||
        bands->items().size() != levels->items().size() || bands->items().size() > kMaxMatchFilePoints) {
        error = "reference spectrum: expected bands_hz and reference_db of the same length";
        return false;
    }
    std::vector<double> hz, db;
    for (std::size_t i = 0; i < bands->items().size(); ++i) {
        double f = 0.0, d = 0.0;
        const json::Value& band = bands->items()[i];
        const json::Value& level = levels->items()[i];
        // A silent band is null in the report: it is no point of the shape.
        if (!band.is_number() || !band.to_double(f) || !level.is_number() || !level.to_double(d)) continue;
        if (!std::isfinite(f) || !std::isfinite(d)) continue;
        hz.push_back(f);
        db.push_back(d);
    }
    return match_target_from_points(hz, db, {}, grid_hz, out, error);
}

bool parse_match_target_json(std::string_view text, const std::vector<double>& grid_hz, MatchTarget& out,
                             std::string& error) {
    json::Value root;
    json::Error e;
    if (!json::parse(text, root, e)) {
        error = "target: " + e.message;
        return false;
    }
    if (!root.is_object()) {
        error = "target: not an object";
        return false;
    }
    for (const auto& m : root.members()) {
        if (m.first != "bands_hz" && m.first != "db" && m.first != "weight") {
            error = "target: expected {\"bands_hz\": [...], \"db\": [...], \"weight\": [...] (optional)}";
            return false;
        }
    }
    std::vector<double> hz, db, weight;
    if (!read_array(root.find("bands_hz"), hz) || !read_array(root.find("db"), db) ||
        (root.find("weight") != nullptr && !read_array(root.find("weight"), weight))) {
        error = "target: bands_hz, db and weight must be arrays of numbers";
        return false;
    }
    return match_target_from_points(hz, db, weight, grid_hz, out, error);
}

}  // namespace sonora::tonaltrim
