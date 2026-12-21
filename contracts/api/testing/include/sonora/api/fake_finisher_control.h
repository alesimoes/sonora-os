// SPDX-License-Identifier: GPL-3.0-or-later
//
// The fake of api/finisher_control.h (ADR-0356 section 15), so the editor
// (S5b), the agent tools and the acceptance tool (G4) test against the
// contract before the engine handler exists. Learn sets fixed learn_*
// values; what matters here is the contract's shape: a Classic instance is
// refused by name and reports no paths, `all` skips Classic, one Learn is
// one atomic write whatever it touched, and revert=1 writes its before
// values back in one more (SetInsertParams is outside the undo history).
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "sonora/api/finisher_control.h"

namespace sonora::api::testing {

class FakeFinisherControl final : public FinisherControl {
public:
    struct Insert {
        FinisherStatus status;
        std::map<std::string, float> params;
    };

    void add(const std::string& id, Insert insert) { inserts_[id] = std::move(insert); }
    const Insert* find(const std::string& id) const {
        const auto it = inserts_.find(id);
        return it == inserts_.end() ? nullptr : &it->second;
    }

    bool status(const std::string& insert, FinisherStatus& out, std::string& why) override {
        const Insert* i = find(insert);
        if (i == nullptr) {
            why = "no Finisher insert " + insert;
            return false;
        }
        out = i->status;
        if (out.engine == FinisherEngine::Classic) out.paths.clear();
        return true;
    }

    bool learn(const FinisherLearnArgs& args, FinisherLearnResult& out, std::string& why) override {
        out = FinisherLearnResult{};
        std::vector<std::string> targets;
        if (args.insert == kFinisherAllInserts) {
            for (const auto& kv : inserts_) {
                if (kv.second.status.engine == FinisherEngine::Modern) {
                    targets.push_back(kv.first);
                } else {
                    ++out.skipped_classic;
                }
            }
        } else {
            const Insert* i = find(args.insert);
            if (i == nullptr) {
                why = "no Finisher insert " + args.insert;
                return false;
            }
            if (i->status.engine == FinisherEngine::Classic) {
                why = "Learn needs the Modern engine; " + args.insert + " is Classic";
                return false;
            }
            targets.push_back(args.insert);
        }
        if (args.revert) return revert(targets, out, why);
        if (targets.empty()) {
            why = "no Modern Finisher to learn";
            return false;
        }
        // Computed in full before anything is written: one atomic write.
        for (const std::string& id : targets) {
            const Insert& i = inserts_[id];
            for (const auto& p : learned(args)) {
                const auto old = i.params.find(p.first);
                out.changes.push_back({id, p.first, old == i.params.end() ? 0.0f : old->second, p.second});
            }
        }
        apply(out.changes, FinisherLearnState::Applied);
        for (const std::string& id : targets) last_[id].clear();
        for (const FinisherParamChange& c : out.changes) last_[c.insert].push_back(c);
        ++writes_;
        return true;
    }

    // How many atomic parameter writes Learn and revert made.
    std::size_t writes() const { return writes_; }

private:
    static std::vector<std::pair<std::string, float>> learned(const FinisherLearnArgs& a) {
        return {{"learn_gain_db", -3.0f}, {"learn_tilt_db", a.has_range ? 1.0f : 0.5f}};
    }

    void apply(const std::vector<FinisherParamChange>& changes, FinisherLearnState state) {
        for (const FinisherParamChange& c : changes) {
            Insert& i = inserts_[c.insert];
            i.params[c.param] = c.after;
            i.status.learn = state;
        }
    }

    bool revert(const std::vector<std::string>& targets, FinisherLearnResult& out, std::string& why) {
        for (const std::string& id : targets) {
            for (const FinisherParamChange& c : last_[id]) out.changes.push_back({id, c.param, c.after, c.before});
            last_.erase(id);
        }
        if (out.changes.empty()) {
            why = "no Learn to revert";
            return false;
        }
        apply(out.changes, FinisherLearnState::Idle);
        ++writes_;
        return true;
    }

    std::map<std::string, Insert> inserts_;
    std::map<std::string, std::vector<FinisherParamChange>> last_;   // per insert, the last Learn
    std::size_t writes_ = 0;
};

}  // namespace sonora::api::testing
