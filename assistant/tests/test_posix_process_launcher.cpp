// SPDX-License-Identifier: GPL-3.0-or-later
//
// PosixProcessLauncher and ClaudeCodeCliEngine against stub `claude` shell
// scripts written to a temporary directory that is the child's whole PATH,
// so the real CLI can never run (ADR-0332, slice L2). Deadlines and cancels
// come from a scripted clock that only moves once the stub has shown it is
// running: no test waits on the wall clock.
#include <atomic>
#include <cerrno>
#include <condition_variable>
#include <mutex>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

#include "sonora/assistant/claude_cli_engine.h"
#include "sonora/assistant/posix_process_launcher.h"

#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c);      \
            std::exit(1);                                                \
        }                                                                \
    } while (0)

using namespace sonora::assistant;
namespace fs = std::filesystem;

namespace {

fs::path g_root;

// Advances 10 ms per reading, but only once `ready` says the child got far
// enough; `on_tick` runs at every reading after that.
class ScriptedClock final : public MonotonicClock {
public:
    std::function<bool()> ready = [] { return true; };
    std::function<void()> on_tick;
    std::uint64_t now_ms() override {
        if (!ready()) return t_;
        if (on_tick) on_tick();
        return t_ += 10;
    }

private:
    std::uint64_t t_ = 1000;
};

void write_stub(const fs::path& dir, const std::string& body) {
    fs::create_directories(dir);
    const fs::path p = dir / "claude";
    std::ofstream(p) << "#!/bin/sh\n" << body;
    ::chmod(p.c_str(), 0755);
}

std::string slurp(const fs::path& p) {
    std::ifstream in(p);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

ProcessSpec spec_for(const fs::path& stub_dir, std::uint32_t limit_ms = 0) {
    ProcessSpec s;
    s.argv = {"claude", "-p"};
    s.env = {"PATH=" + stub_dir.string(), "MARK=" + (stub_dir / "mark").string()};
    s.max_output_bytes = 4096;
    s.time_limit_ms = limit_ms;
    return s;
}

// A reaped child no longer exists; an unreaped zombie still answers kill(0).
bool gone(const fs::path& pidfile) {
    const long pid = std::strtol(slurp(pidfile).c_str(), nullptr, 10);
    return pid > 0 && ::kill(static_cast<pid_t>(pid), 0) != 0 && errno == ESRCH;
}

void test_stdin_argv_env_and_cwd() {
    const fs::path dir = g_root / "echo";
    write_stub(dir, "pwd > \"$MARK.cwd\"; /bin/ls -A > \"$MARK.ls\"\n"
                    "echo \"$# $1\"; /bin/cat; echo oops >&2; exit 3\n");
    SteadyClock clock;
    PosixProcessLauncher launcher(clock);
    ProcessSpec s = spec_for(dir);
    s.stdin_body = "{\"prompt\":\"hi\"}";
    const std::atomic<bool> no{false};
    const ProcessOutcome o = launcher.run(s, no);
    CHECK(o.end == ProcessEnd::Exited && o.exit_code == 3);
    CHECK(o.out == "1 -p\n{\"prompt\":\"hi\"}");
    CHECK(o.err == "oops\n");
    CHECK(!o.truncated);
    std::string cwd = slurp(dir / "mark.cwd");
    while (!cwd.empty() && cwd.back() == '\n') cwd.pop_back();
    CHECK(cwd.find("sonora-claude-") != std::string::npos);
    CHECK(slurp(dir / "mark.ls").empty());
    CHECK(!fs::exists(cwd));  // removed after the child was reaped
}

// A descriptor the host opened without O_CLOEXEC must not reach the child.
void test_host_fds_not_inherited() {
    int p[2];
    CHECK(::pipe(p) == 0);  // deliberately inheritable
    const fs::path dir = g_root / "fds";
    write_stub(dir, "for n in $LEAK_A $LEAK_B; do if [ -e /proc/$$/fd/$n ]; then echo open; "
                    "else echo closed; fi; done\n");
    SteadyClock clock;
    PosixProcessLauncher launcher(clock);
    ProcessSpec s = spec_for(dir);
    s.env.push_back("LEAK_A=" + std::to_string(p[0]));
    s.env.push_back("LEAK_B=" + std::to_string(p[1]));
    const std::atomic<bool> no{false};
    const ProcessOutcome o = launcher.run(s, no);
    ::close(p[0]);
    ::close(p[1]);
    CHECK(o.end == ProcessEnd::Exited && o.exit_code == 0);
    CHECK(o.out == "closed\nclosed\n");
}

void test_not_found_and_pre_cancelled() {
    SteadyClock clock;
    PosixProcessLauncher launcher(clock);
    const std::atomic<bool> no{false};
    const fs::path empty = g_root / "empty";
    fs::create_directories(empty);
    CHECK(launcher.run(spec_for(empty), no).end == ProcessEnd::NotFound);

    const fs::path dir = g_root / "never";
    write_stub(dir, ": > \"$MARK\"\n");
    const std::atomic<bool> yes{true};
    CHECK(launcher.run(spec_for(dir), yes).end == ProcessEnd::Cancelled);
    CHECK(!fs::exists(dir / "mark"));
}

void test_output_cap() {
    const fs::path dir = g_root / "big";
    write_stub(dir, "i=0; while [ $i -lt 400 ]; do echo 0123456789012345678901234567890123456789; "
                    "i=$((i+1)); done\n");
    SteadyClock clock;
    PosixProcessLauncher launcher(clock);
    const std::atomic<bool> no{false};
    const ProcessOutcome o = launcher.run(spec_for(dir), no);
    CHECK(o.end == ProcessEnd::Exited && o.exit_code == 0);
    CHECK(o.truncated && o.out.size() == 4096);
}

void test_stdin_closed_early() {
    const fs::path dir = g_root / "deaf";
    write_stub(dir, "exec 0<&-; echo '{}'\n");
    SteadyClock clock;
    PosixProcessLauncher launcher(clock);
    ProcessSpec s = spec_for(dir);
    s.stdin_body.assign(1 << 20, 'x');  // far past a pipe buffer: the write hits EPIPE
    const std::atomic<bool> no{false};
    const ProcessOutcome o = launcher.run(s, no);
    CHECK(o.end == ProcessEnd::Exited && o.exit_code == 0 && o.out == "{}\n");
}

// The stub ignores SIGINT and SIGTERM, so only the last rung stops it.
void test_timeout_escalates_and_reaps() {
    const fs::path dir = g_root / "hang";
    write_stub(dir, "trap '' INT TERM; echo $$ > \"$MARK.tmp\"; /bin/mv \"$MARK.tmp\" \"$MARK\"\n"
                    "while :; do :; done\n");
    ScriptedClock clock;
    clock.ready = [&] { return fs::exists(dir / "mark"); };
    PosixProcessLauncher launcher(clock, PosixLauncherOptions{100, 1});
    const std::atomic<bool> no{false};
    const ProcessOutcome o = launcher.run(spec_for(dir, 200), no);
    CHECK(o.end == ProcessEnd::TimedOut);
    CHECK(o.exit_code == 128 + SIGKILL);
    CHECK(gone(dir / "mark"));
}

void test_cancel_while_running() {
    const fs::path dir = g_root / "slow";
    write_stub(dir, "echo $$ > \"$MARK.tmp\"; /bin/mv \"$MARK.tmp\" \"$MARK\"; while :; do :; done\n");
    ScriptedClock clock;
    std::atomic<bool> cancel{false};
    clock.ready = [&] { return fs::exists(dir / "mark"); };
    clock.on_tick = [&] { cancel.store(true); };
    PosixProcessLauncher launcher(clock, PosixLauncherOptions{100, 1});
    const ProcessOutcome o = launcher.run(spec_for(dir), cancel);
    CHECK(o.end == ProcessEnd::Cancelled);
    CHECK(o.exit_code == 128 + SIGINT);
    CHECK(gone(dir / "mark"));
}

// The whole engine on a stub that speaks the CLI's json output format.
void test_engine_end_to_end() {
    const fs::path dir = g_root / "engine";
    write_stub(dir,
               "case \"$1\" in\n"
               "  --version) echo '2.1.328 (Claude Code)'; exit 0;;\n"
               "  auth) echo '{\"loggedIn\":true}'; exit 0;;\n"
               "esac\n"
               "/bin/cat > \"$MARK\"\n"
               "echo '{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":false,"
               "\"result\":\"\",\"structured_output\":{\"ops\":[]}}'\n");
    SteadyClock clock;
    PosixProcessLauncher launcher(clock);
    ClaudeResult result;
    {
        ThreadJobRunner runner;
        ClaudeCodeCliEngine engine(launcher, runner, {"PATH=" + dir.string(),
                                                      "MARK=" + (dir / "mark").string(),
                                                      "ANTHROPIC_API_KEY=never-passed"});
        const EngineStatus st = engine.probe();
        CHECK(st.installed && st.logged_in && st.reason == Unavailable::None);
        ClaudeRequest r;
        r.prompt = "the prompt";
        r.system_prompt = "sys";
        r.json_schema = "{\"type\":\"object\"}";
        std::mutex m;
        std::condition_variable cv;
        bool finished = false;
        engine.start(r, nullptr, [&](ClaudeJobId, const ClaudeResult& res) {
            std::lock_guard<std::mutex> lock(m);
            result = res;
            finished = true;
            cv.notify_all();
        });
        // Wait on the job's own end: the engine's destructor would cancel it.
        std::unique_lock<std::mutex> lock(m);
        cv.wait(lock, [&] { return finished; });
    }
    if (result.status != Unavailable::None)
        std::printf("status %d detail '%s'\n", static_cast<int>(result.status), result.detail.c_str());
    CHECK(result.status == Unavailable::None);
    CHECK(result.json.find("\"ops\"") != std::string::npos);
    CHECK(slurp(dir / "mark") == "the prompt");
}

}  // namespace

int main() {
    char tmpl[] = "/tmp/sonora-launcher-test-XXXXXX";
    CHECK(::mkdtemp(tmpl) != nullptr);
    g_root = tmpl;
    test_stdin_argv_env_and_cwd();
    test_host_fds_not_inherited();
    test_not_found_and_pre_cancelled();
    test_output_cap();
    test_stdin_closed_early();
    test_timeout_escalates_and_reaps();
    test_cancel_while_running();
    test_engine_end_to_end();
    std::error_code ec;
    fs::remove_all(g_root, ec);
    std::printf("assistant_posix_process_launcher: ok\n");
    return 0;
}
