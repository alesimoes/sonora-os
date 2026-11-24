// SPDX-License-Identifier: GPL-3.0-or-later
//
// The state of the operator's Claude Code (ADR-0332 §4): every state's row and
// help text, the probe held off the calling thread until the runner runs it,
// one probe at a time, and the Mix Assistant window saying "Claude layer
// unavailable: <reason>" while its native steps still come. A fake engine and
// a runner the test steps by hand: no process is started, no thread is made.
#include <QGuiApplication>
#include <QTest>
#include <chrono>
#include <cstdio>
#include <deque>
#include <functional>
#include <string>
#include <vector>

#include "assistant_rig.h"
#include "claude_status.h"
#include "control_adapter.h"
#include "features_source.h"
#include "mix_assistant_model.h"
#include "sonora/api/fake_engine.h"
#include "sonora/assistant/fake_claude_engine.h"
#include "sonora/assistant/key_store.h"

using namespace sonora;
using namespace sonora::ui;
using namespace assistant_rig;

namespace {

int failures = 0;

// Holds posted jobs until the test runs them, so "the UI did not wait" is
// observable: after recheck() returns the probe has not run.
class ManualRunner final : public assistant::JobRunner {
public:
    void post(std::function<void()> job) override { jobs_.push_back(std::move(job)); }
    std::size_t pending() const { return jobs_.size(); }
    void run_all() {
        while (!jobs_.empty()) {
            auto job = std::move(jobs_.front());
            jobs_.pop_front();
            job();
        }
        QCoreApplication::processEvents();
    }

private:
    std::deque<std::function<void()>> jobs_;
};

assistant::EngineStatus status(assistant::Unavailable why, bool installed, const char* version,
                               bool logged_in = false) {
    assistant::EngineStatus s;
    s.reason = why;
    s.installed = installed;
    s.version = version;
    s.logged_in = logged_in;
    return s;
}

const assistant::EngineStatus kReady = status(assistant::Unavailable::None, true, "2.1.300", true);
const assistant::EngineStatus kAbsent = status(assistant::Unavailable::NotInstalled, false, "");
const assistant::EngineStatus kOld = status(assistant::Unavailable::NotInstalled, true, "2.0.1");
const assistant::EngineStatus kLoggedOut =
    status(assistant::Unavailable::NotLoggedIn, true, "2.1.300");
const assistant::EngineStatus kNoPlan =
    status(assistant::Unavailable::NotEntitled, true, "2.1.300", true);
const assistant::EngineStatus kBroken = status(assistant::Unavailable::EngineError, false, "");

struct Probe {
    assistant::FakeClaudeEngine engine;
    ManualRunner runner;
    ClaudeStatusModel model{engine, runner};

    // One full check: start it, run the worker, deliver the answer.
    void check(const assistant::EngineStatus& s) {
        engine.set_status(s);
        model.recheck();
        runner.run_all();
    }
};

void every_state_has_its_row_and_its_help() {
    struct Row {
        assistant::EngineStatus found;
        const char* state;
        const char* text;
        const char* help_has;
    };
    const Row rows[] = {
        {kReady, "available", "Available", "installed and logged in"},
        {kAbsent, "notInstalled", "Not installed", "run `claude` in a terminal and log in"},
        {kOld, "tooOld", "Too old (2.0.1)", "2.1.259"},
        {kLoggedOut, "notLoggedIn", "Not logged in", "Run `claude` in a terminal and log in"},
        {kNoPlan, "noClaudeCode", "Plan without Claude Code", "does not include Claude Code"},
        {kBroken, "error", "Could not check", "press Re-check"},
    };
    for (const Row& r : rows) {
        Probe p;
        p.check(r.found);
        CHECK(p.model.state() == QString::fromLatin1(r.state));
        CHECK(p.model.stateText() == QString::fromLatin1(r.text));
        CHECK(p.model.helpText().contains(QString::fromLatin1(r.help_has)));
        CHECK(!p.model.checking());
        CHECK(p.model.available() == (r.found.reason == assistant::Unavailable::None));
    }
}

void help_names_no_link_and_no_key() {
    for (const assistant::EngineStatus& s : {kReady, kAbsent, kOld, kLoggedOut, kNoPlan, kBroken}) {
        Probe p;
        p.check(s);
        const QString help = p.model.helpText();
        CHECK(!help.contains(QStringLiteral("http")));
        CHECK(!help.contains(QStringLiteral("key"), Qt::CaseInsensitive));
    }
}

void the_probe_runs_off_the_caller_and_one_at_a_time() {
    Probe p;
    CHECK(p.model.state() == QStringLiteral("unchecked"));
    p.engine.set_status(kLoggedOut);
    p.model.recheck();
    // Shown at once; the engine has not been asked: the runner owns the wait.
    CHECK(p.model.checking() && p.model.stateText() == QStringLiteral("Checking..."));
    CHECK(p.engine.probes() == 0 && p.runner.pending() == 1);
    p.model.recheck();   // a second press while checking is ignored
    p.model.ensureChecked();
    CHECK(p.runner.pending() == 1);
    p.runner.run_all();
    CHECK(p.engine.probes() == 1);
    CHECK(p.model.state() == QStringLiteral("notLoggedIn"));
}

void ensure_checked_probes_once_and_recheck_again() {
    Probe p;
    p.engine.set_status(kAbsent);
    p.model.ensureChecked();
    p.runner.run_all();
    p.model.ensureChecked();
    CHECK(p.runner.pending() == 0 && p.engine.probes() == 1);
    p.check(kReady);   // the operator logged in and pressed Re-check
    CHECK(p.engine.probes() == 2 && p.model.available());
}

void an_answer_after_the_model_is_gone_is_dropped() {
    ManualRunner runner;
    assistant::FakeClaudeEngine engine;
    engine.set_status(kReady);
    {
        ClaudeStatusModel model(engine, runner);
        model.recheck();
    }
    runner.run_all();   // the worker finds nobody to tell; no crash
    CHECK(engine.probes() == 1);
}

// The window, with only its native planner connected.
struct Window {
    api::testing::FakeEngine fake{[] {
        api::testing::FakeEngine::Config cfg;
        cfg.capabilities.push_back(api::kCapabilityMixAssist);
        return cfg;
    }()};
    ControlAdapter adapter{fake};
    MemoryAssistantPrefs prefs;
    assistant::MemoryKeyStore keys;
    AssistantRunner runner{prefs, keys, {}};
    FeaturesSource features{[this]() -> std::uint64_t {
        CommandContext ctx;
        return adapter.send(api::kCommandMixFeatures, ctx);
    }};
    model::Snapshot snap = session();
    MixAssistantModel model{
        MixAssistantModel::Hooks{
            [this](const std::string& command, const std::string& argument) -> std::uint64_t {
                CommandContext ctx;
                ctx.argument = argument;
                return adapter.send(command, ctx);
            },
            [] { return true; }, [this]() { return snap; }},
        runner, features};

