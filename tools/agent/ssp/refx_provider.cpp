// SPDX-License-Identifier: GPL-3.0-or-later
#include "refx_provider.h"

#include <algorithm>
#include <cctype>

#include "refusal.h"
#include "refx_style.h"
#include "sonora/api/mix_assist.h"

namespace sonora::agent::ssp {
namespace {

using json::Value;

constexpr std::size_t kKnownReports = 8;
constexpr std::size_t kIdDigits = 12;

ToolResult refuse(const char* word, const std::string& why) {
    ToolResult r;
    r.is_error = true;
    r.word = word;
    r.message = std::string(word) + ": " + why;
    return r;
}

bool ends_with(const std::string& s, const char* tail) {
    const std::string t(tail);
    return s.size() >= t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0;
}

bool forbidden(const std::string& raw) {
    std::string k = raw;
    std::transform(k.begin(), k.end(), k.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const char* w : {"path", "paths", "audio", "file", "filename", "uri", "url", "dir",
                          "directory", "pcm", "wav"})
        if (k == w) return true;
    return ends_with(k, "_path") || ends_with(k, "_audio") || ends_with(k, "_file");
}

std::string forbidden_in(const Value& v) {
    if (v.is_object()) {
        for (const auto& [key, sub] : v.members()) {
            if (forbidden(key)) return key;
            const std::string deeper = forbidden_in(sub);
            if (!deeper.empty()) return deeper;
        }
    } else if (v.is_array()) {
        for (const Value& item : v.items()) {
            const std::string deeper = forbidden_in(item);
            if (!deeper.empty()) return deeper;
        }
    }
    return {};
}

bool lower_hex(const std::string& s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

}  // namespace

std::string refx_forbidden_key(const Value& report) { return forbidden_in(report); }

std::string refx_report_id(const Value& report) {
    const Value* ref = report.is_object() ? report.find("reference") : nullptr;
    const Value* sha = ref && ref->is_object() ? ref->find("sha256") : nullptr;
    if (!sha || !sha->is_string()) return {};
    const std::string& s = sha->text();
    if (s.size() != 64 || !lower_hex(s)) return {};
    return "r" + s.substr(0, kIdDigits);
}

ToolResult SessionSpaceProposer::register_style(const api::RefStyleRegistration& style,
                                                const std::string& reason) {
    return session_.command(api::kCommandRegisterRefStyle, api::kCommandRegisterRefStyle,
                            api::encode_ref_style(style), reason);
}

ToolResult SessionSpaceProposer::propose(const std::string& style_id, const std::string& reason) {
    // The tool name is the command id itself: the engine maps any other pair
    // only through kAgentCommandTools (agent_command_mapped), and plan.propose
    // is not in it.
    return session_.command(api::kCommandProposeMixPlan, api::kCommandProposeMixPlan,
                            api::encode_mix_plan_request(api::MixPlanScope::Space, style_id),
                            reason);
}

std::vector<ToolSpec> RefxProvider::tools() const {
    std::vector<ToolSpec> out;
    for (const char* name : {"analyze.reference_fx", "plan.propose"})
        if (const ToolSpec* s = catalog_.find(name)) out.push_back(*s);
    return out;
}

ToolResult RefxProvider::call(const std::string& tool, const Value& args, const CallContext& ctx) {
    if (tool == "analyze.reference_fx") return analyze(args, ctx);
    if (tool == "plan.propose") return propose(args);
    return refuse(kWordInvalidArguments, tool + " is not a reference tool");
}

ToolResult RefxProvider::analyze(const Value& args, const CallContext& ctx) {
    RefxRequest req;
    if (const Value* v = args.find("reference"); v && v->is_string()) req.reference = v->text();
    if (const Value* v = args.find("roles"); v && v->is_array())
        for (const Value& r : v->items())
            if (r.is_string()) req.roles.push_back(r.text());
    if (const Value* v = args.find("budget_s"); v && v->is_number()) v->to_double(req.budget_s);

    Value report;
    std::string why;
    if (!analyzer_.analyze(req, ctx, report, why))
        return refuse(kWordRefxUnavailable, why);
    // The privacy rule is checked on what leaves, whatever the analyser is.
    const Value* format = report.is_object() ? report.find("format") : nullptr;
    if (!format || !format->is_string() || format->text() != "sonora.refx/1")
        return refuse(kWordRefxUnavailable, "the analyser returned something that is not sonora.refx/1");
    if (const std::string key = refx_forbidden_key(report); !key.empty())
        return refuse(kWordRefxUnavailable, "the report has a field \"" + key +
                                                "\"; audio and paths never leave the analyser");
    const std::string id = refx_report_id(report);
    if (id.empty()) return refuse(kWordRefxUnavailable, "the report has no reference sha256");
    ToolResult r;
    r.data = Value::object();
    r.data.set("report_id", Value::string(id));
    r.data.set("report", report);
    // The report stands on its own; plan.propose(from_refx) needs the
    // engine to hold the style, so only a registered id is remembered.
    api::RefStyleRegistration style;
    std::string refused;
    if (refx_style_from_report(report, id, style, refused)) {
        const ToolResult reg = proposer_.register_style(style, "reference analysis " + id);
        if (!reg.is_error) {
            remember(id);
            r.data.set("style_id", Value::string(std::string(api::kRefxStylePrefix) + id));
            return r;
        }
        refused = reg.message.empty() ? std::string("the engine refused the style") : reg.message;
    }
    r.data.set("style_refused", Value::string(refused));
    return r;
}

void RefxProvider::remember(const std::string& id) {
    known_.erase(std::remove(known_.begin(), known_.end(), id), known_.end());
    known_.push_back(id);
    while (known_.size() > kKnownReports) known_.pop_front();
}

ToolResult RefxProvider::propose(const Value& args) {
    const Value* from = args.find("from_refx");
    if (!from || !from->is_string())
        return refuse(kWordUnsupported,
                      "plan.propose here only plans from a reference: pass from_refx");
    const Value* family = args.find("family");
    if (!family || !family->is_string() || family->text() != "space")
        return refuse(kWordInvalidArguments, "from_refx needs family \"space\"");
    const std::string id = from->text();
    if (!api::is_refx_style_id(std::string(api::kRefxStylePrefix) + id))
        return refuse(kWordInvalidArguments, "from_refx is not a report id");
    if (std::find(known_.begin(), known_.end(), id) == known_.end())
        return refuse(kWordUnknownReport, "no analyze.reference_fx report " + id +
                                              " whose style the engine holds; run the analysis first");
    const Value* intent = args.find("intent");
    return proposer_.propose(std::string(api::kRefxStylePrefix) + id,
                             intent && intent->is_string() ? intent->text() : std::string());
}

}  // namespace sonora::agent::ssp
