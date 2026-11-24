// SPDX-License-Identifier: GPL-3.0-or-later
#include "local_claude.h"

#include <string>
#include <utility>
#include <vector>

#ifdef SONORA_UI_ASSISTANT_CLI
#include <unistd.h>

#include "sonora/assistant/claude_cli_engine.h"
#include "sonora/assistant/posix_process_launcher.h"
#endif

namespace sonora::ui {
namespace {

#ifdef SONORA_UI_ASSISTANT_CLI
std::vector<std::string> process_env() {
    std::vector<std::string> env;
    for (char** e = environ; e && *e; ++e) env.emplace_back(*e);
    return env;
}

// Members are in dependency order: the engine waits for its jobs before the
// runner, launcher and clock it uses are destroyed.
class LocalClaude final : public assistant::ClaudeEngine {
public:
    LocalClaude() : launcher_(clock_), engine_(launcher_, jobs_, process_env()) {}
    assistant::EngineStatus probe() override { return engine_.probe(); }
    assistant::ClaudeJobId start(const assistant::ClaudeRequest& r, ProgressFn p,
                                 DoneFn d) override {
        return engine_.start(r, std::move(p), std::move(d));
    }
    void cancel(assistant::ClaudeJobId job) override { engine_.cancel(job); }

private:
    assistant::SteadyClock clock_;
    assistant::PosixProcessLauncher launcher_;
    assistant::ThreadJobRunner jobs_;
    assistant::ClaudeCodeCliEngine engine_;
};
#else
class LocalClaude final : public assistant::ClaudeEngine {
public:
    assistant::EngineStatus probe() override { return {}; }  // not installed
    assistant::ClaudeJobId start(const assistant::ClaudeRequest&, ProgressFn, DoneFn d) override {
        if (d) d(assistant::kNoClaudeJob, {assistant::Unavailable::NotInstalled, {}, {}});
        return assistant::kNoClaudeJob;
    }
    void cancel(assistant::ClaudeJobId) override {}
};
#endif

}  // namespace

std::unique_ptr<assistant::ClaudeEngine> make_local_claude_engine() {
    return std::make_unique<LocalClaude>();
}

}  // namespace sonora::ui
