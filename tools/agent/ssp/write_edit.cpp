// SPDX-License-Identifier: GPL-3.0-or-later
#include "write_edit.h"

#include <algorithm>
#include <utility>

#include <sonora/model/op_codec.h>

#include "refusal.h"

namespace sonora::agent::ssp {
namespace {

ToolResult refused(const char* word, const std::string& message) {
    ToolResult r;
    r.is_error = true;
    r.word = word;
    r.message = message;
    return r;
}

std::string text_arg(const json::Value& args, const char* key) {
    const json::Value* v = args.find(key);
    return v && v->is_string() ? v->text() : std::string();
}

}  // namespace

model::Id rebase_hint(const std::string& refusal) {
    const std::string kMark = "new ids start at ";
    const std::size_t at = refusal.find(kMark);
    if (at == std::string::npos) return 0;
    model::Id n = 0;
    for (std::size_t i = at + kMark.size(); i < refusal.size(); ++i) {
        const char c = refusal[i];
        if (c < '0' || c > '9' || n > (std::uint64_t{1} << 52)) break;
        n = n * 10 + static_cast<model::Id>(c - '0');
    }
    return n;
}

std::vector<ToolSpec> EditWriteProvider::tools() const {
    std::vector<ToolSpec> out;
    for (const std::string& name : edit_tool_names())
        if (const ToolSpec* s = catalog_.find(name)) out.push_back(*s);
    return out;
}

ToolResult EditWriteProvider::stage(const std::string& tool, const json::Value& args,
                                    EditBuilder build, model::Id first_id) {
    std::vector<model::Operation> ops;
    std::string why;
    if (!build(args, first_id, ops, why))
        return refused(kWordInvalidArguments, tool + ": " + why);
    std::vector<std::string> members;
    for (const model::Operation& op : ops) {
        std::string bytes;
        if (!model::encode_operation(op, bytes, why))
            return refused(kWordInvalidArguments, tool + ": " + why);
        members.push_back(std::move(bytes));
    }
    return session_.apply(tool, text_arg(args, "reason"), std::move(members));
}

ToolResult EditWriteProvider::call(const std::string& tool, const json::Value& args,
                                   const CallContext&) {
    const EditBuilder build = find_edit_builder(tool);
    if (!build)
        return refused(api::kAgentPolicy, std::string(api::kAgentPolicy) + ": " + tool +
                                              " is not served here");
    model::Id first = 0;
    ToolResult refusal;
    if (!ids_.next_id(first, refusal)) return refusal;
    ToolResult r = stage(tool, args, build, first);
    // The operator's edits (or an undone step) can leave the engine's counter
    // above what the copy's file says; the refusal names it.
    const model::Id hint = r.is_error ? rebase_hint(r.message) : 0;
    if (hint > first) r = stage(tool, args, build, hint);
    return r;
}

}  // namespace sonora::agent::ssp
