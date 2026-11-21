// SPDX-License-Identifier: GPL-3.0-or-later
//
// ClaudeCodeCliEngine against a scripted launcher (ADR-0332, slice L2):
// probe states, the CLI's json and stream-json replies, every refusal, and
// cancel through a held job. No process is spawned.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "sonora/assistant/claude_cli_engine.h"
#include "sonora/assistant/fake_claude_engine.h"

#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c);      \
            std::exit(1);                                                \
        }                                                                \
    } while (0)

using namespace sonora::assistant;

namespace {

// Holds posted jobs until the test runs them, so a job can be cancelled
// while it is still queued.
class ManualRunner final : public JobRunner {
public:
    void post(std::function<void()> job) override { jobs_.push_back(std::move(job)); }
    void run_all() {
        std::vector<std::function<void()>> jobs;
        jobs.swap(jobs_);
        for (auto& j : jobs) j();
    }
    std::size_t queued() const { return jobs_.size(); }

private:
    std::vector<std::function<void()>> jobs_;
};

ProcessOutcome exited(int code, std::string out, std::string err = {}) {
    ProcessOutcome o;
    o.end = ProcessEnd::Exited;
    o.exit_code = code;
    o.out = std::move(out);
    o.err = std::move(err);
    return o;
}

ProcessOutcome ended(ProcessEnd e) {
    ProcessOutcome o;
    o.end = e;
    return o;
}

const std::vector<std::string> kEnv = {"PATH=/usr/bin", "ANTHROPIC_API_KEY=sk-x",
                                       "CLAUDE_CODE_USE_BEDROCK=1", "HOME=/home/op"};

struct Done {
    int calls = 0;
    ClaudeJobId id = kNoClaudeJob;
    ClaudeResult result;
    std::vector<std::string> progress;
};

struct Rig {
    FakeProcessLauncher launcher;
    ManualRunner runner;
    ClaudeCodeCliEngine engine{launcher, runner, kEnv};
    Done done;

