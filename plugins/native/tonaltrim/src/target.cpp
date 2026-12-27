// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/tonaltrim/target.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>

#include "sonora/json/json.h"
#include "sonora/tonaltrim/bands.h"

namespace sonora::tonaltrim {
namespace {

bool read_number(const json::Value& v, double& out) {
    return v.is_number() && v.to_double(out) && std::isfinite(out);
}

// Reads an array of numbers; with allow_null a null becomes NaN (an
// unmeasurable band in a report).
bool read_array(const json::Value* a, bool allow_null, std::vector<double>& out,
                std::size_t limit = kMaxTargetPoints) {
    if (a == nullptr || !a->is_array() || a->items().size() > limit) return false;
    out.clear();
    for (const auto& item : a->items()) {
        double d = 0.0;
        if (item.is_null() && allow_null) {
            out.push_back(std::nan(""));
        } else if (read_number(item, d)) {
            out.push_back(d);
        } else {
            return false;
        }
    }
    return true;
}

bool only_keys(const json::Value& o, std::initializer_list<const char*> keys) {
    for (const auto& m : o.members()) {
        bool known = false;
        for (const char* k : keys) known = known || m.first == k;
        if (!known) return false;
    }
    return true;
}

bool parse_object(std::string_view text, const char* what, json::Value& root, std::string& error) {
    json::Error e;
    if (!json::parse(text, root, e)) {
        error = std::string(what) + ": " + e.message;
        return false;
    }
    if (!root.is_object()) {
        error = std::string(what) + ": not an object";
        return false;
    }
    return true;
}

// Drops NaN points (unmeasurable bands) keeping the rest in order.
void drop_invalid(const std::vector<double>& hz, const std::vector<double>& db, std::vector<double>& ohz,
                  std::vector<double>& odb) {
    for (std::size_t i = 0; i < hz.size(); ++i) {
        if (std::isfinite(db[i])) {
            ohz.push_back(hz[i]);
            odb.push_back(db[i]);
        }
    }
}

// Mean removed (only the shape counts) and clamped, so a typo cannot poison
// the decider's arithmetic.
void store_shape(const std::array<double, kBands>& v, TargetShape& out) {
    double mean = 0.0;
    for (double x : v) mean += x;
    mean /= kBands;
    for (std::uint32_t b = 0; b < kBands; ++b) {
        out.db[b] = std::max(-kTargetLimitDb, std::min(kTargetLimitDb, v[b] - mean));
    }
}

}  // namespace

TargetShape neutral_target() noexcept { return TargetShape{}; }

const std::array<double, kMasterBands>& master_band_centres() noexcept {
    static const std::array<double, kMasterBands> k = {40,   50,   63,   80,   100,  125,  160,  200,  250,
                                                       315,  400,  500,  630,  800,  1000, 1250, 1600, 2000,
                                                       2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500, 16000};
    return k;
}

bool target_from_points(const std::vector<double>& hz, const std::vector<double>& db, TargetShape& out,
                        std::string& error) {
    if (hz.size() != db.size()) {
        error = "target: bands_hz and db differ in length";
        return false;
    }
    if (hz.size() < kMinTargetPoints || hz.size() > kMaxTargetPoints) {
        error = "target: needs 8 to 128 points";
        return false;
    }
    for (std::size_t i = 0; i < hz.size(); ++i) {
        if (!std::isfinite(hz[i]) || !std::isfinite(db[i]) || hz[i] <= 0.0 || (i > 0 && hz[i] <= hz[i - 1])) {
            error = "target: frequencies must be positive and strictly ascending, levels finite";
            return false;
        }
    }
    const auto centres = band_centres();
    std::array<double, kBands> v{};
    std::size_t j = 0;
    for (std::uint32_t b = 0; b < kBands; ++b) {
        const double f = centres[b];
        if (f <= hz.front()) {
            v[b] = db.front();
        } else if (f >= hz.back()) {
            v[b] = db.back();
        } else {
            while (hz[j + 1] < f) ++j;
            const double t = std::log(f / hz[j]) / std::log(hz[j + 1] / hz[j]);
            v[b] = db[j] + t * (db[j + 1] - db[j]);
        }
    }
    store_shape(v, out);
    return true;
}

bool target_from_spectrum(const std::vector<double>& hz, const std::vector<double>& db,
                          const std::vector<double>& weight, TargetShape& out, std::string& error) {
    const std::size_t n = hz.size();
    if (n != db.size() || (!weight.empty() && weight.size() != n)) {
        error = "target: bands_hz, db and weight differ in length";
        return false;
    }
    if (n < kMinTargetPoints || n > kMaxSpectrumPoints) {
        error = "target: a measured spectrum needs 8 to 16384 points";
        return false;
    }
    for (std::size_t i = 0; i < n; ++i) {
        const bool w_ok = weight.empty() || (std::isfinite(weight[i]) && weight[i] >= 0.0 && weight[i] <= 1.0);
        if (!std::isfinite(hz[i]) || !std::isfinite(db[i]) || hz[i] <= 0.0 || (i > 0 && hz[i] <= hz[i - 1]) || !w_ok) {
            error = "target: frequencies must be positive and strictly ascending, levels finite, weights in 0 .. 1";
            return false;
        }
    }
    // Per point: its level against pink noise's at that frequency (pink's
    // level per bin is 1 / f), and the log-frequency span it stands for
    // (trapezoid), so the grid's own spacing does not weigh the mean.
    std::vector<double> rel(n), span(n);
    for (std::size_t i = 0; i < n; ++i) {
        rel[i] = std::max(-400.0, std::min(400.0, db[i])) + 10.0 * std::log10(hz[i] / 1000.0);
        const double lo = hz[i == 0 ? 0 : i - 1], hi = hz[i + 1 == n ? n - 1 : i + 1];
        span[i] = 0.5 * std::log(hi / lo) * (weight.empty() ? 1.0 : weight[i]);
    }
    // The band edges are the geometric means of neighbouring centres; the
    // outer edges mirror the inner ones.
    const auto centres = band_centres();
    std::array<double, kBands> v{};
    std::array<bool, kBands> have{};
    std::size_t at = 0;
    for (std::uint32_t b = 0; b < kBands; ++b) {
        const double lo = b == 0 ? centres[0] * centres[0] / std::sqrt(centres[0] * centres[1])
                                 : std::sqrt(centres[b - 1] * centres[b]);
        const double hi = b + 1 == kBands ? centres[b] * centres[b] / std::sqrt(centres[b - 1] * centres[b])
                                          : std::sqrt(centres[b] * centres[b + 1]);
        while (at < n && hz[at] < lo) ++at;
        double power = 0.0, total = 0.0;
        for (std::size_t i = at; i < n && hz[i] < hi; ++i) {
            power += span[i] * std::pow(10.0, rel[i] / 10.0);
            total += span[i];
        }
        if (total > 0.0 && power > 0.0) {
            v[b] = 10.0 * std::log10(power / total);
            have[b] = true;
        }
    }
    // A band with no trusted point inside the measured range: between the
    // points either side of its centre, linear in log frequency.
    std::size_t j = 0;
    std::int32_t first = -1, last = -1;
    for (std::uint32_t b = 0; b < kBands; ++b) {
        const double f = centres[b];
        const bool inside = f > hz.front() && f < hz.back();
        if (!have[b] && inside) {
            while (hz[j + 1] < f) ++j;
            const double t = std::log(f / hz[j]) / std::log(hz[j + 1] / hz[j]);
            v[b] = rel[j] + t * (rel[j + 1] - rel[j]);
            have[b] = true;
        }
        if (have[b]) {
            if (first < 0) first = static_cast<std::int32_t>(b);
            last = static_cast<std::int32_t>(b);
        }
    }
    if (first < 0) {
        error = "target: the measured spectrum covers none of the bands (30 Hz to 16 kHz)";
        return false;
    }
    // Beyond the measured range nothing is known: the last measured band is held.
    for (std::int32_t b = 0; b < static_cast<std::int32_t>(kBands); ++b) {
        if (b < first) v[static_cast<std::size_t>(b)] = v[static_cast<std::size_t>(first)];
        if (b > last) v[static_cast<std::size_t>(b)] = v[static_cast<std::size_t>(last)];
    }
    store_shape(v, out);
    return true;
}

bool parse_target_json(std::string_view text, TargetShape& out, std::string& error) {
    json::Value root;
    if (!parse_object(text, "target", root, error)) return false;
    std::vector<double> hz, db, weight;
    const json::Value* w = root.find("weight");
    if (!only_keys(root, {"bands_hz", "db", "weight"}) ||
        !read_array(root.find("bands_hz"), false, hz, kMaxSpectrumPoints) ||
        !read_array(root.find("db"), false, db, kMaxSpectrumPoints) ||
        (w != nullptr && !read_array(w, false, weight, kMaxSpectrumPoints))) {
        error = "target: expected {\"bands_hz\": [numbers], \"db\": [numbers]}";
        return false;
    }
    // Match's format (a weight per point, or denser than a shape ever is) is
    // a measured spectrum; anything else is the shape it always was.
    if (w != nullptr || hz.size() > kMaxTargetPoints) return target_from_spectrum(hz, db, weight, out, error);
    return target_from_points(hz, db, out, error);
}

bool target_to_json(const TargetShape& shape, std::string& out, std::string& error) {
    json::Value o = json::Value::object();
    json::Value hz = json::Value::array();
    json::Value db = json::Value::array();
    const auto centres = band_centres();
    for (std::uint32_t b = 0; b < kBands; ++b) {
        hz.push(json::Value::number_float(static_cast<float>(centres[b])));
        db.push(json::Value::number_float(static_cast<float>(shape.db[b])));
    }
    o.set("bands_hz", std::move(hz));
    o.set("db", std::move(db));
    return json::write(o, out, error);
}

bool target_from_master_report(std::string_view report_json, TargetShape& out, std::string& error) {
    json::Value root;
    if (!parse_object(report_json, "master report", root, error)) return false;
    const auto& grid = master_band_centres();
    for (const char* which : {"after", "before"}) {
        const json::Value* d = root.find(which);
        if (d == nullptr || !d->is_object()) continue;
        std::vector<double> level, dev;
        if (!read_array(d->find("band_db"), true, level) || !read_array(d->find("deviation_db"), true, dev) ||
            level.size() != kMasterBands || dev.size() != kMasterBands) {
            continue;
        }
        std::vector<double> hz(grid.begin(), grid.end()), tgt(kMasterBands);
        for (std::size_t i = 0; i < kMasterBands; ++i) tgt[i] = level[i] - dev[i];  // NaN stays NaN
        std::vector<double> vhz, vdb;
        drop_invalid(hz, tgt, vhz, vdb);
        if (vhz.size() >= kMinValidThirdOctaveBands) return target_from_points(vhz, vdb, out, error);
    }
    error = "master report: no diagnosis with 16 valid bands";
    return false;
}

bool target_from_reference_spectrum(std::string_view report_json, TargetShape& out, std::string& error) {
    json::Value root;
    if (!parse_object(report_json, "reference spectrum", root, error)) return false;
    std::vector<double> hz, db;
    if (!read_array(root.find("bands_hz"), false, hz) || !read_array(root.find("reference_db"), true, db) ||
        hz.size() != db.size()) {
        error = "reference spectrum: expected bands_hz and reference_db of the same length";
        return false;
    }
    std::vector<double> vhz, vdb;
    drop_invalid(hz, db, vhz, vdb);
    if (vhz.size() < kMinValidThirdOctaveBands) {
        error = "reference spectrum: too short, quiet or narrow (fewer than 16 valid bands)";
        return false;
    }
    return target_from_points(vhz, vdb, out, error);
}

const std::vector<FactoryTarget>& factory_targets() {
    static const std::vector<FactoryTarget> k = {
        {"neutral", "Neutral", 0.0},
        {"warm", "Warm", -1.0},
        {"open", "Open", 1.0},
    };
    return k;
}

bool factory_target(std::string_view id, TargetShape& out) {
    for (const auto& f : factory_targets()) {
        if (id != f.id) continue;
        const auto centres = band_centres();
        std::array<double, kBands> v{};
        for (std::uint32_t b = 0; b < kBands; ++b) {
            v[b] = f.tilt_db_per_octave * std::log2(centres[b] / 1000.0);
        }
        store_shape(v, out);
        return true;
    }
    return false;
}

}  // namespace sonora::tonaltrim
