// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/preset_step.h"

#include <algorithm>
#include <utility>

namespace sonora::model {

namespace {

const ParamValue* find_value(const std::vector<ParamValue>& params, const std::string& key) {
    const auto it = std::find_if(params.begin(), params.end(),
                                 [&](const ParamValue& p) { return p.key == key; });
    return it == params.end() ? nullptr : &*it;
}

// A flush may have added keys to the document's list or put it in another
// order; only what the preset set has to stand.
bool holds_all(const std::vector<ParamValue>& now, const std::vector<ParamValue>& expected) {
    return std::all_of(expected.begin(), expected.end(), [&](const ParamValue& e) {
        const ParamValue* p = find_value(now, e.key);
        return p != nullptr && p->value == e.value;
    });
}

}  // namespace

Compound preset_step(Id insert, const std::string& name, std::vector<ParamValue> before,
                     std::vector<ParamValue> after) {
    Compound c;
    c.label = kPresetStepPrefix + name;
    c.ops.push_back(Member(SetInsertParams{insert, std::move(before)}));
    c.ops.push_back(Member(SetInsertParams{insert, std::move(after)}));
    return c;
}

bool is_preset_step(const Compound& c) {
    if (c.ops.size() != 2 || c.label.rfind(kPresetStepPrefix, 0) != 0) return false;
    const auto* before = get_if<SetInsertParams>(&c.ops[0]);
    const auto* after = get_if<SetInsertParams>(&c.ops[1]);
    return before != nullptr && after != nullptr && before->insert == after->insert;
}

void PresetSteps::applied(const Operation& op, std::uint64_t revision) {
    const auto* c = get_if<Compound>(&op);
    if (c == nullptr || !is_preset_step(*c)) return;
    steps_[revision] =
        Values{*get_if<SetInsertParams>(&c->ops[0]), *get_if<SetInsertParams>(&c->ops[1])};
    while (steps_.size() > kMaxSteps) steps_.erase(steps_.begin());
}

std::optional<Operation> PresetSteps::values(const History& h, bool undo) const {
    if (undo ? !h.can_undo() : !h.can_redo()) return std::nullopt;
    const std::size_t step = undo ? h.undo_depth() : h.undo_depth() + 1;
    const auto it = steps_.find(h.step_revision(step));
    if (it == steps_.end()) return std::nullopt;
    const SetInsertParams& from = undo ? it->second.after : it->second.before;
    const SetInsertParams& to = undo ? it->second.before : it->second.after;
    const InsertMix* now = h.current().mix.find_insert(from.insert);
    if (now == nullptr || !holds_all(now->params, from.params)) return std::nullopt;
    SetInsertParams op{from.insert, now->params};
    for (const ParamValue& v : to.params) {
        const auto p = std::find_if(op.params.begin(), op.params.end(),
                                    [&](const ParamValue& each) { return each.key == v.key; });
        if (p != op.params.end()) p->value = v.value;
        else op.params.push_back(v);
    }
    return Operation(std::move(op));
}

}  // namespace sonora::model
