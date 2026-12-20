// SPDX-License-Identifier: GPL-3.0-or-later
//
// Deterministic fakes of the measurement API: canned reports that pass the
// validator, the same bytes for the same request, so the layers above
// (Learn, Role Analysis, agent tools) are tested before A1 lands.
#pragma once

#include <string>

#include "sonora/analyze/measure/measure.h"
#include "sonora/analyze/measure/role_profile.h"

namespace sonora::analyze::measure {

// A request without audio stands for a 60 s source at 48 kHz.
inline bool canned_sections(const MeasureRequest& req, MeasureReport& r, std::string& error) {
    r.sample_rate = req.audio.sample_rate > 0 ? req.audio.sample_rate : 48000;
    const double length = req.audio.frames > 0
                              ? static_cast<double>(req.audio.frames) / r.sample_rate
                              : 60.0;
    r.sections.clear();
    if (req.sections.empty()) {
        SectionRecord whole;
        record_section(Section{0.0, length}, r.sample_rate, length, whole, error);
        r.sections.push_back(whole);
        return true;
    }
    for (const Section& s : req.sections) {
        SectionRecord rec;
        if (!record_section(s, r.sample_rate, length, rec, error)) return false;
        r.sections.push_back(rec);
    }
    return true;
}

inline MeasureReport canned_report(ReportKind kind, const std::string& source) {
    MeasureReport r;
    r.kind = kind;
    r.source = source;
    r.sections.push_back(SectionRecord{0.0, 60.0, 60.0, 2880000});
    r.loudness = {-18.0, 6.0, -1.0, 14.0, 12.0, false, 0.0};
    r.stereo.correlation = 0.8;
    r.stereo.side_mid_db = -6.0;
    for (const BroadBand& b : kStereoBands) r.stereo.bands.push_back({b.name, 0.8, -6.0});
    for (int i = 0; i < kGridBands; ++i) {
        Band b;
        b.center_hz = grid_center_hz(i);
        r.bands.push_back(b);
    }
    if (kind != ReportKind::Measure)
        for (const BroadBand& b : kToneBands) r.tone.push_back({b.name, 0.0, 0.0, false});
    apply_cut_here_rule(r);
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
        MeasureReport r = canned_report(ReportKind::Measure, request.source);
        if (!canned_sections(request, r, error)) return false;
        out = r;
        return true;
    }

    bool compare(const MeasureRequest& a, const MeasureRequest& b,
                 MeasureReport& out, std::string& error) override {
        ++calls;
        if (a.source.empty() || b.source.empty()) {
            error = "compare: source label is empty";
            return false;
        }
        MeasureReport r = canned_report(ReportKind::Compare, a.source + " vs " + b.source);
        if (!canned_sections(b, r, error)) return false;
        r.bands[0].gain_db = -1.5;
        r.tone[0].delta_db = 1.5;
        out = r;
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
        MeasureReport r = canned_report(ReportKind::RoleProfile, request.raw.source.empty()
                                                                     ? request.role
                                                                     : request.raw.source);
        r.role = request.role;
        if (!canned_sections(request.raw, r, error)) return false;
        r.loudness.has_level_re_mix = true;
        r.loudness.level_re_mix_lu = -6.0;
        // The lowest band is empty in the raw strip (under a high-pass): it
        // becomes cut_here and carries a cut; the next band a boost.
        r.bands[0].level_db = -45.0;
        apply_cut_here_rule(r);
        r.bands[0].gain_db = -2.0;
        r.bands[0].target_db = -2.0;
        r.bands[1].gain_db = 1.0;
        r.bands[1].target_db = 1.0;
        r.tone[0].delta_db = 6.8;
        r.tone[0].target_db = 6.8;
        r.tone[5].delta_db = -8.0;   // an empty raw air band: cut only
        r.tone[5].target_db = -8.0;
        r.tone[5].cut_here = true;
        r.role_targets = {{-6.3, -5.7, -6.0}, {12.4, 12.1, 12.1}, {8.3, 6.2, 6.2}, {0.0, 0.27, 0.27}};
        r.paths.push_back({"path 1", 1.0, -6.7, PathPriority::Essential, true});
        r.paths.push_back({"path 2", 0.1, -14.0, PathPriority::Cosmetic, true});
        out = r;
        return true;
    }
};

}  // namespace sonora::analyze::measure
