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

// Which of the grid the file covers, and no weight beyond it.
void apply_coverage(double file_low, double file_high, const std::vector<double>& grid, MatchTarget& t) {
    const auto n = static_cast<std::uint32_t>(grid.size());
    t.cover_first = 0;
    t.cover_last = n - 1;
    t.cover_low_hz = t.cover_high_hz = 0.0;
    const double slack = std::pow(2.0, kMatchCoverSlackOctaves);
    const bool short_low = file_low > grid.front() * slack, short_high = file_high * slack < grid.back();
    if (!short_low && !short_high) return;
    const double low = std::max(file_low, grid.front()), high = std::min(file_high, grid.back());
    if (!(high > low) || std::log2(high / low) < kMatchMinCoverOctaves) {
        std::fill(t.weight.begin(), t.weight.end(), 0.0);
        t.cover_low_hz = t.cover_high_hz = std::clamp(low, grid.front(), grid.back());
        return;
    }
    t.cover_low_hz = low;
    t.cover_high_hz = high;
    if (short_low) t.cover_first = static_cast<std::uint32_t>(std::lower_bound(grid.begin(), grid.end(), low) - grid.begin());
    if (short_high) t.cover_last = static_cast<std::uint32_t>(std::upper_bound(grid.begin(), grid.end(), high) - grid.begin()) - 1;
    for (std::uint32_t i = 0; i < n; ++i) {
        double in = 1.0;
        if (short_low) in = std::min(in, std::log2(grid[i] / low) / kMatchCoverFadeOctaves);
        if (short_high) in = std::min(in, std::log2(high / grid[i]) / kMatchCoverFadeOctaves);
        t.weight[i] *= std::clamp(in, 0.0, 1.0);
    }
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
    if (grid_hz.empty()) return true;
    std::size_t jd = 0, jw = 0;
    for (std::size_t i = 0; i < grid_hz.size(); ++i) {
        out.db[i] = interpolate(hz, db, jd, grid_hz[i]);
        if (!weight.empty()) out.weight[i] = std::clamp(interpolate(hz, weight, jw, grid_hz[i]), 0.0, 1.0);
    }
    apply_coverage(hz.front(), hz.back(), grid_hz, out);
    return true;
}

void smooth_match_target(const MatchGridSpec& spec, const std::vector<double>& grid_hz, MatchTarget& t) {
    const auto n = static_cast<std::int64_t>(grid_hz.size());
    const std::vector<double> db = t.db;
    for (std::int64_t i = 0; i < n; ++i) {
        const auto u = static_cast<std::size_t>(i);
        const double oct = grid_hz[u] < spec.smooth_corner_hz ? spec.smooth_low_octaves : spec.smooth_octaves;
        if (oct <= kMatchSmoothOctaves) continue;
        const auto half = static_cast<std::int64_t>(std::llround(0.5 * oct * spec.points_per_octave));
        const std::int64_t lo = std::max<std::int64_t>(i - half, t.cover_first);
        const std::int64_t hi = std::min<std::int64_t>(i + half, t.cover_last);
        if (hi < lo) continue;
        double sum = 0.0;
        for (std::int64_t j = lo; j <= hi; ++j) sum += std::pow(10.0, db[static_cast<std::size_t>(j)] / 10.0);
        const double mean = 10.0 * std::log10(sum / static_cast<double>(hi - lo + 1));
        if (std::isfinite(mean)) t.db[u] = mean;
    }
}

bool read_match_reference_json(std::string_view text, MatchPoints& out, std::string& error) {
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
    out = {};
    for (std::size_t i = 0; i < bands->items().size(); ++i) {
        double f = 0.0, d = 0.0;
        const json::Value& band = bands->items()[i];
        const json::Value& level = levels->items()[i];
        // A silent band is null in the report: it is no point of the shape.
        if (!band.is_number() || !band.to_double(f) || !level.is_number() || !level.to_double(d)) continue;
        if (!std::isfinite(f) || !std::isfinite(d)) continue;
        out.hz.push_back(f);
        out.db.push_back(d);
    }
    return true;
}

bool parse_match_reference_json(std::string_view text, const std::vector<double>& grid_hz, MatchTarget& out,
                                std::string& error) {
    MatchPoints p;
    return read_match_reference_json(text, p, error) &&
           match_target_from_points(p.hz, p.db, {}, grid_hz, out, error);
}

bool read_match_target_json(std::string_view text, MatchPoints& out, std::string& error) {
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
    out = {};
    if (!read_array(root.find("bands_hz"), out.hz) || !read_array(root.find("db"), out.db) ||
        (root.find("weight") != nullptr && !read_array(root.find("weight"), out.weight))) {
        error = "target: bands_hz, db and weight must be arrays of numbers";
        return false;
    }
    return true;
}

bool parse_match_target_json(std::string_view text, const std::vector<double>& grid_hz, MatchTarget& out,
                             std::string& error) {
    MatchPoints p;
    return read_match_target_json(text, p, error) &&
           match_target_from_points(p.hz, p.db, p.weight, grid_hz, out, error);
}

}  // namespace sonora::tonaltrim
