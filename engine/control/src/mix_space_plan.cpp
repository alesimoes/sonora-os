// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ambience planner (plan ai.mix_space sections 1 and 4, ADR-0335/0336).
// It builds a SpaceProposal from the session's sub-roles, validates it
// against the hard limits, drops what breaks them (with the rule in a note)
// and turns the rest into AddBus/AddSend/AddInsert steps through AuxBuilder.
#include "sonora/mix_space_plan.h"

#include <algorithm>
#include <map>

#include "mix_planner_common.h"

namespace sonora {

using namespace model;
using planner_detail::AuxBuilder;
using planner_detail::is_audio;
using planner_detail::mix_of;
using planner_detail::num;
using planner_detail::round_half;

namespace {

struct Feed {
    const TrackEdit* track;
    Role role;
    SubRole sub;
};

// Every audible audio track with its role and sub-role (as gather_audible,
// over all roles: a "Harmony" track may classify as no role at all).
std::vector<Feed> gather_sources(const Snapshot& at, const MixAnalysis& analysis) {
    std::vector<Feed> v;
    for (const auto& t : at.edit->tracks) {
        if (!is_audio(*t)) continue;
        const TrackMix* m = mix_of(at, t->id);
        const TrackAnalysis* a = analysis.find(t->id);
        if (m == nullptr || a == nullptr || m->mute || !a->problem.empty() || a->silent())
            continue;
        v.push_back({t.get(), classify_track(*at.edit, *t).role, sub_role_of(t->name)});
    }
    return v;
}

SpaceSend send_of(const Feed& s, double level_db) {
    return {s.track->id, s.track->name, s.role, s.sub, round_half(level_db)};
}

SpaceReturn return_of(const std::string& bus, const SpaceStyle& st) {
    SpaceReturn r;
    r.bus_name = bus;
    r.style_id = st.id;
    r.kind = st.kind;
    r.decay_s = st.decay_s;
    r.predelay_ms = st.predelay_ms;
    r.width = st.width;
    r.low_cut_hz = st.low_cut_hz;
    r.bus_gain_db = 0.0;
    return r;
}

struct Builder {
    const std::vector<Feed>& sources;
    const SpaceStyleSource& styles;
    const std::string& chosen;   // empty: Auto
    SpaceProposal proposal;
    std::vector<PlanNote> notes;

    SpaceStyle style_for(const char* role_default, bool plate_only = false) const {
        SpaceStyle st;
        if (!chosen.empty() && styles.find(chosen, st) && (!plate_only || st.kind == SpaceKind::Plate))
            return st;
        styles.find(role_default, st);
        return st;
    }

