// SPDX-License-Identifier: GPL-3.0-or-later
//
// A session with Finisher-like plug-ins on two tracks and the Master, and
// fake telemetry for them, for the tips' tests: a real ModelDocument and
// InsertController, no engine and no audio. The plug-ins are described by
// what they publish (the ids the tips read), as the catalog would.
#pragma once

#include <cstdio>
#include <string>
#include <vector>

#include "insert_controller.h"
#include "sonora/api/fake_engine.h"
#include "sonora/api/messages.h"
#include "timeline_document.h"

namespace tips_rig {

using namespace sonora;
using namespace sonora::ui;

inline api::PluginParam param(uint32_t index, const char* key, float max, float def) {
    api::PluginParam p;
    p.index = index;
    p.key = key;
    p.name = key;
    p.min = 0.0f;
    p.max = max;
    p.default_value = def;
    return p;
}

// Meters gr, in, out, balance, width, open, sat, trim_rms; curves applied,
// excess: the Finisher's tables. master: also the master's own parameters.
inline api::PluginInfo finisher_like(const char* id, const char* name, bool master, uint32_t channels = 2) {
    api::PluginInfo p;
    p.format = api::PluginFormat::Lv2;
    p.id = id;
    p.name = name;
    p.inputs = p.outputs = channels;
    p.params = {param(0, "depth", 100.0f, 60.0f), param(1, "profile", 6.0f, 0.0f)};
    if (master) {
        p.params.push_back(param(2, "width", 100.0f, 50.0f));
        p.params.push_back(param(3, "balance", 100.0f, 100.0f));
    }
    const char* meters[] = {"gr", "in", "out", "balance", "width", "open", "sat", "trim_rms"};
    for (uint32_t i = 0; i < 8; ++i) {
        api::PluginMeterInfo m;
        m.slot = i;
        m.id = meters[i];
        m.name = meters[i];
        p.meters.push_back(m);
    }
    const char* curves[] = {"applied", "excess"};
    for (uint32_t i = 0; i < 2; ++i) {
        api::PluginCurveInfo c;
        c.slot = i;
        c.id = curves[i];
        c.name = curves[i];
        c.points = 24;
        p.curves.push_back(c);
    }
    return p;
}

// The Finisher as built since ADR-0356 decision 4: no `sat` meter (the host
// counts the bands at Range from `applied`), and a `range` parameter.
inline api::PluginInfo finisher_without_sat(const char* id, const char* name, bool master) {
    api::PluginInfo p = finisher_like(id, name, master);
    p.meters.erase(p.meters.begin() + 6);  // the other meters keep their slots
    p.params.push_back(param(static_cast<uint32_t>(p.params.size()), "range", 6.0f, 4.0f));
    return p;
}

// Band centres are ERB spaced from 30 Hz to 16 kHz (30, 81, 142, 215 ...):
// indexes 1..2 sit in 60-150 Hz and 16..21 in 4-12 kHz.
struct Frame {
    std::vector<float> excess = std::vector<float>(24, 0.0f);
    std::vector<float> applied = std::vector<float>(24, 0.0f);
    float gr = 0.0f, balance = 0.0f, width = -11.0f, open = 0.0f, sat = 0.0f;
};

inline api::PluginTelemetry telemetry(model::Id insert, const Frame& f, uint32_t sequence = 1) {
    api::PluginTelemetry t;
    t.insert = insert;
    t.sequence = sequence;
    t.meter_mask = 0xFF;
    t.meters = {f.gr, -12.0f, -12.0f, f.balance, f.width, f.open, f.sat, 1.0f};
    t.curves = {f.applied, f.excess};
    return t;
}

struct Rig {
    ModelDocument doc{make_empty_session(2, 48000)};
    InsertController inserts{doc};
    int master_plugin = -1, track_plugin = -1, plain_plugin = -1, no_sat_plugin = -1;

    Rig() {
        api::PluginCatalog cat;
        cat.plugins = api::testing::fake_catalog();
        master_plugin = static_cast<int>(cat.plugins.size());
        cat.plugins.push_back(finisher_like("urn:test:finisher", "Finisher", true));
        track_plugin = static_cast<int>(cat.plugins.size());
        // The empty session's tracks are mono: the track variant's mono layout.
        cat.plugins.push_back(finisher_like("urn:test:finisher-track", "Finisher Track", false, 1));
        plain_plugin = static_cast<int>(cat.plugins.size());
        api::PluginInfo plain = finisher_like("urn:test:plain", "Plain", false, 1);
        plain.meters.resize(3);  // gr, in, out only
        cat.plugins.push_back(plain);
        no_sat_plugin = static_cast<int>(cat.plugins.size());
        cat.plugins.push_back(finisher_without_sat("urn:test:finisher-nosat", "Finisher NoSat", true));
        inserts.set_catalog(cat);
    }
    int master_strip() const { return inserts.strip_count() - 1; }
    // Adds plug-in `plugin` on `strip` and returns the insert's id (0: refused).
    model::Id add(int strip, int plugin, int slot = 0) {
        std::string why;
        if (!inserts.add(strip, slot, plugin, why)) {
            std::fprintf(stderr, "add refused: %s\n", why.c_str());
            return 0;
        }
        return inserts.slot(strip, slot).insert;
    }
};

}  // namespace tips_rig
