// SPDX-License-Identifier: GPL-3.0-or-later
//
// Deterministic fakes of the measurement API: canned reports that pass the
// validator, the same bytes for the same request, so the layers above
// (Learn, Role Analysis, agent tools) are tested before A1 lands.
#pragma once

#include <cmath>
#include <string>

#include "sonora/analyze/measure/measure.h"
#include "sonora/analyze/measure/role_profile.h"

namespace sonora::analyze::measure {

// 1/6-octave centres from 31.25 Hz upward, `count` of them, flat at 0 dB.
inline void fill_canned_bands(MeasureReport& r, int count) {
    r.bands.clear();
    for (int i = 0; i < count; ++i) {
        Band b;
        b.center_hz = 31.25 * std::pow(2.0, i / 6.0);
        r.bands.push_back(b);
    }
}

inline MeasureReport canned_report(ReportKind kind, const std::string& source) {
    MeasureReport r;
    r.kind = kind;
    r.source = source;
    r.loudness = {-18.0, 6.0, -1.0, 12.0};
    r.stereo = {0.8, 6.0};
    fill_canned_bands(r, 54);  // 31.25 Hz .. ~16 kHz
    return r;
}

class FakeMeasurer final : public Measurer {
public:
    int calls = 0;

    bool measure(const MeasureRequest& request, MeasureReport& out,
                 std::string& error) override {
        ++calls;
        if (request.source.empty()) {
            error = "measure: source label is empty";
            return false;
        }
        out = canned_report(ReportKind::Measure, request.source);
        return true;
    }

    bool compare(const MeasureRequest& a, const MeasureRequest& b,
                 MeasureReport& out, std::string& error) override {
        ++calls;
        if (a.source.empty() || b.source.empty()) {
            error = "compare: source label is empty";
            return false;
        }
        out = canned_report(ReportKind::Compare, a.source + " vs " + b.source);
        out.bands[0].gain_db = -1.5;
        return true;
    }
};

class FakeRoleProfiler final : public RoleProfiler {
public:
    bool profile(const RoleProfileRequest& request, MeasureReport& out,
                 std::string& error) override {
        if (request.role.empty()) {
            error = "role_profile: role is empty";
            return false;
        }
        out = canned_report(ReportKind::RoleProfile, request.role);
        // The lowest band is a cut-only band with a cut, the next a
        // free band with a boost: both shapes a consumer must handle.
        out.bands[0].cut_here = true;
        out.bands[0].gain_db = -2.0;
        out.bands[0].target_db = -2.0;
        out.bands[1].gain_db = 1.0;
        out.bands[1].target_db = 1.0;
        return true;
    }
};

}  // namespace sonora::analyze::measure