    // One return with a send per source that `level` gives a level to
    // (level returns false for a source that stays out).
    template <class Level>
    void add(const std::string& bus, const SpaceStyle& st, const char* missing, Level level) {
        SpaceReturn r = return_of(bus, st);
        for (const Feed& s : sources) {
            double db = 0.0;
            if (level(s, st, db)) r.sends.push_back(send_of(s, db));
        }
        if (r.sends.empty()) {
            notes.push_back({bus, missing});
            return;
        }
        proposal.returns.push_back(std::move(r));
    }
};

bool is_guitar(const Feed& s) {
    return s.role == Role::Guitars || s.sub == SubRole::RhythmGuitar || s.sub == SubRole::LeadGuitar;
}

void build_returns(Builder& b) {
    b.add("Guitar Space", b.style_for("warm_plate"), "no guitar track found: no Guitar Space",
          [](const Feed& s, const SpaceStyle& st, double& db) {
              if (!is_guitar(s)) return false;
              // A solo wants a longer, wetter tail than the rhythm wall.
              db = st.wet_db + (s.sub == SubRole::LeadGuitar ? 3.0 : 0.0);
              return true;
          });
    b.add("Keys Space", b.style_for("wide_hall"), "no keys track found: no Keys Space",
          [](const Feed& s, const SpaceStyle& st, double& db) {
              db = st.wet_db;
              return s.role == Role::Keys && !is_guitar(s);
          });
    b.add("Drum Plate", b.style_for("warm_plate", true), "no snare track found: no Drum Plate",
          [](const Feed& s, const SpaceStyle& st, double& db) {
              db = st.wet_db;
              return s.sub == SubRole::Snare;
          });
    // Kick and room stay out: the kick keeps the low end dry, the room mic
    // is already the room (it goes to the parallel crush instead).
    b.add("Drum Big Space", b.style_for("wide_hall"),
          "no snare, tom or overhead track found: no Drum Big Space",
          [](const Feed& s, const SpaceStyle& st, double& db) {
              if (s.sub == SubRole::Snare || s.sub == SubRole::Tom) db = st.wet_db;
              else if (s.sub == SubRole::Overhead) db = st.wet_db - 6.0;
              else return false;
              return true;
          });
    b.add("Vocal Double", b.style_for("slap_and_echo"),
          "no backing, harmony or double vocal track: no Vocal Double",
          [](const Feed& s, const SpaceStyle& st, double& db) {
              db = st.wet_db + 2.0;   // backing sits wider and wetter than the lead
              return s.sub == SubRole::BackingVocal && !is_guitar(s);
          });
}

void note_kept_out(const std::vector<Feed>& sources, std::vector<PlanNote>& notes) {
    for (const Feed& s : sources) {
        if (s.role == Role::Bass)
            notes.push_back({"Track " + s.track->name, "bass: kept dry, no ambience return"});
        else if (s.sub == SubRole::Kick)
            notes.push_back({"Track " + s.track->name,
                             "kick: kept out of the plate and the big space"});
        else if (s.role == Role::Drums && s.sub == SubRole::None)
            notes.push_back({"Track " + s.track->name,
                             "no drum piece in its name: left out of the drum reverbs"});
    }
}

// Drops what breaks a limit: a whole return for a per-return rule, the
// source's send on its last return for a per-source sum. Bounded: every
// pass removes at least one send or return.
void enforce(SpaceProposal& p, const SpaceLimits& lim, const SpaceStyleSource& styles,
             std::vector<PlanNote>& notes) {
    for (;;) {
        const std::vector<SpaceViolation> v = validate_space(p, lim, &styles);
        if (v.empty()) return;
        const SpaceViolation& first = v.front();
        notes.push_back({first.bus_name.empty() ? first.track_name : first.bus_name,
                         std::string("refused (") + space_rule_name(first.rule) + "): " +
                             first.text});
        // A per-send rule (a wet send, a low-end source) drops only that
        // send, so one odd track does not take the return from the others.
        if (!first.bus_name.empty() && !first.track_name.empty()) {
            for (SpaceReturn& r : p.returns) {
                if (r.bus_name != first.bus_name) continue;
                const auto it = std::find_if(r.sends.begin(), r.sends.end(),
                                             [&](const SpaceSend& x) {
                                                 return x.track_name == first.track_name;
                                             });
                if (it != r.sends.end()) r.sends.erase(it);
            }
            p.returns.erase(std::remove_if(p.returns.begin(), p.returns.end(),
                                           [](const SpaceReturn& r) { return r.sends.empty(); }),
                            p.returns.end());
            continue;
        }
        if (!first.bus_name.empty()) {
            p.returns.erase(std::remove_if(p.returns.begin(), p.returns.end(),
                                           [&](const SpaceReturn& r) {
                                               return r.bus_name == first.bus_name;
                                           }),
                            p.returns.end());
            continue;
        }
        for (auto r = p.returns.rbegin(); r != p.returns.rend(); ++r) {
            auto& s = r->sends;
            const auto it = std::find_if(s.begin(), s.end(), [&](const SpaceSend& x) {
                return x.track_name == first.track_name;
            });
            if (it == s.end()) continue;
            s.erase(it);
            if (s.empty()) p.returns.erase(std::next(r).base());
            break;
        }
    }
}

const TrackEdit* track_by_id(const Snapshot& at, Id id) {
    for (const auto& t : at.edit->tracks)
        if (t->id == id) return t.get();
    return nullptr;
}

void emit(const Snapshot& at, const SpaceProposal& p, const SpaceStyleSource& styles,
          AuxBuilder& aux) {
    for (const SpaceReturn& r : p.returns) {
        SpaceStyle st;
        styles.find(r.style_id, st);
        std::vector<const TrackEdit*> tracks;
        std::vector<float> levels;
        for (const SpaceSend& s : r.sends) {
            if (const TrackEdit* t = track_by_id(at, s.track)) {
                tracks.push_back(t);
                levels.push_back(static_cast<float>(s.level_db));
            }
        }
        std::string why = st.name + ": decay " + num(r.decay_s, "%.2f") + " s, pre-delay " +
                          num(r.predelay_ms) + " ms, low cut " + num(r.low_cut_hz, "%.0f") +
                          " Hz, " + std::to_string(tracks.size()) + " source" +
                          (tracks.size() == 1 ? "" : "s");
        if (st.gated) why += "; a gate after the reverb is not planned yet (one insert per aux)";
        aux.add_levels(r.bus_name, tracks, levels, why, space_reverb_setting(st, r));
    }
}

}  // namespace

bool AmbiencePlanner::propose(const Snapshot& at, Plan& out, std::string& error) {
    suggestions_.clear();
    proposal_ = SpaceProposal{};
    const LibrarySpaceStyles library;
    const SpaceStyleSource& styles = styles_ != nullptr            ? *styles_
                                     : options_.styles != nullptr ? *options_.styles
                                                                  : library;
    if (!space_style_known(options_.style_id, styles)) {
        error = "space style \"" + options_.style_id + "\" is not in the library";
        return false;
    }
    Plan plan;
    plan.label = "Ambience";
    plan.base_revision = at.revision;
    const std::vector<Feed> sources = gather_sources(at, analysis_);
    Builder b{sources, styles, options_.style_id, {}, {}};
    build_returns(b);
    note_kept_out(sources, b.notes);
    enforce(b.proposal, options_.limits, styles, b.notes);

    Id next = at.next_id;
    AuxBuilder aux{at, plan, next, suggestions_, catalog_};
    emit(at, b.proposal, styles, aux);
    for (PlanNote& n : b.notes) plan.notes.push_back(std::move(n));
    if (plan.steps.empty()) {
        error = "no guitar, keys, drum piece or backing vocal to give space to";
        return false;
    }
    proposal_ = std::move(b.proposal);
    out = std::move(plan);
    return true;
}

}  // namespace sonora