    Window() {
        std::string err;
        if (!adapter.connect(err)) std::fprintf(stderr, "rig: %s\n", err.c_str());
        fake.set_mix_plan(native_plan(snap));
        fake.set_mix_features(assistant_rig::features(snap));
        // Switched on with a key: the old gate is open, only Claude Code decides.
        std::string e;
        keys.save("sk-test-0123456789abcdef", e);
        prefs.set_enabled(true);
    }
    bool settled() {
        return QTest::qWaitFor(
            [&] {
                std::vector<CommandOutcome> replies;
                adapter.poll(replies);
                for (const CommandOutcome& r : replies) {
                    model.on_reply(r);
                    features.on_reply(r);
                }
                return !model.busy();
            },
            std::chrono::seconds(20));
    }
};

void the_window_says_why_claude_is_unavailable_and_keeps_native() {
    struct Case {
        assistant::EngineStatus found;
        const char* line;
    };
    const Case cases[] = {
        {kAbsent, "Claude layer unavailable: Claude Code is not installed"},
        {kOld, "Claude layer unavailable: Claude Code 2.0.1 is too old (needs 2.1.259 or newer)"},
        {kLoggedOut,
         "Claude layer unavailable: Claude Code is not logged in (run `claude` in a terminal)"},
        {kNoPlan, "Claude layer unavailable: your plan does not include Claude Code"},
    };
    for (const Case& c : cases) {
        Window w;
        Probe p;
        w.model.setClaudeStatus(&p.model);
        p.check(c.found);
        w.model.suggest();
        CHECK(w.settled());
        CHECK(w.model.claudeLine() == QString::fromLatin1(c.line));
        CHECK(!w.model.claudeGroup());
        CHECK(w.model.nativeSteps().size() == 2);   // the rest of Sonora works
    }
}

void opening_the_window_probes_once_and_a_pending_check_is_said() {
    Window w;
    Probe p;
    p.engine.set_status(kLoggedOut);
    w.model.setClaudeStatus(&p.model);
    w.model.setOpen(true);
    CHECK(p.runner.pending() == 1 && p.model.checking());
    w.model.suggest();   // asked before the probe answered
    CHECK(w.model.claudeLine() == QStringLiteral("Claude layer unavailable: still checking Claude Code"));
    CHECK(w.settled());
    CHECK(w.model.nativeSteps().size() == 2);
}

void off_still_says_it_is_off() {
    Window w;
    w.prefs.set_enabled(false);
    Probe p;
    w.model.setClaudeStatus(&p.model);
    p.check(kAbsent);
    w.model.suggest();
    CHECK(w.settled());
    CHECK(w.model.claudeLine() == QStringLiteral("Claude is off (Settings)"));
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    every_state_has_its_row_and_its_help();
    help_names_no_link_and_no_key();
    the_probe_runs_off_the_caller_and_one_at_a_time();
    ensure_checked_probes_once_and_recheck_again();
    an_answer_after_the_model_is_gone_is_dropped();
    the_window_says_why_claude_is_unavailable_and_keeps_native();
    opening_the_window_probes_once_and_a_pending_check_is_said();
    off_still_says_it_is_off();
    if (failures == 0) std::printf("test_ui_claude_status: all passed\n");
    return failures == 0 ? 0 : 1;
}