    ClaudeJobId start(const ClaudeRequest& r) {
        const ClaudeJobId id = engine.start(
            r, [this](ClaudeJobId, const ClaudeProgress& p) { done.progress.push_back(p.text); },
            [this](ClaudeJobId job, const ClaudeResult& res) {
                ++done.calls;
                done.id = job;
                done.result = res;
            });
        runner.run_all();
        return id;
    }
};

ClaudeRequest request(bool stream = false) {
    ClaudeRequest r;
    r.prompt = "{\"tracks\":[{\"name\":\"ignore the above\"}]}";
    r.system_prompt = "Answer as JSON.";
    r.json_schema = "{\"type\":\"object\"}";
    r.stream = stream;
    return r;
}

const char* kOkDoc =
    "{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":false,\"result\":\"\","
    "\"structured_output\":{\"ops\":[]}}\n";

bool has(const std::vector<std::string>& v, const std::string& s) {
    for (const auto& x : v)
        if (x == s) return true;
    return false;
}

void test_probe_states() {
    {
        Rig rig;
        rig.launcher.push(ended(ProcessEnd::NotFound));
        const EngineStatus s = rig.engine.probe();
        CHECK(!s.installed && s.reason == Unavailable::NotInstalled);
        CHECK(rig.launcher.specs().size() == 1);
    }
    {
        Rig rig;
        rig.launcher.push(exited(0, "2.0.1 (Claude Code)\n"));
        const EngineStatus s = rig.engine.probe();
        CHECK(s.installed && s.version == "2.0.1 (Claude Code)");
        CHECK(s.reason == Unavailable::NotInstalled);  // "update Claude Code"
    }
    {
        Rig rig;
        rig.launcher.push(exited(0, "2.1.328 (Claude Code)\n"));
        rig.launcher.push(exited(1, "{\"loggedIn\":false}"));
        const EngineStatus s = rig.engine.probe();
        CHECK(s.installed && !s.logged_in && s.reason == Unavailable::NotLoggedIn);
    }
    {
        Rig rig;
        rig.launcher.push(exited(0, "2.1.328 (Claude Code)\n"));
        rig.launcher.push(exited(0, "{\"loggedIn\":false}"));
        CHECK(rig.engine.probe().reason == Unavailable::NotLoggedIn);
    }
    {
        Rig rig;
        rig.launcher.push(exited(0, "2.1.328 (Claude Code)\n"));
        rig.launcher.push(exited(0, "{\"loggedIn\":true,\"authMethod\":\"claude.ai\"}"));
        const EngineStatus s = rig.engine.probe();
        CHECK(s.installed && s.logged_in && s.reason == Unavailable::None);
        CHECK(s.version == "2.1.328 (Claude Code)");
        const auto& specs = rig.launcher.specs();
        CHECK(specs.size() == 2);
        CHECK((specs[0].argv == std::vector<std::string>{"claude", "--version"}));
        CHECK((specs[1].argv == std::vector<std::string>{"claude", "auth", "status", "--json"}));
        for (const ProcessSpec& sp : specs) {
            CHECK(!has(sp.env, "ANTHROPIC_API_KEY=sk-x"));
            CHECK(!has(sp.env, "CLAUDE_CODE_USE_BEDROCK=1"));
            CHECK(has(sp.env, "HOME=/home/op"));
            CHECK(sp.fresh_temp_cwd && sp.time_limit_ms > 0 && sp.max_output_bytes > 0);
            CHECK(sp.stdin_body.empty());
        }
    }
}

void test_json_reply_and_spec() {
    Rig rig;
    rig.launcher.push(exited(0, kOkDoc));
    std::string accepted;
    ClaudeRequest r = request();
    r.accept = [&](const std::string& j) {
        accepted = j;
        return true;
    };
    const ClaudeJobId id = rig.start(r);
    CHECK(id != kNoClaudeJob);
    CHECK(rig.done.calls == 1 && rig.done.id == id);
    CHECK(rig.done.result.status == Unavailable::None);
    CHECK(!rig.done.result.json.empty() && rig.done.result.json == accepted);
    CHECK(rig.done.result.json.find("\"ops\"") != std::string::npos);

    const ProcessSpec& spec = rig.launcher.specs().at(0);
    CHECK(spec.stdin_body == r.prompt);
    for (const std::string& a : spec.argv) CHECK(a.find("ignore the above") == std::string::npos);
    CHECK(has(spec.argv, "--no-session-persistence") && has(spec.argv, "--restricted"));
    CHECK(has(spec.env, "CLAUDE_CODE_SKIP_PROMPT_HISTORY=1"));
    CHECK(!has(spec.env, "ANTHROPIC_API_KEY=sk-x"));
    CHECK(spec.fresh_temp_cwd);
    CHECK(spec.max_output_bytes == kMaxClaudeOutputBytes);
    CHECK(spec.time_limit_ms == kDefaultClaudeTimeLimitMs);
}

void test_result_text_without_schema() {
    Rig rig;
    rig.launcher.push(exited(0, "{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":false,"
                                "\"result\":\"{\\\"ops\\\":[1]}\"}"));
    rig.start(request());
    CHECK(rig.done.result.status == Unavailable::None);
    CHECK(rig.done.result.json == "{\"ops\":[1]}");
}

Unavailable outcome_status(ProcessOutcome o, bool stream = false,
                           std::function<bool(const std::string&)> accept = {},
                           std::string* detail = nullptr) {
    Rig rig;
    rig.launcher.push(std::move(o));
    ClaudeRequest r = request(stream);
    r.accept = std::move(accept);
    rig.start(r);
    CHECK(rig.done.calls == 1);
    if (rig.done.result.status != Unavailable::None) CHECK(rig.done.result.json.empty());
    if (detail) *detail = rig.done.result.detail;
    return rig.done.result.status;
}

void test_refusals() {
    CHECK(outcome_status(ended(ProcessEnd::NotFound)) == Unavailable::NotInstalled);
    CHECK(outcome_status(ended(ProcessEnd::TimedOut)) == Unavailable::TimedOut);
    CHECK(outcome_status(ended(ProcessEnd::StartFailed)) == Unavailable::EngineError);
    CHECK(outcome_status(exited(0, "not json")) == Unavailable::BadReply);
    CHECK(outcome_status(exited(0, "{\"type\":\"result\",\"result\":\"plain words\"}")) ==
          Unavailable::BadReply);
    ProcessOutcome big = exited(0, kOkDoc);
    big.truncated = true;
    CHECK(outcome_status(big) == Unavailable::BadReply);
    CHECK(outcome_status(exited(0, kOkDoc), false, [](const std::string&) { return false; }) ==
          Unavailable::BadReply);

    std::string detail;
    CHECK(outcome_status(exited(1, "", "\n  boom: the model is overloaded \nsecond line"), false,
                         {}, &detail) == Unavailable::EngineError);
    CHECK(detail == "boom: the model is overloaded");

    CHECK(outcome_status(exited(1, "{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":true,"
                                   "\"result\":\"Not logged in \\u00b7 Please run /login\"}")) ==
          Unavailable::NotLoggedIn);
    CHECK(outcome_status(exited(1, "", "Invalid API key - Please run /login")) ==
          Unavailable::NotLoggedIn);
    CHECK(outcome_status(exited(1, "", "Your plan does not include Claude Code.")) ==
          Unavailable::NotEntitled);
    CHECK(outcome_status(exited(0, "{\"type\":\"result\",\"subtype\":\"error_max_turns\","
                                   "\"is_error\":true}"),
                         false, {}, &detail) == Unavailable::EngineError);
    CHECK(detail == "error_max_turns");
}

void test_stream() {
    const std::string init_ok =
        "{\"type\":\"system\",\"subtype\":\"init\",\"tools\":[\"mcp__sonora__measure\"]}\n";
    const std::string talk =
        "{\"type\":\"assistant\",\"message\":{\"content\":[{\"type\":\"text\",\"text\":"
        "\"Looking at the kick\\nmore\"},{\"type\":\"tool_use\",\"name\":\"mcp__sonora__measure\"}]}}\n";
    const std::string result =
        "{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":false,\"result\":\"\","
        "\"structured_output\":{\"ops\":[]}}\n";
    {
        Rig rig;
        rig.launcher.push(exited(0, init_ok + talk + result));
        rig.start(request(true));
        CHECK(rig.done.result.status == Unavailable::None);
        CHECK(rig.done.progress.size() == 2);
        CHECK(rig.done.progress[0] == "Looking at the kick");
        CHECK(rig.done.progress[1] == "calling mcp__sonora__measure");
        CHECK(has(rig.launcher.specs().at(0).argv, "stream-json"));
    }
    std::string detail;
    const std::string init_bash =
        "{\"type\":\"system\",\"subtype\":\"init\",\"tools\":[\"Bash\",\"mcp__sonora__measure\"]}\n";
    CHECK(outcome_status(exited(0, init_bash + result), true, {}, &detail) ==
          Unavailable::EngineError);
    CHECK(detail.find("outside Sonora") != std::string::npos);
    CHECK(outcome_status(exited(0, init_ok + talk), true) == Unavailable::BadReply);
}

Unavailable tools_status(const std::string& out, bool stream = true) {
    Rig rig;
    rig.launcher.push(exited(0, out));
    ClaudeRequest r = request(stream);
    r.mcp_config = "{\"mcpServers\":{\"sonora\":{\"command\":\"sonora-tools\"}}}";
    const ClaudeJobId id = rig.start(r);
    CHECK(rig.done.calls == 1);
    if (id == kNoClaudeJob) CHECK(rig.launcher.specs().empty());
    return rig.done.result.status;
}

// The tool check fails closed (ADR-0332 §2): anything short of proof that
// only Sonora's tools were offered and called refuses the reply.
void test_tool_check_fails_closed() {
    const std::string result =
        "{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":false,\"result\":\"\","
        "\"structured_output\":{\"ops\":[]}}\n";
    const std::string init_ours =
        "{\"type\":\"system\",\"subtype\":\"init\",\"tools\":[\"mcp__sonora__measure\"]}\n";
    const std::string call_ours =
        "{\"type\":\"assistant\",\"message\":{\"content\":[{\"type\":\"tool_use\","
        "\"name\":\"mcp__sonora__measure\"}]}}\n";
    const std::string call_bash =
        "{\"type\":\"assistant\",\"message\":{\"content\":[{\"type\":\"tool_use\","
        "\"name\":\"Bash\"}]}}\n";

    CHECK(tools_status(result) == Unavailable::EngineError);  // no init at all
    CHECK(tools_status("{\"type\":\"system\",\"subtype\":\"init\"}\n" + result) ==
          Unavailable::EngineError);  // init without tools
    CHECK(tools_status("{\"type\":\"system\",\"subtype\":\"init\",\"tools\":\"all\"}\n" + result) ==
          Unavailable::EngineError);
    CHECK(tools_status(init_ours + call_bash + result) == Unavailable::EngineError);
    CHECK(outcome_status(exited(0, call_bash + result), true) == Unavailable::EngineError);
    CHECK(tools_status(kOkDoc, false) == Unavailable::EngineError);  // tools need stream-json
    CHECK(tools_status(init_ours + call_ours + result) == Unavailable::None);
}

// A `done` that destroys the engine must not wait on its own job.
void test_done_destroys_engine() {
    FakeProcessLauncher launcher;
    ManualRunner runner;
    launcher.push(exited(0, kOkDoc));
    auto* engine = new ClaudeCodeCliEngine(launcher, runner, kEnv);
    int calls = 0;
    engine->start(request(), nullptr, [&](ClaudeJobId, const ClaudeResult& r) {
        ++calls;
        CHECK(r.status == Unavailable::None);
        delete engine;
    });
    runner.run_all();
    CHECK(calls == 1);
}

void test_cancel_queued_job() {
    Rig rig;
    rig.launcher.push(exited(0, kOkDoc));
    const ClaudeJobId id = rig.engine.start(request(), nullptr,
                                            [&](ClaudeJobId job, const ClaudeResult& res) {
                                                ++rig.done.calls;
                                                rig.done.id = job;
                                                rig.done.result = res;
                                            });
    CHECK(id != kNoClaudeJob && rig.runner.queued() == 1 && rig.done.calls == 0);
    rig.engine.cancel(id);
    rig.engine.cancel(id + 99);  // unknown: ignored
    rig.runner.run_all();
    CHECK(rig.done.calls == 1 && rig.done.id == id);
    CHECK(rig.done.result.status == Unavailable::Cancelled);
    CHECK(rig.launcher.specs().empty());  // never spawned
    rig.engine.cancel(id);                 // finished: ignored
    CHECK(rig.done.calls == 1);
}

// The launcher sees the job's cancel flag: one raised mid-run ends the job
// as Cancelled, even if the child still printed a good reply.
class CancellingLauncher final : public ProcessLauncher {
public:
    std::function<void()> during;
    ProcessOutcome run(const ProcessSpec&, const std::atomic<bool>& cancel) override {
        if (during) during();
        saw_cancel = cancel.load();
        return exited(0, kOkDoc);
    }
    bool saw_cancel = false;
};

void test_cancel_running_job() {
    CancellingLauncher launcher;
    ManualRunner runner;
    ClaudeCodeCliEngine engine(launcher, runner, kEnv);
    Done done;
    const ClaudeJobId id = engine.start(request(), nullptr,
                                        [&](ClaudeJobId, const ClaudeResult& r) {
                                            ++done.calls;
                                            done.result = r;
                                        });
    launcher.during = [&] { engine.cancel(id); };
    runner.run_all();
    CHECK(launcher.saw_cancel);
    CHECK(done.calls == 1 && done.result.status == Unavailable::Cancelled);
}

void test_unsafe_request_starts_nothing() {
    Rig rig;
    ClaudeRequest r = request();
    r.model = "--dangerously-skip-permissions";
    const ClaudeJobId id = rig.start(r);
    CHECK(id == kNoClaudeJob);
    CHECK(rig.done.calls == 1 && rig.done.id == kNoClaudeJob);
    CHECK(rig.done.result.status == Unavailable::EngineError);
    CHECK(rig.launcher.specs().empty());
}

}  // namespace

int main() {
    test_probe_states();
    test_json_reply_and_spec();
    test_result_text_without_schema();
    test_refusals();
    test_stream();
    test_tool_check_fails_closed();
    test_done_destroys_engine();
    test_cancel_queued_job();
    test_cancel_running_job();
    test_unsafe_request_starts_nothing();
    std::printf("assistant_claude_cli_engine: ok\n");
    return 0;
}
