// SPDX-License-Identifier: GPL-3.0-or-later
//
// analyze.reference_fx and plan.propose(from_refx) (ai.reference_fx_analysis
// plan 3.2, ADR-0339/0346). The analysis runs in sonora-analyze, behind the
// RefxAnalyzer seam; the apply is the engine's existing mix.plan.propose with
// the style "refx:<report_id>", behind the SpaceProposer seam. Nothing here
// touches audio. Privacy (ADR-0339): the report that leaves this provider,
// and so reaches the model, is numbers only; a report with a key that could
// carry audio or a path is refused, not forwarded.
//
// The provider owns plan.propose for family "space" with from_refx only; the
// other families need the general planner provider, which will take the tool
// over and call plan_from_refx().
#pragma once

#include <deque>
#include <string>
#include <utility>
#include <vector>

#include "../bridge/agent_session.h"
#include "schema_catalog.h"
#include "sonora/api/refx_style.h"
#include "tool_provider.h"

namespace sonora::agent::ssp {

inline constexpr const char* kWordRefxUnavailable = "analysis-unavailable";
inline constexpr const char* kWordUnknownReport = "unknown-report";
inline constexpr const char* kWordUnsupported = "unsupported";

struct RefxRequest {
    std::string reference;           // library id or the owner's file; never echoed
    std::vector<std::string> roles;  // empty = all
    double budget_s = 0;             // 0 = the analyser's default
};

// Runs sonora-analyze's reference-fx command. False, with `why`, when it
// cannot (not installed, cancelled, the reference unreadable).
class RefxAnalyzer {
public:
    virtual ~RefxAnalyzer() = default;
    virtual bool analyze(const RefxRequest& request, const CallContext& ctx,
                         json::Value& report, std::string& why) = 0;
};

// The engine's half: registers a reference style's numbers
// (mix.refx.register, ADR-0349) and plans the ambience returns in the style
// "refx:<tag>" (mix.plan.propose).
class SpaceProposer {
public:
    virtual ~SpaceProposer() = default;
    virtual ToolResult register_style(const api::RefStyleRegistration& style,
                                      const std::string& reason) = 0;
    virtual ToolResult propose(const std::string& style_id, const std::string& reason) = 0;
};

// Both through agent.command, the tool being the command id itself.
class SessionSpaceProposer final : public SpaceProposer {
public:
    explicit SessionSpaceProposer(bridge::AgentSession& session) : session_(session) {}
    ToolResult register_style(const api::RefStyleRegistration& style,
                              const std::string& reason) override;
    ToolResult propose(const std::string& style_id, const std::string& reason) override;

private:
    bridge::AgentSession& session_;
};

// The analyser is not wired in this build: every call refuses with
// kWordRefxUnavailable.
class UnavailableRefxAnalyzer final : public RefxAnalyzer {
public:
    bool analyze(const RefxRequest&, const CallContext&, json::Value&, std::string& why) override {
        why = "sonora-analyze reference-fx is not connected to this server yet";
        return false;
    }
};

// The id a report goes by: "r" + the first 12 hex digits of the reference's
// sha256, so it is the tag of the engine's style (api::is_refx_style_id) and
// cannot spell a path. Empty when the report has no usable sha256.
std::string refx_report_id(const json::Value& report);

// First key, at any depth, that could carry audio or a path ("path",
// "audio", "file", "uri", "url", "dir", "pcm", or one ending in _path,
// _audio, _file); empty when there is none. Exposed for the tests.
std::string refx_forbidden_key(const json::Value& report);

class RefxProvider final : public ToolProvider {
public:
    RefxProvider(const SchemaCatalog& catalog, RefxAnalyzer& analyzer, SpaceProposer& proposer)
        : catalog_(catalog), analyzer_(analyzer), proposer_(proposer) {}

    std::vector<ToolSpec> tools() const override;
    std::vector<ResourceSpec> resources() const override { return {}; }
    ToolResult call(const std::string& tool, const json::Value& args,
                    const CallContext& ctx) override;
    bool read(const std::string&, json::Value&, std::string& error) override {
        error = "unknown resource";
        return false;
    }

private:
    ToolResult analyze(const json::Value& args, const CallContext& ctx);
    ToolResult propose(const json::Value& args);
    void remember(const std::string& id);

    const SchemaCatalog& catalog_;
    RefxAnalyzer& analyzer_;
    SpaceProposer& proposer_;
    // Ids of reports whose style the engine took: the report itself goes to
    // the model and is not kept; the engine holds the numbers. Bounded,
    // oldest first.
    std::deque<std::string> known_;
};

}  // namespace sonora::agent::ssp
