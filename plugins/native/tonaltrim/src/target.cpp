// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/tonaltrim/target.h"

#include <algorithm>
#include <cmath>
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
bool read_array(const json::Value* a, bool allow_null, std::vector<double>& out) {
    if (a == nullptr || !a->is_array() || a->items().size() > kMaxTargetPoints) return false;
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

bool parse_target_json(std::string_view text, TargetShape& out, std::string& error) {
    json::Value root;
    if (!parse_object(text, "target", root, error)) return false;
    std::vector<double> hz, db;
    if (!only_keys(root, {"bands_hz", "db"}) || !read_array(root.find("bands_hz"), false, hz) ||
        !read_array(root.find("db"), false, db)) {
        error = "target: expected {\"bands_hz\": [numbers], \"db\": [numbers]}";
        return false;
    }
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
