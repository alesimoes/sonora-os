// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Guitar Rebuild apply tests share: a valid proposal, a catalog
// that lacks one plugin, and an analysis that never runs.
#pragma once

#include <memory>
#include <string>
#include <utility>

#include "sonora/api/guitar_rebuild.h"
#include "sonora/api/guitar_rebuild_curve.h"
#include "sonora/mix_analysis_runner.h"
#include "sonora/mix_planner.h"

namespace guitar_rig {

using namespace sonora;

class NoAnalysis : public MixAnalysisRunner {
public:
    void request(const model::Snapshot&, const std::string&) override {}
    std::shared_ptr<const MeasuredMix> latest() override { return nullptr; }
    bool running() override { return false; }
    void reset() override {}
};

// Refuses one URI, as a host without that plugin would.
class Without : public PluginCatalog {
public:
    explicit Without(std::string uri) : uri_(std::move(uri)) {}
    bool resolves(const std::string& uri) const override { return uri != uri_; }

private:
    std::string uri_;
};

inline api::RebuildLayer layer(const char* name, double lo, double hi, double send_db, double width) {
    api::RebuildLayer l;
    l.name = name;
    l.low_hz = lo;
    l.high_hz = hi;
    l.send_db = send_db;
    l.drive_db = 9.0;
    l.width_pct = width;
    return l;
}

// A body layer (band within the AS EQ's reach) and a presence layer with a
// notch and width; a corrective EQ of a high-pass and five bells, so the
// fifth bell needs a second AS EQ.
inline api::RebuildProposal proposal() {
    api::RebuildProposal p;
    using K = api::RebuildEqKind;
    p.corrective_eq = {{K::HighPass, 90.0, 0.0, 0.7}, {K::Bell, 300.0, -3.0, 1.2},
                       {K::Bell, 800.0, 1.5, 1.0},    {K::Bell, 2500.0, 2.0, 1.0},
                       {K::Bell, 3300.0, -4.0, 4.0},  {K::Bell, 6000.0, -2.0, 2.0}};
    p.layers.push_back(layer("Gtr Body", 110.0, 1100.0, -12.0, 100.0));
    api::RebuildLayer presence = layer("Gtr Presence", 1200.0, 5000.0, -15.0, 120.0);
    presence.notch = true;
    presence.notch_hz = 3300.0;
    presence.notch_db = -4.0;
    presence.notch_q = 3.0;
    p.layers.push_back(presence);
    p.notes = {"presence cannot reach target: +0.8 dB short"};
    // Schema /2: the three measures on one grid, flat, so the prediction
    // meets the target and stop "within_tolerance" validates.
    for (api::RebuildCurve* c : {&p.current.curve, &p.target.curve, &p.predicted.measure.curve})
        c->db.assign(api::rebuild_curve_points(c->points_per_octave), 0.0);
    return p;
}

}  // namespace guitar_rig
