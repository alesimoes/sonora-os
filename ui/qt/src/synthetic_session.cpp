// SPDX-License-Identifier: GPL-3.0-or-later
#include "synthetic_session.h"

#include <cstdint>
#include <cstdio>
#include <vector>

#include "sonora/api/fake_engine.h"
#include "sonora/model/operations.h"
#include "sonora/model/session_file.h"

namespace sonora::ui {

namespace {

using model::AutomationParam;
using model::Frames;
using model::Id;

// Slots above the ones the demo's own sends and inserts use (0..2), so the
// two compose on one session.
constexpr std::uint8_t kFirstSlot = 4;
constexpr int kPointsPerLane = 24;
constexpr int kBars = 40;

class Builder {
public:
    explicit Builder(model::Snapshot& s) : s_(s) {}
    bool ok() const { return ok_; }

    void apply(const model::Operation& op) {
        model::Snapshot after;
        std::string why;
        if (model::apply(s_, op, after, why)) {
            s_ = std::move(after);
            return;
        }
        std::fprintf(stderr, "sonora-ui: the synthetic session: %s\n", why.c_str());
        ok_ = false;
    }

    Id next_id() const { return s_.next_id; }
    const model::Snapshot& snapshot() const { return s_; }

private:
    model::Snapshot& s_;
    bool ok_ = true;
};

// A triangle between lo and hi: closed form, no random source.
float wave(int i, int period, int track, float lo, float hi) {
    const int phase = (i + track * 3) % period;
    const float up = static_cast<float>(phase < period / 2 ? phase : period - phase) / static_cast<float>(period / 2);
    return lo + (hi - lo) * up;
}

void add_lanes(Builder& b, Id track, int index, Frames bar) {
    struct Lane {
        AutomationParam param;
        float lo, hi;
    };
    const Lane lanes[kSyntheticLanesPerTrack] = {
        {AutomationParam::Volume, -18.0f, -3.0f},
        {AutomationParam::Pan, -0.8f, 0.8f},
        {AutomationParam::VolumeTrim, -6.0f, 6.0f},
    };
    const Frames end = bar * kBars;
    for (const Lane& l : lanes) {
        model::EditAutomation e;
        e.track = track;
        e.param = l.param;
        e.from = 0;
        e.to = end;
        for (int i = 0; i < kPointsPerLane; ++i) {
            e.points.push_back({end * i / kPointsPerLane, wave(i, 12, index, l.lo, l.hi)});
        }
        b.apply(e);
    }
}

model::PluginRef plugin_ref(const std::vector<api::PluginInfo>& catalog, std::size_t i) {
    model::PluginRef r;
    r.format = catalog[i].format == api::PluginFormat::Vst3 ? model::PluginFormat::Vst3 : model::PluginFormat::Lv2;
    r.id = catalog[i].id;
    r.name = catalog[i].name;
    r.version = catalog[i].version;
    return r;
}

void add_inserts(Builder& b, Id track, const std::vector<api::PluginInfo>& catalog) {
    constexpr std::size_t kGain = 0, kComp = 2;
    for (int k = 0; k < kSyntheticInsertsPerTrack; ++k) {
        model::AddInsert op;
        op.track = track;
        op.insert = b.next_id();
        op.slot = static_cast<std::uint8_t>(kFirstSlot + k);
        op.plugin = plugin_ref(catalog, k % 2 == 0 ? kComp : kGain);
        b.apply(op);
    }
}

void add_sends(Builder& b, Id strip, const Id (&buses)[kSyntheticSendsPerTrack], int index) {
    for (int k = 0; k < kSyntheticSendsPerTrack; ++k) {
        model::AddSend op;
        op.strip = strip;
        op.send = b.next_id();
        op.slot = static_cast<std::uint8_t>(kFirstSlot + k);
        op.bus = buses[k];
        op.mix.level_db = -20.0f + static_cast<float>((index * 5 + k * 3) % 12);
        op.mix.pre = k == 1;
        b.apply(op);
    }
}

}  // namespace

bool add_synthetic_load(model::Snapshot& s) {
    Builder b(s);
    Id buses[kSyntheticSendsPerTrack] = {};
    for (int k = 0; k < kSyntheticSendsPerTrack; ++k) {
        buses[k] = b.next_id();
        b.apply(model::AddBus{buses[k], k == 0 ? "Synthetic A" : "Synthetic B", model::BusMix{}});
    }
    const auto catalog = api::testing::fake_catalog();
    const Frames bar = static_cast<Frames>(s.settings.sample_rate) * 2;
    std::vector<Id> tracks;
    for (const auto& t : s.edit->tracks) {
        if (t->kind != model::TrackKind::Midi) tracks.push_back(t->id);
    }
    int index = 0;
    for (const Id track : tracks) {
        add_lanes(b, track, index, bar);
        add_inserts(b, track, catalog);
        add_sends(b, track, buses, index);
        ++index;
    }
    s.revision = 0;
    return b.ok();
}

std::string synthetic_digest(const model::Snapshot& s) {
    std::string bytes, error;
    if (!model::serialize(s, model::WriteInfo{"synthetic-session", 0}, bytes, error)) return {};
    std::uint64_t h = 1469598103934665603ULL;
    for (const unsigned char c : bytes) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    char hex[17];
    std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(h));
    return hex;
}

}  // namespace sonora::ui
