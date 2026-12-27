// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_mix_balance/mix_balance_levels.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sonora::ui_mix_balance {

namespace {

std::string db_text(double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%+.1f dB", v);
    return b;
}

float held(double gain_db) {
    return static_cast<float>(std::max(double(model::kMinGainDb), std::min(double(model::kMaxGainDb), gain_db)));
}

}  // namespace

bool scope_moves_faders(Scope scope) { return scope != Scope::Bus; }

LevelRowView level_row(const analyze::LevelMove& move, const std::string& name, double fader_db, bool accepted) {
    LevelRowView r;
    r.id = move.track_id;
    r.name = name;
    r.from = db_text(fader_db);
    r.to = db_text(held(fader_db + move.gain_db));
    r.change = db_text(move.gain_db);
    r.reason = move.reason;
    r.accepted = accepted;
    return r;
}

bool append_level_ops(const std::vector<analyze::LevelMove>& levels, const FaderRead& read, const FaderLookup& now,
                      model::Compound& out, std::vector<FaderMove>& moved, std::string& why) {
    std::vector<model::SetMix> ops;
    std::vector<FaderMove> moves;
    for (const auto& m : levels) {
        std::string name;
        double fader_db = 0.0;
        model::TrackMix mix;
        if (!read(m.track_id, name, fader_db) || !now(m.track_id, mix)) {
            why = "A track of the proposal is not in this session.";
            return false;
        }
        if (std::fabs(double(mix.gain_db) - fader_db) > kFaderSameDb) {
            why = "The fader of " + name + " moved since the analysis. Run Analyse again; nothing was applied.";
            return false;
        }
        const float before = mix.gain_db;
        mix.gain_db = held(double(before) + m.gain_db);
        moves.push_back({mix.track, before, mix.gain_db});
        ops.push_back(model::SetMix{std::move(mix)});
    }
    for (auto& op : ops) out.ops.push_back(std::move(op));
    moved = std::move(moves);
    return true;
}

model::Compound restore_fader_ops(const std::vector<FaderMove>& moved, const FaderLookup& now, int& kept) {
    model::Compound out;
    out.label = "Mix Balance: faders back";
    kept = 0;
    for (const FaderMove& m : moved) {
        model::TrackMix mix;
        if (!now(std::to_string(m.track), mix) || std::fabs(double(mix.gain_db) - double(m.after_db)) > kFaderSameDb) {
            ++kept;
            continue;
        }
        mix.gain_db = m.before_db;
        out.ops.push_back(model::SetMix{std::move(mix)});
    }
    return out;
}

}  // namespace sonora::ui_mix_balance
