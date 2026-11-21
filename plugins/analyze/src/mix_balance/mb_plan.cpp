// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <array>
#include <utility>
#include <string>
#include <vector>

#include "sonora/analyze/mix_balance_plan.h"

namespace sonora::analyze {
namespace {

using namespace model;

struct StepKind {
    const char* uri;
    const char* name;
};

StepKind kind_of(const std::string& plugin_id) {
    return plugin_id == "multiband" ? StepKind{MixBalancePlanner::kMultibandUri, "Sonora Multiband"}
                                    : StepKind{MixBalancePlanner::kEqUri, "Sonora EQ"};
}

// The diff lines of one strip: "Track 3: ..." or "Bus: ...".
std::string reason_for(const MixBalanceProposal& p, const std::string& prefix) {
    std::string r;
    for (const std::string& d : p.diff)
        if (d.compare(0, prefix.size(), prefix) == 0) r += (r.empty() ? "" : "\n") + d;
    return r.empty() ? "Mix Balance proposal." : r;
}

// Free insert slots of a strip as the plan fills them.
class Slots {
public:
    explicit Slots(const std::vector<Insert>& existing) {
        for (const Insert& i : existing)
            if (i.slot < kInsertSlots) {
                used_[i.slot] = true;
                last_ = std::max<int>(last_, i.slot);
            }
    }
    // After the strip's last insert.
    bool take_after(std::uint8_t& slot) {
        for (int s = last_ + 1; s < int(kInsertSlots); ++s)
            if (!used_[std::size_t(s)]) return take(s, slot);
        return false;
    }
    // Below `limit`, in the lowest free slots.
    bool take_below(int limit, std::uint8_t& slot) {
        for (int s = 0; s < limit && s < int(kInsertSlots); ++s)
            if (!used_[std::size_t(s)]) return take(s, slot);
        return false;
    }

private:
    bool take(int s, std::uint8_t& slot) {
        used_[std::size_t(s)] = true;
        slot = static_cast<std::uint8_t>(s);
        return true;
    }
    std::array<bool, kInsertSlots> used_{};
    int last_ = -1;
};

AddInsert make_insert(const ProposalStep& s, Id strip, Id& next, std::uint8_t slot) {
    const StepKind k = kind_of(s.plugin_id);
    AddInsert op;
    op.track = strip;
    op.insert = next++;
    op.slot = slot;
    op.plugin = PluginRef{PluginFormat::Lv2, k.uri, k.name, "1"};
    for (const ProposalParam& p : s.params) op.params.push_back({p.id, static_cast<float>(p.value)});
    return op;
}

// The lowest slot of a mastering console on the Master, or -1.
int console_slot(const std::vector<Insert>& master) {
    int at = -1;
    for (const Insert& i : master)
        if (i.plugin.id == MixBalancePlanner::kMasteringUri && (at < 0 || i.slot < at)) at = i.slot;
    return at;
}

}  // namespace

bool MixBalancePlanner::propose(const Snapshot& at, Plan& out, std::string& error) {
    Plan plan;
    plan.label = "Mix Balance";
    plan.base_revision = at.revision;
    Id next = at.next_id;

    if (config_.tracks) {
        for (const TrackChain& tc : proposal_.tracks) {
            const TrackEdit* track = nullptr;
            for (const auto& t : at.edit->tracks)
                if (std::to_string(t->id) == tc.track_id) track = t.get();
            if (!track) {
                error = "track '" + tc.track_id + "' of the proposal is not in the session: analyse again";
                return false;
            }
            Slots slots(track->inserts);
            for (const ProposalStep& s : tc.chain.steps) {
                std::uint8_t slot = 0;
                if (!slots.take_after(slot)) {
                    plan.notes.push_back({track->name, "no free insert slot: " + std::string(kind_of(s.plugin_id).name) + " not added"});
                    continue;
                }
                plan.steps.push_back({make_insert(s, track->id, next, slot),
                                      std::string("Add ") + kind_of(s.plugin_id).name + " to " + track->name,
                                      reason_for(proposal_, "Track " + tc.track_id + ": "), {}});
            }
        }
    }
    if (config_.bus && !proposal_.bus.steps.empty()) {
        const std::vector<Insert>& master = at.edit->master_inserts;
        Slots slots(master);
        const int limit = console_slot(master);
        for (const ProposalStep& s : proposal_.bus.steps) {
            std::uint8_t slot = 0;
            const bool ok = limit >= 0 ? slots.take_below(limit, slot) : slots.take_after(slot);
            if (!ok) {
                plan.notes.push_back({"Mix bus", std::string(kind_of(s.plugin_id).name) +
                                                     " not added: no free insert slot before the mastering console"});
                continue;
            }
            plan.steps.push_back({make_insert(s, kMasterOutput, next, slot),
                                  std::string("Add ") + kind_of(s.plugin_id).name + " to the mix bus",
                                  reason_for(proposal_, "Bus: "), {}});
        }
    }
    if (plan.steps.empty()) {
        error = plan.notes.empty() ? "Mix Balance has nothing to apply: the mix is within tolerance"
                                   : "Mix Balance could not place its inserts: " + plan.notes.front().text;
        return false;
    }
    const std::string problem = plan_problem(plan);
    if (!problem.empty()) {
        error = problem;
        return false;
    }
    out = std::move(plan);
    return true;
}

}  // namespace sonora::analyze
